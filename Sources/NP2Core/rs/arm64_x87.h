// RS-CPU. Lower a straight-line x87 stack to V16..V23 relative to entry TOP.
// The register renaming is local to the block. No guest code, live pointer
// or stack contents enter the instruction stream. V24 is the ninth operand.
// V0..V7 defer visible writes until the *last* guard has passed.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "region.h"
#define X87_SLOT(member) ((unsigned)offsetof(RSChain, member))

typedef struct {
    Emit *e;
    RSX87Plan p;
    unsigned w, prec, stores, changed, nfix, origin, resident;
    unsigned carry_store; // one-based, only if the last C1 writer can round
    uint8_t width[8];
    // Per Arm vector in this straight-line expression only. Zero means
    // unknown, including every guest live-in and every region join.
    uint16_t magnitude[26];
    uint8_t significant[26];
    const RSOp *producer[8], *load;
    unsigned last_data;
    bool product, allow_dot;
    unsigned gather, last_operand;
    uint8_t reg[RS_MAX_OPS], span[RS_MAX_OPS], offset[RS_MAX_OPS];
    unsigned fix[RS_MAX_OPS * 16 + 8];
} FPStack;

static void fp_guard(FPStack *f, unsigned branch)
{
    if (f->nfix < sizeof f->fix / sizeof f->fix[0]) f->fix[f->nfix++] = branch;
    else f->e->failed = true;
}

// Same expression in flat mode, with no intervening write to an
// address register. Even unrelated mappings cannot change the offset
// within a 4 KiB page. A zero displacement delta is stronger: both
// operations have the very same checked guest address.
static bool fp_shared_base(const RSOp *store, const RSOp *load)
{
    if (store->seg != load->seg || store->base != load->base ||
        store->index != load->index || store->scale != load->scale) return false;
    for (const RSOp *p = store+1; p < load; ++p)
        if (p->kind == RS_MOV && p->dst < 8 && (p->dst == load->base || p->dst == load->index))
            return false;
    return true;
}

// A DWORD fetched from inside an earlier FST m64 must see the
// little-endian bits of the rounded double. For dissimilar address
// expressions, Xb still holds the checked physical byte displacement.
enum { FP_RUNTIME_OFFSET = 8 };
static void fp_forward(FPStack *f, unsigned width, unsigned dst, unsigned i, unsigned offset)
{
    Emit *e = f->e;
    if (width == 4 && (f->width[i] & 15) == 8) {
        if (f->w == 4) {
            put(e, 0x1e22c000 | (i << 5) | 26); // FCVT D26,Si, exact as at commit
            i = 26;
        }
        if (!offset) {
            if (dst == 25) op2(e, 0x4ea01c00, dst, i, i);
            else put(e, 0x1e260000 | (i << 5) | dst);
            return;
        }
        put(e, 0x9e660000 | (i << 5) | r); // FMOV Xr,Di
        if (offset == FP_RUNTIME_OFFSET) {
            put(e, 0x531d7000 | (b << 5) | b); // LSL Wb,Wb,#3
            op2(e, 0x9ac02400, r, r, b); // LSRV Xr,Xr,Xb
        } else put(e, 0xd340fc00 | ((offset * 8) << 16) | (r << 5) | r);
        if (dst == 25) put(e, 0x1e270000 | (r << 5) | dst);
        else mov(e, dst, r);
        return;
    }
    if (width == 4 && f->w == 8 && !(f->width[i] & 16)) {
        // FST m32 holds a double until commit. Reproduce its exact
        // rounding for this read only. Commit still applies the store's
        // exception check, including on overwritten or unused stores.
        put(e, 0xd53b4420 | r); // MRS Xr,FPSR
        put(e, 0x1e624000 | (i << 5) | 26); // FCVT S26,Di
        put(e, 0xd51b4420 | r); // MSR FPSR,Xr
        i = 26;
    }
    // V25 is the first single-precision factor of an exact product.
    if (dst == 25) op2(e, 0x4ea01c00, dst, i, i);
    else put(e, (width == 8 ? 0x9e660000 : 0x1e260000) | (i << 5) | dst);
}

// Resolve the newest overlapping store before reading any bytes.
// The page probe still checks read permission even on a forwarded hit.
// Compare translated pointers for different expressions: two virtual
// pages can be aliases. If the newest overlapping store does not
// cover the entire load, retry in program order.
static void fp_read(FPStack *f, unsigned width, unsigned dst)
{
    Emit *e = f->e;
    unsigned edges[8], sources[8], n = 0;
    int known = -1;
    unsigned offset = 0;
    for (unsigned k = f->stores; k > 0; --k) {
        unsigned i = k - 1, size = f->width[i] & 15;
        bool exact = size == width && width <= f->w;
        bool part = size == 8 && width == 4;
        const RSOp *store = f->producer[i], *load = f->load;
        if (fp_shared_base(store, load)) {
            uint32_t delta = load->disp - store->disp;
            if ((delta & 4095u) >= size && (delta & 4095u) <= 4096 - width) continue;
            if ((!delta && exact) || (part && delta <= 4)) {
                known = (int)i;
                offset = delta;
                break;
            }
        }
        access_reg(e, false, 8, b, frame, X87_SLOT(fp_store) + 8*i);
        op2(e, exact ? 0xeb000000 : 0xcb000000, b, ptr, b);
        if (exact || part) {
            // Unsigned distance in [0,4] covers every legal DWORD.
            if (part) put(e, 0xf100001f | (5 << 10) | (b << 5));
            sources[n] = i;
            edges[n++] = put(e, 0x54000000 | (part ? CC : EQ));
        }
        // ptr - old + readSize - 1 < oldSize + readSize - 1
        put(e, 0x91000000 | ((width - 1) << 10) | (b << 5) | b);
        put(e, 0xf100001f | ((size + width - 1) << 10) | (b << 5));
        fp_guard(f, put(e, 0x54000000 | CC));
    }
    if (known >= 0) fp_forward(f, width, dst, (unsigned)known, offset);
    else if (dst == 25) vector_transfer(e, false, width, dst, ptr, 0);
    else if (!fold_user_load(e, ptr, width, dst)) access_reg(e, false, width, dst, ptr, 0);
    for (unsigned j = 0; j < n; ++j) {
        unsigned done = put(e, 0x14000000);
        bind(e, edges[j], e->n);
        fp_forward(f, width, dst, sources[j], FP_RUNTIME_OFFSET);
        edges[j] = done;
    }
    for (unsigned j = 0; j < n; ++j) bind(e, edges[j], e->n);
}

#include "arm64_extended.h"

// V28..V31 may each keep one direct host address during this leaf.
// Preserving address inputs and the read/write class is mandatory.
// The entire span must fit a single currently mapped page. Every
// instruction still proves its own segment access and store aliases.
static void fp_windows(FPStack *f, const RSBlock *block)
{
    const RSOp *ops = block->op;
    unsigned n = block->plan.count;
    f->last_data = RS_MAX_OPS;
    f->allow_dot = f->w == 16 && n >= 8;
    for (unsigned j = 0; j < n; ++j) {
        if (ops[j].kind == RS_MOV || rs_stores(ops+j)) f->allow_dot = false;
        if (ops[j].kind == RS_X87 && rs_memory(ops+j)) {
            f->last_data = j;
            if (ops[j].opcode == 0xd8 || ops[j].opcode == 0xdc) f->last_operand = j;
        }
    }
    unsigned available = 4;
    for (unsigned i = 0; i < n && available; ++i) {
        const RSOp *first = ops+i;
        if (!rs_memory(first) || f->reg[i]) continue;
        int64_t low = 0, high = first->width;
        uint32_t group = 0;
        for (unsigned j = i; j < n; ++j) {
            const RSOp *o = ops+j;
            if (!f->reg[j] && rs_memory(o) && o->base == first->base &&
                o->index == first->index && o->scale == first->scale &&
                o->seg == first->seg && rs_stores(o) == rs_stores(first)) {
                int64_t d = (int64_t)o->disp - first->disp;
                int64_t lo = d < low ? d : low;
                int64_t hi = d + o->width > high ? d + o->width : high;
                if (hi - lo <= 255) {
                    low = lo;
                    high = hi;
                    group |= 1u << j;
                }
            }
            if (o->kind == RS_MOV && o->dst < 8 && (o->dst == first->base || o->dst == first->index))
                break;
        }
        if (!group || !(group & (group-1))) continue;
        unsigned reg = 28 + --available;
        f->span[i] = (uint8_t)(high-low);
        for (; group; group &= group-1) {
            unsigned j = __builtin_ctz(group);
            f->reg[j] = reg;
            f->offset[j] = (uint8_t)((int64_t)ops[j].disp - first->disp - low);
        }
    }
}

// In a region keep the same vector register for each physical slot,
// even when a push or a pop changes the next node's relative TOP.
// Q24 holds the ninth (memory) operand independently of TOP.
static unsigned fp_reg(const FPStack *f, unsigned i)
{
    return i == 8 ? 24 : 16 + ((i + f->origin) & 7);
}

static void fp_input(FPStack *f, unsigned i)
{
    unsigned bit = 1u << i;
    if (f->p.live & bit) return;
    if ((f->p.required | f->p.empty) & bit) { f->e->failed = true; return; }
    f->p.required |= bit;
    f->p.live |= bit;
    unsigned k = (i + f->origin) & 7;
    if (f->resident & (1u << k)) return;
    unsigned stride = f->w == 16 ? 16 : 8;
    vector_transfer(f->e, false, f->w, 16 + k, frame, X87_SLOT(fp) + stride*k);
}

static unsigned fp_push(FPStack *f)
{
    unsigned i = f->p.top = (f->p.top + 7) & 7, bit = 1u << i;
    if (f->p.live & bit) f->e->failed = true;
    if (!(f->p.required & bit)) f->p.empty |= bit;
    f->p.live |= bit;
    f->p.written |= bit;
    return i;
}

static void fp_pop(FPStack *f)
{
    f->p.live &= ~(1u << f->p.top);
    f->p.top = (f->p.top + 1) & 7;
    f->p.popped = true;
}

static void fp_copy(FPStack *f, unsigned dst, unsigned src)
{
    if (f->w == 16) {
        f->magnitude[dst] = f->magnitude[src];
        f->significant[dst] = f->significant[src];
        ext_copy(f->e, dst, src);
    } else if (dst != src) put(f->e, 0x1e204000 | f->prec | (src << 5) | dst);
}

static void fp_load(FPStack *f, unsigned dst, unsigned width)
{
    Emit *e = f->e;
    if (f->w == 16) {
        ext_load(f, dst, width);
        return;
    }
    // Quiet NaNs and infinity can propagate without a status bit. Never
    // allow them into the transaction. Include signed zeros and subnormals.
    if (width == 4) {
        fp_read(f, 4, a);
        extract(e, b, a, 23, 8, false);
        put(e, 0x7100001f | (255 << 10) | (b << 5));
        fp_guard(f, put(e, 0x54000000 | EQ));
        put(e, 0x1e270000 | (a << 5) | dst); // FMOV S,W
        if (f->w == 8) put(e, 0x1e22c000 | (dst << 5) | dst); // FCVT D,S
    } else if (width == 8 && f->w == 8) {
        fp_read(f, 8, a);
        put(e, 0xd3400000 | (52 << 16) | (62 << 10) | (a << 5) | b); // UBFX Xb,Xa,#52,#11
        put(e, 0x7100001f | (2047 << 10) | (b << 5));
        fp_guard(f, put(e, 0x54000000 | EQ));
        put(e, 0x9e670000 | (a << 5) | dst); // FMOV D,X
    } else e->failed = true;
}

// Every mapping is live for exactly this call. Retain the original
// store and load expressions to prove distinct page offsets.
static bool fp_address(FPStack *f, const RSOp *o, unsigned bytes, unsigned i)
{
    Emit *e = f->e;
    bool write = rs_stores(o);
    if ((o->width != 4 && o->width != 8) || (o->seg != RS_DS && o->seg != RS_SS) ||
        (write && f->stores >= 8)) return false;
    f->p.access |= rs_access(o->seg, write);
    unsigned reg = f->reg[i], width = f->span[i], delta = f->offset[i];
    bool probe = !reg || width;
    if (probe || i == f->last_data) address(e, o);
    if (i == f->last_data) {
        f->p.data = o->seg;
        access_reg(e, true, 4, a, frame, X87_SLOT(fp_address));
    }
    if (probe) {
        SideExit side = {0};
        if (delta) add(e, a, a, -(int)delta);
        page_pointer(e, bytes, &side, o->seg, width ? width : o->width, write, false);
        for (unsigned n = 0; n < side.guards; ++n) fp_guard(f, side.guard[n]);
        if (reg) put(e, 0x9e670000 | (ptr << 5) | reg); // FMOV Dn,Xptr
    } else put(e, 0x9e660000 | (reg << 5) | ptr); // FMOV Xptr,Dn
    if (delta) put(e, 0x91000000 | (delta << 10) | (ptr << 5) | ptr);
    if (write) {
        access_reg(e, true, 8, ptr, frame, X87_SLOT(fp_store) + 8*f->stores);
        f->width[f->stores] = o->width;
        f->producer[f->stores] = o;
    } else f->load = o;
    return !e->failed;
}

static bool fp_move(FPStack *f, const RSOp *o)
{
    Emit *e = f->e;
    if (o->width != 4 || (o->src >= 8 && o->src != RS_MEM && o->src != RS_IMM)) return false;
    if (rs_stores(o)) {
        if (o->src == RS_MEM) return false;
        if (o->src == RS_IMM) imm(e, a, o->imm);
        unsigned src = o->src == RS_IMM ? a : o->src + 1;
        // An integer store always has single-word width. Mark it so the
        // deferred conversion does not reinterpret its bits as a double.
        f->width[f->stores] |= 16;
        put(e, 0x1e270000 | (src << 5) | f->stores++);
    } else {
        if (o->dst >= 8) return false;
        f->changed |= 1u << o->dst;
        if (o->src == RS_MEM) fp_read(f, 4, o->dst + 1);
        else if (o->src == RS_IMM) imm(e, o->dst + 1, o->imm);
        else mov(e, o->dst + 1, o->src + 1);
    }
    return true;
}

// FIST and FISTP clear the previous working flags and contribute to
// the sticky status even though their output is an integer store.
static bool fp_integer_store(const RSOp *o)
{
    return o->opcode == 0xdb && o->width == 4 && rs_stores(o);
}

static bool fp_integer32(FPStack *f, const RSOp *o, unsigned group)
{
    Emit *e = f->e;
    if (f->w == 16 || o->width != 4) return false;
    if (!group && o->src == RS_MEM) {
        unsigned dst = fp_reg(f, fp_push(f));
        fp_read(f, 4, a);
        if (f->w == 4) {
            // FILD always loads the exact integer, regardless of PC.
            // Decline larger magnitudes, even if individually exact.
            put(e, 0x7100001f | (a << 5)); // CMP Wa,#0
            put(e, 0x5a805400 | (a << 16) | (a << 5) | b); // CNEG Wb,Wa,MI
            imm(e, r, 1u << 24);
            op2(e, 0x6b000000, zr, b, r);
            fp_guard(f, put(e, 0x54000000 | HI));
        }
        put(e, 0x1e220000 | f->prec | (a << 5) | dst); // SCVTF Sd/W or Dd/W
    } else if ((group == 2 || group == 3) && o->dst == RS_MEM) {
        unsigned top = f->p.top;
        fp_input(f, top);
        unsigned dst = f->stores++;
        // FRINTX uses the guest's RC and raises inexact. Invalid
        // FCVTZS (including out of range) forces a complete retry.
        put(e, 0x1e274000 | f->prec | (fp_reg(f, top) << 5) | dst);
        // FACGT compares magnitudes, including for negative directed rounding.
        op2(e, 0x7ea0ec00 | f->prec, 27, dst, fp_reg(f, top));
        put(e, 0x1e380000 | f->prec | (dst << 5) | a);
        put(e, 0x1e270000 | (a << 5) | dst);
        f->width[dst] |= 16; // raw DWORD for forwarding and commit
        if (group == 3) fp_pop(f);
    } else return false;
    return !e->failed;
}

static bool fp_op(FPStack *f, const RSOp *o)
{
    Emit *e = f->e;
    unsigned op = o->opcode, m = o->imm, group = (m >> 3) & 7;
    unsigned top = f->p.top, other = (top + m) & 7;
    if (rs_memory(o)) {
        if (op == 0xdb) return fp_integer32(f, o, group);
        if (op & 2) return false; // other integer and extended memory formats
        if (op & 1) {
            if (group == 0) fp_load(f, fp_reg(f, fp_push(f)), o->width);
            else if (group == 2 || group == 3) {
                fp_input(f, top);
                if (f->w == 16) ext_store(f, f->stores++, fp_reg(f, top), o->width);
                else fp_copy(f, f->stores++, fp_reg(f, top));
                if (group == 3) fp_pop(f);
            } else return false;
            return !e->failed;
        }
        other = 8;
        fp_load(f, 24, o->width);
        f->p.written |= 256;
    } else if (op == 0xd9) {
        if (m < 0xc8) {
            fp_input(f, other);
            fp_copy(f, fp_reg(f, fp_push(f)), fp_reg(f, other));
        } else if (m < 0xd0) {
            fp_input(f, top);
            fp_input(f, other);
            fp_copy(f, 25, fp_reg(f, top));
            fp_copy(f, fp_reg(f, top), fp_reg(f, other));
            fp_copy(f, fp_reg(f, other), 25);
            f->p.written |= (1u << top) | (1u << other);
        } else if (m == 0xe8) {
            unsigned slot = fp_reg(f, fp_push(f));
            if (f->w == 16) {
                f->magnitude[slot] = 1;
                f->significant[slot] = 1;
                ext_unary(e, slot, m);
            } else put(e, 0x1e2e1000 | f->prec | slot); // FMOV #1.0
        } else if ((m == 0xfa || m == 0xfc) && f->w == 16) {
            fp_input(f, top);
            f->magnitude[fp_reg(f, top)] = 0;
            f->significant[fp_reg(f, top)] = 0;
            if (m == 0xfa) ext_sqrt(f, fp_reg(f, top));
            else ext_round(e, fp_reg(f, top));
            f->p.written |= 1u << top;
        } else if (m == 0xe0 || m == 0xe1) {
            fp_input(f, top);
            if (f->w == 16) ext_unary(e, fp_reg(f, top), m);
            else put(e, (m == 0xe0 ? 0x1e214000 : 0x1e20c000) | f->prec |
                         ((fp_reg(f, top)) << 5) | (fp_reg(f, top)));
            f->p.written |= 1u << top;
        } else return false;
        return !e->failed;
    } else if (op == 0xdd && (group == 2 || group == 3)) {
        fp_input(f, top);
        // Conservatively avoid changing the tag of an unknown entry.
        fp_input(f, other);
        fp_copy(f, fp_reg(f, other), fp_reg(f, top));
        f->p.written |= 1u << other;
        if (group == 3) fp_pop(f);
        return !e->failed;
    } else if (op == 0xd8 || op == 0xdc || op == 0xde) {
        fp_input(f, other);
    } else return false;
    if (group == 2 || group == 3) return false;
    fp_input(f, top);
    bool to_top = op == 0xd8 || rs_memory(o);
    unsigned dst = to_top ? top : other, src = to_top ? other : top;
    bool rev = group >= 4 && ((group & 1) != !to_top);
    uint32_t insn = group == 0 ? 0x1e202800 : group == 1 ? 0x1e200800 :
                    group < 6 ? 0x1e203800 : 0x1e201800;
    if (f->w == 16) {
        ext_binary(f, group, fp_reg(f, dst), fp_reg(f, rev ? src : dst), fp_reg(f, rev ? dst : src));
    } else op2(e, insn | f->prec, fp_reg(f, dst), fp_reg(f, rev ? src : dst), fp_reg(f, rev ? dst : src));
    f->p.written |= 1u << dst;
    if (op == 0xde) fp_pop(f);
    return !e->failed;
}

// A final compare consumes the just-generated stack. Retain both
// operands until commit so the ordinary x87 tag/NaN rules and both
// pops of FCOMPP stay identical. No compare changes the working
// precision/inexact bits of the preceding arithmetic.
static bool fp_condition(const RSOp *o)
{
    if (o->kind != RS_X87 || o->extra || o->dst == RS_AX) return false;
    unsigned m = o->imm;
    switch (o->opcode) {
    case 0xd8: case 0xdc: return (m & 0x30) == 0x10;
    case 0xd9: return m == 0xe4;
    case 0xda: return m == 0xe9;
    case 0xdd: return (m & 0xf0) == 0xe0;
    case 0xde: return m == 0xd9;
    default: return false;
    }
}

// The stack actions must be FLD/FMUL, FLD/FMUL, FADDP ST(1),
// FLD/FMUL, FADDP ST(1). No reordering across guest instructions.
// Only the widths and register operands matter, never a guest address.
static bool fp_dot(const RSOp *o)
{
    for (unsigned k = 0; k != 8; ++k) {
        const RSOp *p = o + k;
        if (p->kind != RS_X87) return false;
        if (k == 4 || k == 7) {
            if (p->opcode != 0xde || p->imm != 0xc1 || rs_memory(p)) return false;
        } else {
            bool mul = k == 1 || k == 3 || k == 6;
            if (p->src != RS_MEM || p->width != 4 || p->opcode != (mul ? 0xd8 : 0xd9) ||
                (p->imm & 0x38) != (mul ? 8u : 0u)) return false;
        }
    }
    return true;
}

static bool fp_step(FPStack *f, const RSOp *o, unsigned i, unsigned end)
{
    if (f->gather || (f->allow_dot && end - i >= 8 && fp_dot(o))) {
        unsigned k = f->gather++;
        if (k == 4 || k == 7) {
            unsigned prev = fp_reg(f, f->p.top);
            fp_pop(f);
            if (k == 7) {
                bool replace = i+1 < end && o[1].kind == RS_X87 && o[1].opcode == 0xd9 &&
                               o[1].src == RS_MEM && !(o[1].imm & 0x38);
                ext_dot(f, fp_reg(f, f->p.top), replace ? 0 : prev, i > f->last_operand);
                f->gather = 0;
            }
        } else {
            unsigned lane = k < 2 ? 0 : k < 4 ? 1 : 2;
            bool mul = k == 1 || k == 3 || k == 6;
            if (mul) f->p.written |= 256;
            else fp_push(f);
            fp_read(f, 4, 11);
            uint32_t op = lane ? 0x4e041c00 | (lane << 19) : 0x4e040c00; // INS or DUP
            put(f->e, op | (11 << 5) | (mul ? 26 : 25));
        }
    } else if (f->product) {
        ext_load(f, 24, 4);
        f->p.written |= 256;
        ext_product(f, fp_reg(f, f->p.top));
        f->product = false;
    } else if (f->w == 16 && o->opcode == 0xd9 && !(o->imm & 0x38) &&
               o->src == RS_MEM && o->width == 4 && i+1 < end &&
               o[1].kind == RS_X87 && o[1].opcode == 0xd8 && (o[1].imm & 0x38) == 8 &&
               o[1].src == RS_MEM && o[1].width == 4) {
        fp_push(f);
        fp_read(f, 4, 25);
        f->product = true;
    } else if (f->p.compare && i+1 == end) {
        if (f->p.status_tail == 3 && o->opcode != 0xd9) {
            // All inputs must have passed the tag, finite-value and
            // exponent guards before the region can compare them.
            fp_input(f, f->p.top);
            if (!rs_memory(o)) fp_input(f, (f->p.top + o->imm) & 7);
        }
        if (rs_memory(o)) {
            if (rs_stores(o)) return false;
            fp_load(f, 24, o->width);
            f->p.written |= 256;
        }
    } else if (!fp_op(f, o)) return false;
    if (o->opcode != 0xd9 || o->imm < 0xc8 || o->imm >= 0xd0) {
        // FXCH preserves C1. Other x87 instructions replace it. MOV can
        // follow a store while its checked address and carry are pending.
        f->p.clears_c1 = true;
        f->carry_store = rs_stores(o) && (f->w == 16 || fp_integer_store(o) ||
                         (f->w == 8 && o->width == 4)) ? f->stores : 0;
    }
    return true;
}

// These registers are live on an integer edge, including an exit at
// the first x87 guard. Reserve the low D registers used by the
// current transaction's deferred stores.
static void fp_edge(Emit *e, unsigned offset, bool save)
{
    static const unsigned reg[] = { budget, carry, zero, iterations, lhs, rhs };
    for (unsigned d = 0; d < sizeof reg / sizeof reg[0]; ++d) {
        if (save) put(e, 0x9e670000 | (reg[d] << 5) | (offset+d));
        else put(e, 0x9e660000 | ((offset+d) << 5) | reg[d]);
    }
}

static void graph_predicate(Emit *e, const RSBlock *block, unsigned first,
                            unsigned bytes, SideExit *side)
{
    const RSX87Plan *p = &block->plan.stack;
    FPStack f = {.e = e, .w = 16, .p = {.precision = 64, .data = RS_NO_SEG, .compare = true}};
    fp_windows(&f, block);
    e->relative = 0;
    fp_edge(e, 0, true);
    unsigned prefix = block->op->kind == RS_MOV ? block->op->dst + 1 : 0;
    if (prefix) put(e, 0x9e670000 | (prefix << 5) | 6);
    imm(e, 9, 0);
    imm(e, 10, 0);
    unsigned end = p->last + 1;
    for (unsigned i = 0; i < end; ++i) {
        const RSOp *o = block->op + i;
        if ((rs_memory(o) && !fp_address(&f, o, bytes, i)) ||
            !(o->kind == RS_MOV ? fp_move(&f, o) : fp_step(&f, o, i, end))) {
            e->failed = true;
            return;
        }
    }
    if (f.p.top != p->top || f.p.live != p->live || f.p.empty != p->empty ||
        f.p.written != p->written || f.p.access != p->access || f.p.required || f.gather || f.product || f.stores) {
        e->failed = true;
        return;
    }
    // Only the last successful evaluation may change the checkpoint.
    // Temporary slot values in empty registers are visible in FSAVE.
    for (unsigned i = 0; i < 9; ++i) if (p->written & (1u << i))
        vector_transfer(e, true, 16, 16+i, frame, X87_SLOT(extended_fp) + 16*i);
    ext_predicate(e);
    if (p->arithmetic) access_reg(e, true, 4, 9, frame, X87_SLOT(fp_last));
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_status));
    op2(e, 0x2a000400, b, b, 10); // sticky PE from the cumulative inexact bit
    access_reg(e, true, 4, b, frame, X87_SLOT(fp_status));
    op2(e, 0x2a000000, a, a, b);
    access_reg(e, true, 4, a, frame, X87_SLOT(fp_sw));
    insert(e, RS_AX+1, a, 0, 16);
    imm(e, r, first + p->last);
    access_reg(e, true, 4, r, frame, X87_SLOT(fp_id));
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_address));
    access_reg(e, true, 4, b, frame, X87_SLOT(fp_offset));
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_dirty));
    imm(e, r, p->written);
    op2(e, 0x2a000000, b, b, r);
    access_reg(e, true, 4, b, frame, X87_SLOT(fp_dirty));
    fp_edge(e, 0, false);
    unsigned ok = put(e, 0x14000000);
    for (unsigned i = 0; i < f.nfix; ++i) bind(e, f.fix[i], e->n);
    fp_edge(e, 0, false);
    if (prefix) put(e, 0x9e660000 | (6 << 5) | prefix);
    side->guard[side->guards++] = put(e, 0x14000000);
    bind(e, ok, e->n);
}

// A graph checkpoint can be followed by a different integer path.
// Deferred stores occupy V0..V7, so spill the integer edge to the frame
// when they are present. The previous RET target and ADC carry-in must
// survive a rejected first operand.
static void fp_keep_edge(Emit *e, unsigned stores, bool math, bool save)
{
    if (!math && !stores) {
        // Loads and exchanges use W11 as scratch. W9, W10 and the
        // integer flag operands remain live throughout this form.
        put(e, save ? 0x9e670000 | (zero << 5) : 0x9e660000 | zero);
        return;
    }
    if (stores <= 2) { fp_edge(e, stores, save); return; }
    pair(e, save, SLOT(budget), budget, carry);
    pair(e, save, SLOT(lhs), lhs, rhs);
    access_reg(e, save, 4, zero, frame, SLOT(zero_value));
    access_reg(e, save, 4, iterations, frame, SLOT(iterations));
}

static unsigned fp_rotate(unsigned mask, unsigned origin)
{
    return ((mask << origin) | (mask >> (8 - origin))) & 255;
}

// Only called after every effect of the current node is safe. V23/V24
// can now be reused. Keep C0/C3, sticky PE and the last physical TOP in
// the checkpoint. A later failed node must not alter the saved answer.
static void graph_status(Emit *e, const RSBlock *block, const FPStack *f, unsigned top)
{
    const RSX87Plan *p = &block->plan.stack;
    const RSOp *o = block->op + p->last;
    if (f->w == 16) {
        if (!rs_memory(o)) ext_copy(e, 24, fp_reg(f, (p->top + o->imm) & 7));
        ext_copy(e, 23, fp_reg(f, p->top));
        ext_predicate(e);
    } else {
        unsigned left = fp_reg(f, p->top);
        unsigned right = rs_memory(o) ? 24 : fp_reg(f, (p->top + o->imm) & 7);
        put(e, 0x1e202000 | f->prec | (right << 16) | (left << 5)); // FCMP
        cset(e, a, CC);
        cset(e, b, EQ);
        op2(e, 0x2a002000, a, zr, a); // C0 = less
        op2(e, 0x2a003800, a, a, b);  // C3 = equal, including signed zeros
    }
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_sw));
    imm(e, r, 0x7f00); // C0, C1, C2, TOP, C3
    op2(e, 0x0a200000, b, b, r);
    op2(e, 0x2a000000, a, a, b);
    extract(e, b, a, 16, 3, false);
    if (top) add(e, b, b, top);
    insert(e, a, b, 11, 3);
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_status));
    extract(e, b, b, 13, 1, false);
    op2(e, 0x2a001400, a, a, b); // sticky PE at bit 5
    access_reg(e, true, 4, a, frame, X87_SLOT(fp_sw));
    insert(e, RS_AX+1, a, 0, 16);
}

// Entry TOPs are a union. All other facts must hold on every
// incoming edge, including the back edge of a loop. Only a successful
// transaction has a successor. A failed transaction still leaves
// through its ordinary checkpoint with the preceding values in RAM.
typedef struct { unsigned tops, known, live, resident, dirty; } FPInputs;

static bool fp_join(FPInputs *state, FPInputs next)
{
    if (state->tops) {
        next.tops |= state->tops;
        next.known &= state->known & ~(state->live ^ next.live);
        next.live &= next.known;
        next.resident &= state->resident & next.live;
        next.dirty &= state->dirty;
        if (next.tops == state->tops && next.known == state->known &&
            next.live == state->live && next.resident == state->resident &&
            next.dirty == state->dirty) return false;
    }
    *state = next;
    return true;
}

static FPInputs fp_success(FPInputs in, const RSBlock *block, unsigned origin)
{
    const RSX87Plan *p = &block->plan.stack;
    unsigned touched = fp_rotate(p->required | p->empty, origin);
    unsigned after = (origin + p->top) & 7;
    in.known |= touched;
    in.live = (in.live & ~touched) | fp_rotate(p->live, origin);
    for (unsigned i = rs_region_pops(block); i; --i) {
        in.live &= ~(1u << after);
        after = (after + 1) & 7;
    }
    in.tops = 1u << after;
    // Every live slot touched was either produced here or read as an
    // input. graph_status consumes Q23 as scratch after checkpointing.
    in.resident = (in.resident | touched) & in.live;
    if (p->compare) in.resident &= ~128u;
    in.dirty |= fp_rotate(p->written & 255, origin) | (p->written & 256);
    return in;
}

// Capture arithmetic exceptions separately from FST rounding. A store
// before the last arithmetic instruction cannot affect its working
// flags. Test the combined range guards before exposing any writes.
static void fp_narrow_status(FPStack *f, unsigned last, bool prior)
{
    Emit *e = f->e;
    put(e, 0xd53b4420 | 10); // MRS X10,FPSR
    if (prior) op2(e, 0x2a000000, 10, 10, 15);
    bool before = false, after = false;
    if (f->w == 8) for (unsigned i = 0; i < f->stores; ++i) {
        before |= f->width[i] == (4|32);
        if (f->width[i] == 4) {
            if (f->carry_store == i + 1) {
                put(e, 0x1e62401a | (i << 5)); // FCVT S26,Di
                put(e, 0x1e22c35b);            // FCVT D27,S26
                op2(e, 0x7ee0ec00, 27, 27, i); // FACGT D27,D27,Di
                put(e, 0x1e204340 | i);        // FMOV Si,S26
            } else put(e, 0x1e624000 | (i << 5) | i);
            after = true;
        }
    }
    if (after || prior) put(e, 0xd53b4420 | last);
    else mov(e, last, 10);
    if (before) {
        for (unsigned i = 0; i < f->stores; ++i)
            if (f->width[i] == (4|32)) put(e, 0x1e624000 | (i << 5) | i);
        put(e, 0xd53b4420 | a);
    } else mov(e, a, last);
    if (prior) op2(e, 0x2a000000, a, a, 10);
    if (before || after) mov(e, 10, a); // include even overwritten stores in PE
    extract(e, a, a, 0, 4, false); // retry in SoftFloat except for inexact
    fp_guard(f, put(e, 0x35000000 | a));
}

// Install only the two validated rounding bits, keeping traps, flush
// modes and default-NaN handling disabled. Both exits restore the caller.
static void fp_narrow_control(Emit *e)
{
    access_reg(e, false, 4, a, frame, X87_SLOT(fp_round));
    put(e, 0x53000000 | (10 << 16) | (1 << 10) | (a << 5) | a); // UBFIZ Wa,Wa,#22,#2
    put(e, 0xd51b4400 | a); // MSR FPCR,Xa
}

static void graph_stack_fp(Emit *e, const RSBlock *block, unsigned first, const RSRegion *g,
                           unsigned origin, FPInputs in, SideExit *side)
{
    const RSX87Plan *p = &block->plan.stack;
    unsigned precision = g->fp_precision;
    unsigned w = precision == 64 ? 16 : precision == 53 ? 8 : 4;
    FPStack f = {.e = e, .w = w, .prec = w == 8 ? 0x400000u : 0,
                 .origin = origin, .resident = in.resident,
                 .p = {.precision = precision, .data = RS_NO_SEG,
                 .compare = p->compare, .status_tail = p->status_tail}};
    unsigned end = block->plan.count - p->status_tail;
    fp_windows(&f, block);
    e->relative = 0;
    unsigned need = fp_rotate(p->required, origin);
    unsigned tags = need | fp_rotate(p->empty, origin);
    unsigned prove = in.known & ~(need ^ in.live);
    unsigned check = (tags & ~prove) | (in.tops == (1u << origin) ? 0 : RS_FP_TOP);
    if (check) {
        access_reg(e, false, 4, a, frame, X87_SLOT(fp_status));
        imm(e, b, check);
        op2(e, 0x0a000000, a, a, b);
        imm(e, b, (need | (origin << 8)) & check);
        op2(e, 0x6b000000, zr, a, b);
        guard_branch(e, side, NE);
    }

    unsigned changes = 0;
    unsigned stores = 0;
    for (unsigned i = 0; i < block->plan.count; ++i) {
        const RSOp *o = block->op + i;
        if (o->kind == RS_MOV && o->dst < 8) changes |= 1u << o->dst;
        stores += rs_stores(o);
    }
    for (unsigned i = 0; i < 8; i += 2)
        if (changes & (3u << i)) pair(e, true, 4*i, i+1, i+2);
    bool full = p->arithmetic || p->compare;
    fp_keep_edge(e, stores, full, true);
    unsigned last_math = 0, math = 0;
    if (stores || p->arithmetic) {
        if (w == 16) {
            imm(e, 9, 0);
            imm(e, 10, 0);
        } else {
            put(e, 0xd51b443f); // MSR FPSR,XZR
            for (unsigned i = 0; i < end - p->compare; ++i)
                if (block->op[i].kind == RS_X87 &&
                    (!(block->op[i].opcode & 1) || fp_integer_store(block->op+i))) {
                    last_math = i;
                    ++math;
                }
        }
    }
    for (unsigned i = 0; i < end; ++i) {
        const RSOp *o = block->op + i;
        if (math > 1 && i == last_math) {
            put(e, 0xd53b4420 | 15);
            put(e, 0xd51b443f);
        }
        unsigned prior = f.stores;
        if ((rs_memory(o) && !fp_address(&f, o, g->span, i)) ||
            !(o->kind == RS_MOV ? fp_move(&f, o) :
              o->kind == RS_X87 && fp_step(&f, o, i, end))) {
            e->failed = true;
            return;
        }
        if (f.stores != prior && i < last_math) f.width[prior] |= 32;
    }
    if (w != 16 && (stores || p->arithmetic)) fp_narrow_status(&f, 9, math > 1);
    if (f.p.top != p->top || f.p.live != p->live || f.p.required != p->required ||
        f.p.empty != p->empty || f.p.written != p->written || f.p.access != p->access ||
        f.p.data != p->data || f.gather || f.product || f.stores != stores || f.changed != changes) {
        e->failed = true;
        return;
    }
    // No later guard in this node can fail. Only now expose memory and
    // overwrite the last completed floating point state.
    for (unsigned i = 0; i < f.stores; ++i) {
        access_reg(e, false, 8, ptr, frame, X87_SLOT(fp_store) + 8*i);
        unsigned width = f.width[i] & 15;
        if (width == 8 && w == 4) put(e, 0x1e22c000 | (i << 5) | i);
        vector_transfer(e, true, width, i, ptr, 0);
    }
    unsigned dirty = fp_rotate(p->written & 255, origin) | (p->written & 256);
    for (unsigned i = 0; i < 9; ++i) if (p->written & (1u << i)) {
        unsigned k = i == 8 ? 8 : (origin + i) & 7;
        unsigned stride = w == 16 ? 16 : 8;
        vector_transfer(e, true, stride, 16+k, frame, X87_SLOT(fp) + stride*k);
    }
    // An arithmetic instruction replaces the temporary exception
    // flags. FST can independently set inexact while preserving them.
    if (p->arithmetic || stores) {
        if (!p->arithmetic) {
            access_reg(e, false, 4, b, frame, X87_SLOT(fp_last));
            op2(e, 0x2a000000, 9, 9, b);
        }
        access_reg(e, true, 4, 9, frame, X87_SLOT(fp_last));
    }
    access_reg(e, false, 4, b, frame, X87_SLOT(fp_status));
    imm(e, r, tags | RS_FP_TOP | (p->clears_c1 ? RS_FP_CARRY : 0));
    op2(e, 0x0a200000, b, b, r);
    for (unsigned i = rs_region_pops(block); i; --i) fp_pop(&f);
    unsigned top = (origin + f.p.top) & 7;
    imm(e, r, fp_rotate(f.p.live, origin) | (top << 8) |
        (f.p.popped ? RS_FP_POP : 0) | (p->clears_c1 ? RS_FP_C1 : 0) |
        (p->arithmetic ? RS_FP_MATH : 0));
    op2(e, 0x2a000000, b, b, r);
    if (p->arithmetic || stores) {
        extract(e, a, 10, 4, 1, false); // only IXC, never the host's other flags
        op2(e, 0x2a003400, b, b, a);    // ORR Wb,Wb,Wa,LSL #13 (sticky PE)
    }
    if (f.carry_store) {
        put(e, 0x1e260360 | a);         // FMOV Wa,S27
        insert(e, b, a, 15, 1);
    }
    access_reg(e, true, 4, b, frame, X87_SLOT(fp_status));
    imm(e, r, first + p->last);
    access_reg(e, true, 4, r, frame, X87_SLOT(fp_id));
    if (p->data != RS_NO_SEG) {
        imm(e, r, p->data);
        access_reg(e, true, 4, r, frame, X87_SLOT(fp_segment));
        access_reg(e, false, 4, b, frame, X87_SLOT(fp_address));
        access_reg(e, true, 4, b, frame, X87_SLOT(fp_offset));
    }
    if (dirty & ~in.dirty) {
        access_reg(e, false, 4, b, frame, X87_SLOT(fp_dirty));
        imm(e, r, dirty);
        op2(e, 0x2a000000, b, b, r);
        access_reg(e, true, 4, b, frame, X87_SLOT(fp_dirty));
    }
    if (p->compare) graph_status(e, block, &f, top);
    fp_keep_edge(e, stores, full, false);
    unsigned ok = put(e, 0x14000000);
    for (unsigned i = 0; i < f.nfix; ++i) bind(e, f.fix[i], e->n);
    fp_keep_edge(e, stores, full, false);
    for (unsigned i = 0; i < 8; i += 2)
        if (changes & (3u << i)) pair(e, false, 4*i, i+1, i+2);
    side->guard[side->guards++] = put(e, 0x14000000);
    bind(e, ok, e->n);
}

bool rs_lower_x87(const RSBlock *block, unsigned precision, RSCode *out, RSX87Plan *plan)
{
    if ((precision != 24 && precision != 53 && precision != 64) || !block->plan.count ||
        block->plan.count > block->count || block->count > RS_MAX_OPS ||
        block->mode != (RS_OP32 | RS_AS32)) return false;
    Emit emitter = {.words = out->words, .path = RS_USER};
    Emit *e = &emitter;
    FPStack f = {.e = e, .w = precision == 64 ? 16 : precision == 24 ? 4 : 8, .prec = precision == 24 ? 0 : 0x400000,
                 .p = {.precision = precision, .data = RS_NO_SEG}};
    // Only the suffix admitted by rs_x87_compile may follow FNSTSW.
    unsigned end = block->plan.count;
    if (end && block->op[end-1].kind == RS_JCC) --end;
    if (end && block->op[end-1].kind == RS_TEST) --end;
    if (end && block->op[end-1].kind == RS_X87 && block->op[end-1].dst == RS_AX) {
        --end;
        f.p.status_tail = block->plan.count - end;
    } else if (end != block->plan.count) return false;
    if (!end) return false;
    f.p.compare = fp_condition(block->op + end-1);
    fp_windows(&f, block);
    // x9..x11 are private to this leaf. Host FPCR and FPSR are restored
    // on both exits. A guest word is never written to a system register.
    preserve(e, true);
    access_reg(e, false, 8, ram, frame, X87_SLOT(ram));
    access_reg(e, false, 8, pc_base, frame, X87_SLOT(code));
    for (unsigned i = 0; i < 8; i += 2) pair(e, false, 4*i, i+1, i+2);
    if (f.w == 16) {
        imm(e, 9, 0);
        imm(e, 10, 0);
    } else {
        put(e, 0xd53b4400 | 9);
        put(e, 0xd53b4420 | 11);
        fp_narrow_control(e);
        put(e, 0xd51b443f);
    }
    // The SoftFloat working flags contain just the last arithmetic
    // operation and subsequent stores. The status word accumulates all.
    int last_math = -1;
    for (unsigned i = 0; i < end - f.p.compare; ++i)
        if (block->op[i].kind == RS_X87 && (!(block->op[i].opcode & 1) || fp_integer_store(block->op+i) ||
            (block->op[i].opcode == 0xd9 && !rs_memory(block->op + i) &&
             (block->op[i].imm == 0xfa || block->op[i].imm == 0xfc)))) last_math = (int)i;
    f.p.arithmetic = last_math >= 0;
    unsigned ip = 0, count = 0;
    for (unsigned i = 0; i < block->plan.count; ++i) {
        const RSOp *o = block->op + i;
        if (i >= end) {
            if (o->mode != block->mode || !o->cycles || rs_memory(o)) return false;
            f.p.clocks += o->cycles;
            ip += o->len;
            continue;
        }
        if (o->mode != block->mode || o->extra || !o->cycles ||
            (o->base >= 8 && o->base != RS_NONE) || (o->index >= 8 && o->index != RS_NONE) ||
            o->scale > 3) return false;
        if (f.w != 16 && (int)i == last_math) {
            put(e, 0xd53b4420 | 15); // cumulative FPSR before the final operation
            put(e, 0xd51b443f);
        }
        unsigned prior = f.stores;
        if (rs_memory(o) && !fp_address(&f, o, block->size, i)) return false;
        if (o->kind == RS_MOV) {
            if (!fp_move(&f, o)) return false;
        } else if (o->kind == RS_X87 && o->dst != RS_AX) {
            if (!fp_step(&f, o, i, end)) return false;
            if (f.stores != prior && (int)i < last_math) f.width[prior] |= 32;
            f.p.last = i;
            f.p.ip = ip;
            ++count;
        } else return false;
        f.p.clocks += o->cycles;
        ip += o->len;
    }
    bool short_stack = (!f.p.compare && !f.p.status_tail) ||
                       (f.p.compare && f.p.status_tail == 3 && block->op[end-1].opcode != 0xd9);
    if (f.gather || f.product || !count || (count < 3 && !short_stack) || ip != block->plan.size) return false;
    if (f.w == 16) {
        access_reg(e, true, 4, 9, frame, X87_SLOT(fp_last));
        for (unsigned i = 0; i < 9; ++i) if (f.p.written & (1u << i))
            vector_transfer(e, true, 16, 16+i, frame, X87_SLOT(extended_fp) + 16*i);
    } else {
        fp_narrow_status(&f, 15, f.p.arithmetic);
        access_reg(e, true, 4, 15, frame, X87_SLOT(fp_last));
        for (unsigned i = 0; i < 9; ++i) if (f.p.written & (1u << i))
            vector_transfer(e, true, 8, 16+i, frame, X87_SLOT(fp) + 8*i);
    }
    for (unsigned i = 0; i < 8; ++i) if (f.changed & (1u << i))
        access_reg(e, true, 4, i+1, frame, 4*i);
    for (unsigned i = 0; i < f.stores; ++i) {
        unsigned width = f.width[i] & 15;
        access_reg(e, false, 8, ptr, frame, X87_SLOT(fp_store) + 8*i);
        // Widening the stored single to a double is exact.
        // Narrow conversions have already passed the exception guards.
        if (width == 8 && f.w == 4)
            put(e, 0x1e22c000 | (i << 5) | i); // FCVT D,S
        vector_transfer(e, true, width, i, ptr, 0);
    }
    if (f.carry_store) {
        put(e, 0x1e260360 | a); // FMOV Wa,S27
        insert(e, 10, a, 6, 1); // private result bit, separate from IXC
    }
    access_reg(e, true, 4, 10, frame, X87_SLOT(fp_status));
    // A failure leaves the sentinel installed by the caller.
    for (unsigned i = 0; i < f.nfix; ++i) bind(e, f.fix[i], e->n);
    if (f.w != 16) {
        put(e, 0xd51b4400 | 9);
        put(e, 0xd51b4420 | 11);
    }
    preserve(e, false);
    put(e, 0xd65f03c0);
    if (e->failed) return false;
    out->bytes = 4 * e->n;
    *plan = f.p;
    return true;
}
#undef X87_SLOT
