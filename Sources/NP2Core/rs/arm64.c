// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// AArch64 code generator for the bounded RS integer IR. Never accepts
// machine words or branch displacements from guest code. No calls out,
// no stack, no embedded RAM pointers, no access to Apple's reserved x18.
#include "lower.h"

enum {
    frame = 0,  // x0; w1..w8 always hold full x86 GPRs
    budget = 9, carry = 10, zero = 11, a = 12, b = 13, r = 14, iterations = 15,
    lhs = 16, rhs = 17, first_pointer = 19, zr = 31,
    EQ = 0, NE = 1, CS = 2, CC = 3, HI = 8, GE = 10
};
enum { capacity = RS_HOST_MAX_CODE / 4 };
_Static_assert(capacity < 8192, "keep all TBZ and TBNZ targets within signed imm14");
typedef struct {
    uint32_t *words;
    unsigned n;
    bool failed, promoted, checked;
    unsigned path, data_base, relative, displacement;
    bool indexed;
    unsigned user_add_end;
} Emit;
_Static_assert(sizeof(RSFrame) <= RS_HOST_MAX_FRAME, "frame does not fit");
_Static_assert(offsetof(RSFrame, window) == 64, "check frame layout");
_Static_assert(first_pointer + RS_MAX_MEMORY <= 29, "reserved register");
#define SLOT(field) ((unsigned)offsetof(RSFrame, field))

static unsigned put(Emit *e, uint32_t word)
{
    if (e->n >= capacity) { e->failed = true; return 0; }
    e->words[e->n] = word;
    return e->n++;
}

static void bind(Emit *e, unsigned fixup, unsigned target)
{
    if (e->failed || fixup >= e->n || target > e->n) { e->failed = true; return; }
    // The buffer bound guarantees even the shortest branch fits.
    uint32_t *p = e->words + fixup;
    int d = (int)target - (int)fixup;
    if (*p == 0x14000000) *p |= (unsigned)d & 0x03ffffff;
    else if ((*p & 0x7e000000) == 0x36000000) *p |= ((unsigned)d & 0x3fff) << 5; // TBZ/TBNZ
    else *p |= ((unsigned)d & 0x7ffff) << 5;
}

static void pair(Emit *e, bool store, unsigned offset, unsigned t, unsigned t2)
{
    put(e, (store ? 0x29000000 : 0x29400000) | (offset / 4 << 15) | (t2 << 10) | t);
}

static void access_reg(Emit *e, bool store, unsigned w, unsigned reg, unsigned base, unsigned off)
{
    uint32_t op = w == 1 ? 0x39000000 : w == 2 ? 0x79000000 :
                  w == 4 ? 0xb9000000 : 0xf9000000;
    put(e, op | (!store << 22) | (off / w << 10) | (base << 5) | reg);
}

static void imm(Emit *e, unsigned d, uint32_t v)
{
    if ((v >> 16) == 65535) {
        put(e, 0x12800000 | ((~v & 65535) << 5) | d); // movn
    } else {
        put(e, 0x52800000 | ((v & 65535) << 5) | d);
        if (v >> 16) put(e, 0x72a00000 | ((v >> 16) << 5) | d);
    }
}

static void mov(Emit *e, unsigned d, unsigned source)
{
    if (d != source) put(e, 0x2a0003e0 | (source << 16) | d);
}

static void add(Emit *e, unsigned d, unsigned s, int delta)
{
    unsigned v = delta < 0 ? (unsigned)-delta : (unsigned)delta;
    if (!v) { mov(e, d, s); return; }
    if (v > 4095) { e->failed = true; return; }
    put(e, (delta < 0 ? 0x51000000 : 0x11000000) | (v << 10) | (s << 5) | d);
}

static void extract(Emit *e, unsigned d, unsigned s, unsigned bit, unsigned bits, bool sign)
{
    if (bits == 32) { mov(e, d, s); return; }
    put(e, (sign ? 0x13000000 : 0x53000000) | (bit << 16) |
           ((bit + bits - 1) << 10) | (s << 5) | d);
}

static void insert(Emit *e, unsigned d, unsigned s, unsigned bit, unsigned bits)
{
    if (bits == 32) { mov(e, d, s); return; }
    put(e, 0x33000000 | (((32 - bit) & 31) << 16) | ((bits - 1) << 10) | (s << 5) | d);
}

static unsigned read_reg(Emit *e, unsigned temp, unsigned reg, unsigned w)
{
    if (w == 4) return reg + 1;
    bool high = w == 1 && reg >= 4;
    extract(e, temp, (high ? reg - 4 : reg) + 1, high ? 8 : 0, w * 8, false);
    return temp;
}

static void write_reg(Emit *e, unsigned reg, unsigned w, unsigned src)
{
    bool high = w == 1 && reg >= 4;
    insert(e, (high ? reg - 4 : reg) + 1, src, high ? 8 : 0, w * 8);
}

static void op2(Emit *e, uint32_t opcode, unsigned dst, unsigned x, unsigned y)
{
    put(e, opcode | (y << 16) | (x << 5) | dst);
}

static void cset(Emit *e, unsigned d, unsigned cond)
{
    put(e, 0x1a9f07e0 | ((cond ^ 1) << 12) | d);
}

static void address_into(Emit *e, const RSOp *o, unsigned d)
{
    if (o->base == RS_NONE) imm(e, d, o->disp);
    else if (o->disp <= 4095 || o->disp >= 0xfffff001)
        add(e, d, o->base + 1, (int32_t)o->disp);
    else {
        imm(e, d, o->disp);
        op2(e, 0x0b000000, d, o->base + 1, d);
    }
    if (o->index != RS_NONE) op2(e, 0x0b000000 | (o->scale << 10), d, d, o->index + 1);
    if (!(o->mode & RS_AS32)) extract(e, d, d, 0, 16, false);
}

static void address(Emit *e, const RSOp *o) { address_into(e, o, a); }

static unsigned guard(Emit *e, const RSOp *o, unsigned i)
{
    unsigned offset = SLOT(window) + i * sizeof(RSWindow);
    unsigned p = first_pointer + i;
    pair(e, false, offset + 8, b, r);
    address(e, o);
    op2(e, 0x4b000000, b, a, b); // unsigned delta, wraps below first
    op2(e, 0x6b000000, zr, b, r);
    unsigned fail = put(e, 0x54000000 | HI);
    access_reg(e, false, 8, p, frame, offset);
    op2(e, 0x8b000000, p, p, a); // x(a) is zero extended
    return fail;
}

// At a successful guard, b = address - first, r = span, a = address.
// Cache how many *more* laps are legal for every moving operand. The
// window already stops at the 32-bit wrap. A 16-bit offset can wrap
// inside a wider window, so constrain the forward distance there too.
static void stride_limit(Emit *e, const RSOp *o, int step, unsigned cap, bool first)
{
    if (step < 0) mov(e, r, b);
    else {
        op2(e, 0x4b000000, r, r, b);
        if (!(o->mode & RS_AS32)) {
            imm(e, b, 65535);
            op2(e, 0x4b000000, b, b, a);
            op2(e, 0x6b000000, zr, b, r);
            op2(e, 0x1a800000 | (CC << 12), r, b, r);
        }
    }
    unsigned shift = __builtin_ctz((unsigned)(step < 0 ? -step : step));
    if (shift) extract(e, r, r, shift, 32 - shift, false);
    if (first) mov(e, cap, r);
    else {
        op2(e, 0x6b000000, zr, r, cap);
        op2(e, 0x1a800000 | (CC << 12), cap, r, cap);
    }
}

// Return a register and whether nonzero denotes true. Z is represented
// by the last truncated result. Branches on Z need no flag packing.
static unsigned predicate(Emit *e, const RSOp *o, bool *nz)
{
    unsigned aw = o->mode & RS_AS32 ? 4 : 2;
    if (o->kind == RS_JCXZ || o->kind == RS_LOOP) {
        *nz = o->kind == RS_LOOP;
        unsigned count = RS_CX + 1;
        if (*nz) {
            add(e, a, count, -1);
            write_reg(e, RS_CX, aw, a);
        }
        count = read_reg(e, a, RS_CX, aw);
        if (o->kind == RS_LOOP && o->cc != 2) {
            put(e, 0x7100001f | (zero << 5));
            op2(e, 0x1a800000 | ((o->cc ? EQ : NE) << 12), a, count, zr);
            return a;
        }
        return count;
    }
    *nz = (o->cc & 1) != 0;
    if (o->cc < 4) { *nz = !*nz; return carry; }
    if (o->cc < 6) return zero;
    // JA/JBE: !CF && !ZF. Select 0 if C, zero_value otherwise.
    put(e, 0x7100001f | (carry << 5));
    op2(e, 0x1a800000 | (EQ << 12), r, zero, zr);
    return r;
}

// x86 O/NO, S/NS, P/NP, L/GE and LE/G. Parity leaves Z set for
// even popcount. Other conditions still use the live C/Z registers.
static unsigned host_condition(unsigned cc)
{
    static const uint8_t map[] = {6,7,0,0,0,0,0,0,4,5,0,1,11,10,13,12};
    return map[cc & 15];
}

static unsigned conditional(Emit *e, const RSOp *o, bool when)
{
    if (rs_host_condition(o))
        return put(e, 0x54000000 | (host_condition(o->cc) ^ !when));
    bool nz;
    unsigned test = predicate(e, o, &nz);
    return put(e, (nz == when ? 0x35000000 : 0x34000000) | test);
}

static unsigned shift(Emit *e, const RSOp *o, unsigned x, unsigned need, unsigned result)
{
    unsigned n = o->imm, bits = o->width * 8;
    if (!n) return x;
    // At the 386 byte carry boundary all three results are zero.
    // Retain the full count in the IR for accounting and snapshots.
    if ((o->mode & RS_386) && bits == 8 && o->kind >= RS_SHL &&
        o->kind != RS_SAR && !(n & 7)) n = 8;
    if (o->kind <= RS_ROR) {
        // Repeat sub-word operands inside a 32-bit word before EXTR.
        if (bits == 8) insert(e, x, x, 8, 8);
        if (bits <= 16) insert(e, x, x, 16, 16);
        unsigned rotation = o->kind == RS_ROL ? 32 - n : n;
        op2(e, 0x13800000 | (rotation << 10), result, x, x);
        if (need & NEED_C) extract(e, carry, result, o->kind == RS_ROL ? 0 : bits - 1, 1, false);
    } else if (o->kind == RS_SHL || o->kind == RS_SAL) {
        if (need & NEED_C) {
            if (n > bits) mov(e, carry, zr);
            else extract(e, carry, x, bits - n, 1, false);
        }
        put(e, 0x53000000 | ((32 - n) << 16) | ((31 - n) << 10) | (x << 5) | result);
    } else {
        bool sign = o->kind == RS_SAR;
        if (sign && bits < 32) extract(e, x, x, 0, bits, true);
        if (need & NEED_C) extract(e, carry, x, n - 1, 1, false);
        extract(e, result, x, n, 32 - n, sign);
    }
    return result;
}

// x86 and Arm both mask the shift to five bits. Charge just that
// amount, even for shifts larger than an 8- or 16-bit destination.
// CL == 0 keeps all prior flags. The operands saved before this point
// also cover a shift of CL itself, or a side exit at the next load.
static unsigned variable_shift(Emit *e, const RSOp *o, unsigned x, unsigned y, unsigned need)
{
    unsigned bits = o->width * 8;
    bool left = o->kind == RS_SHL || o->kind == RS_SAL;
    bool sign = o->kind == RS_SAR;
    uint32_t op = left ? 0x1ac02000 : sign ? 0x1ac02800 : 0x1ac02400; // LSLV, ASRV, LSRV
    if (sign && bits < 32) extract(e, x, x, 0, bits, true);
    extract(e, b, y, 0, 5, false);
    op2(e, 0x4b000000, budget, budget, b);
    op2(e, op, r, x, b);
    if (need & (NEED_C | NEED_Z)) {
        unsigned skip = put(e, 0x34000000 | b); // cbz
        if (need & NEED_C) {
            if ((o->mode & RS_386) && bits == 8 && !sign) {
                put(e, 0x7200081f | (b << 5)); // tst count, #7
                imm(e, carry, 8);
                op2(e, 0x1a800000 | (EQ << 12), b, carry, b);
            }
            add(e, b, b, -1);
            op2(e, op, b, x, b);
            extract(e, carry, b, left ? bits - 1 : 0, 1, false);
        }
        if (need & NEED_Z) extract(e, zero, r, 0, bits, false);
        bind(e, skip, e->n);
    }
    return r;
}

static unsigned arithmetic(Emit *e, const RSOp *o, unsigned x, unsigned y, unsigned need, unsigned result)
{
    unsigned k = o->kind;
    bool sub = k == RS_SUB || k == RS_SBB || k == RS_CMP || k == RS_NEG;
    bool with_carry = k == RS_ADC || k == RS_SBB;
    bool flags = (need & (NEED_C | NEED_NZCV)) && o->width == 4;
    if (k == RS_NEG) { y = x; x = zr; }
    if (with_carry && o->width == 4) {
        if (sub) op2(e, 0x6b000000, zr, zr, carry); // C = !borrow
        else put(e, 0x7100041f | (carry << 5)); // cmp carry, #1
        op2(e, (sub ? 0x5a000000 : 0x1a000000) | (flags << 29), result, x, y);
    } else {
        if (with_carry) {
            op2(e, 0x0b000000, b, y, carry);
            y = b;
        }
        op2(e, (sub ? 0x4b000000 : 0x0b000000) | (flags << 29), result, x, y);
    }
    if (flags && (need & NEED_C)) cset(e, carry, sub ? CC : CS);
    else if (need & NEED_C) extract(e, carry, result, o->width * 8, 1, false);
    return result;
}

// For sub-word arithmetic, align the operands with bit 31 before
// forming NZCV, so signed overflow and the sign bit refer to the guest
// width. For logic, adding zero clears V. No host flag survives an edge.
static void signed_flags(Emit *e, unsigned k, unsigned w, unsigned x, unsigned y, unsigned value)
{
    unsigned shift = 32 - w * 8;
    if (k == RS_AND || k == RS_OR || k == RS_XOR || k == RS_TEST) {
        op2(e, 0x2b000000 | (shift << 10), zr, zr, value);
    } else if (shift && (k == RS_INC || k == RS_DEC)) {
        imm(e, b, 1u << shift);
        op2(e, 0x0b000000 | (shift << 10), a, zr, x);
        op2(e, k == RS_INC ? 0x2b000000 : 0x6b000000, zr, a, b);
    } else if (shift) {
        if (k == RS_NEG) op2(e, 0x6b000000 | (shift << 10), zr, zr, x);
        else {
            op2(e, 0x0b000000 | (shift << 10), a, zr, x);
            op2(e, (k == RS_ADD ? 0x2b000000 : 0x6b000000) | (shift << 10), zr, a, y);
        }
    }
}

static void parity_flags(Emit *e, unsigned value)
{
    op2(e, 0x4a401000, a, value, value); // eor w12, result, result, lsr #4
    op2(e, 0x4a400800, a, a, a);
    op2(e, 0x4a400400, a, a, a);
    put(e, 0x7200001f | (a << 5)); // tst w12, #1
}

static uint32_t user_add(unsigned p)
{
    return 0x8b204000 | (a << 16) | (p << 5) | p; // ADD Xp,Xp,Wa,UXTW
}

// Only a single-use scalar read may consume a pending address.
// Reuse the ADD slot without moving any previously bound branch.
// A saved pointer, alias check or intervening operation ends the match.
static bool fold_user_load(Emit *e, unsigned p, unsigned width, unsigned dst)
{
    if (e->failed || !e->n || e->n != e->user_add_end ||
        e->words[e->n - 1] != user_add(p)) return false;
    uint32_t op;
    switch (width) {
    case 1: op = 0x38604800; break;
    case 2: op = 0x78604800; break;
    case 4: op = 0xb8604800; break;
    case 8: op = 0xf8604800; break;
    default: return false;
    }
    e->words[e->n - 1] = op | (a << 16) | (p << 5) | dst; // LDR [Xp,Wa,UXTW]
    return true;
}

// A region can retain the validated 32-bit guest offset and its
// separate RAM base. Fold their sum into the load/store addressing
// mode. Ordinary chains and promoted words keep their pointer ABI.
static void operand(Emit *e, bool store, unsigned w, unsigned reg, unsigned p)
{
    if (e->relative) {
        uint32_t op = w == 1 ? 0x38000000 : w == 2 ? 0x78000000 : 0xb8000000;
        put(e, op | (!store << 22) | (e->displacement << 12) | (e->relative << 5) | reg);
        return;
    }
    if (!e->indexed) {
        if (!store && fold_user_load(e, p, w, reg)) return;
        access_reg(e, store, w, reg, p, 0);
        return;
    }
    uint32_t op = w == 1 ? 0x38206800 : w == 2 ? 0x78206800 : 0xb8206800;
    op2(e, op | (!store << 22), reg, e->data_base, p);
}

// Return the register holding the result. Later consumers in a region
// (parity and the overflow shadow) must use the same register.
static unsigned lower_op(Emit *e, const RSOp *o, unsigned need, bool snapshot,
                         unsigned ptr, const RSOp *skip, int adjustment)
{
    unsigned k = o->kind, w = o->width, sw = rs_src_width(o);
    if (k == RS_NOP) return zr;
    // A full-width result needs no merge with the old destination.
    // Keep a temporary for conditional writes, read-only comparisons
    // and exchanges. All operand snapshots precede the destination.
    unsigned result = r;
    if (w == 4 && !skip && k != RS_CMP && k != RS_TEST && k != RS_XCHG) {
        if (o->dst < 8) result = o->dst + 1;
        else if (o->dst == RS_MEM && e->promoted) result = ptr;
    }
    unsigned x = zr, y = zr, value = result;
    if (k == RS_IMUL && o->opcode != 0x0f) {
        imm(e, a, o->imm);
        x = a;
    } else if (k != RS_MOV && k != RS_MOVSX && k != RS_MOVZX && k != RS_LEA && k != RS_SET) {
        if (o->dst == RS_MEM && e->promoted) x = ptr;
        else if (o->dst == RS_MEM) { operand(e, false, w, a, ptr); x = a; }
        else x = read_reg(e, a, o->dst, w);
    }
    if (o->src == RS_MEM && e->promoted) y = ptr;
    else if (o->src == RS_MEM) { operand(e, false, sw, b, ptr); y = b; }
    else if (o->src < 8) y = read_reg(e, b, o->src, sw);
    else if (o->src == RS_IMM && o->imm && !rs_is_shift(k)) {
        imm(e, b, o->imm);
        y = b;
    }
    if (snapshot) {
        mov(e, lhs, x);
        mov(e, rhs, y);
        if (k == RS_ADC || k == RS_SBB) access_reg(e, true, 4, carry, frame, SLOT(carry_in));
    }
    switch (k) {
    case RS_MOV: case RS_MOVZX: value = y; break;
    case RS_MOVSX: extract(e, result, y, 0, sw * 8, true); break;
    case RS_LEA: address(e, o); value = a; break;
    case RS_XCHG:
        mov(e, result, y);
        write_reg(e, o->src, w, x);
        break;
    case RS_IMUL: op2(e, 0x1b007c00, result, x, y); break;
    case RS_BSWAP: put(e, 0x5ac00800 | (x << 5) | result); break;
    case RS_NOT: put(e, 0x2a2003e0 | (x << 16) | result); break;
    case RS_INC: case RS_DEC:
        if (w == 4 && (need & NEED_NZCV)) {
            // Host NZCV is local. The guest carry register is preserved.
            put(e, (k == RS_INC ? 0x31000400 : 0x71000400) | (x << 5) | result);
        } else add(e, result, x, k == RS_INC ? 1 : -1);
        break;
    case RS_CMOV: case RS_SET: {
        unsigned cond;
        if (rs_host_condition(o)) cond = host_condition(o->cc);
        else {
            bool nz;
            unsigned test = predicate(e, o, &nz);
            put(e, 0x7100001f | (test << 5));
            cond = nz ? NE : EQ;
        }
        if (k == RS_SET) cset(e, result, cond);
        else op2(e, 0x1a800000 | (cond << 12), result, y, x);
        break;
    }
    case RS_AND: case RS_OR: case RS_XOR: case RS_TEST:
        op2(e, k == RS_XOR ? 0x4a000000 : k == RS_OR ? 0x2a000000 : 0x0a000000, result, x, y);
        if (need & NEED_C) mov(e, carry, zr);
        break;
    default:
        if (rs_variable_shift(o)) {
            value = variable_shift(e, o, x, y, need);
            need &= ~NEED_Z;
        } else value = rs_is_shift(k) ? shift(e, o, x, need, result) :
                       arithmetic(e, o, x, y, need, result);
        break;
    }
    if (need & NEED_NZCV) signed_flags(e, k, w, x, y, value);
    if (need & NEED_PARITY) parity_flags(e, value);
    if (need & NEED_Z) extract(e, zero, value, 0, w * 8, false);
    if (k == RS_TEST || k == RS_CMP) return value;
    if (skip) {
        // If-conversion for non-trapping register writes whose flags
        // have no users. CSEL must select the cycle cost too.
        unsigned cond;
        if (rs_host_condition(skip)) cond = host_condition(skip->cc);
        else {
            bool nz;
            unsigned test = predicate(e, skip, &nz);
            put(e, 0x7100001f | (test << 5));
            cond = nz ? NE : EQ;
        }
        unsigned old = o->dst + 1;
        op2(e, 0x1a800000 | (cond << 12), r, old, value);
        value = r;
        if (adjustment) {
            add(e, a, budget, -adjustment);
            op2(e, 0x1a800000 | (cond << 12), budget, a, budget);
        }
    }
    if (o->dst == RS_MEM && e->promoted) mov(e, ptr, value);
    else if (o->dst == RS_MEM) operand(e, true, w, value, ptr);
    else write_reg(e, o->dst, w, value);
    return value;
}

// Delay all bookkeeping until after every guard. Mark precisely the
// bytes written, including unaligned words and dwords in either bank.
static void mark_dirty(Emit *e, unsigned i, unsigned width)
{
    access_reg(e, false, 8, a, frame, SLOT(dirty) + 8*i);
    unsigned skip = put(e, 0xb4000000 | a); // CBZ X12 for plain RAM
    op2(e, 0x8b000000, a, first_pointer + i, a);
    access_reg(e, false, 4, b, frame, SLOT(plane_mask));
    access_reg(e, false, width, r, a, 0);
    op2(e, 0x2a000000, r, r, b);
    access_reg(e, true, width, r, a, 0);
    bind(e, skip, e->n);
}

// Select at each destination so the next instruction sees the correct
// value even if registers overlap. Keep NZCV live across this short span.
// No conditional read of memory, flag consumer, or second destination.
static bool selectable(const RSOp *op, const RSFlow *flow, unsigned i, unsigned end)
{
    if (end > i + 3) return false;
    for (unsigned j = i + 1; j < end; ++j) {
        const RSOp *body = op + (j - i);
        if (body->width == 1 || flow->need[j] || rs_memory(body) || body->dst >= 8 ||
            body->kind == RS_XCHG || body->kind == RS_TEST || body->kind == RS_CMP ||
            body->kind == RS_CMOV || rs_uses(body)) return false;
    }
    return true;
}

#include "chain.h"
#include "arm64_packed.h"

// The low word of X19..X26 or V19..V26 holds a cached RAM value.
// Check every relationship before the first load. Failure (including
// aliasing through a second PTE) makes no change to either CPU or RAM.
static void load_words(Emit *e, const RSBlock *block, const RSFlow *flow, unsigned *fail)
{
    const RSPlan *p = &block->plan;
    for (unsigned i = 1; i < p->nmem; ++i) {
        int32_t d = (int32_t)(block->op[p->memory[i]].disp - block->op[p->memory[0]].disp);
        unsigned other = first_pointer;
        if (d) {
            put(e, (d < 0 ? 0xd1000000 : 0x91000000) | ((unsigned)(d < 0 ? -d : d) << 10) |
                   (first_pointer << 5) | a);
            other = a;
        }
        op2(e, 0xeb000000, zr, first_pointer + i, other);
        fail[p->nmem + i - 1] = put(e, 0x54000000 | NE);
    }
    for (unsigned i = 0; i < p->nmem; ++i) {
        if (flow->slot[i] != i) continue;
        const RSOp *o = &block->op[p->memory[i]];
        if (rs_stores(o) && (o->kind == RS_MOV || o->kind == RS_PACK)) continue;
        unsigned reg = first_pointer + i;
        if (p->bank) vector_transfer(e, false, p->bank, reg, reg, 0);
        else access_reg(e, false, 4, reg, reg, 0);
    }
}

// All addresses were proved invariant. Restore the pointer using
// exactly the same offset expression and window as the original guard.
static void store_words(Emit *e, const RSBlock *block, const RSFlow *flow)
{
    const RSPlan *p = &block->plan;
    if (!flow->writeback) return;
    unsigned skip = put(e, 0x34000000 | iterations);
    for (unsigned i = 0; i < p->nmem; ++i) {
        if (!(flow->writeback & (1u << i))) continue;
        unsigned reg = first_pointer + i;
        if (p->bank) vector_transfer(e, true, p->bank, reg, reg, 0);
        else {
            access_reg(e, false, 8, b, frame, SLOT(window) + i * sizeof(RSWindow));
            address(e, &block->op[p->memory[i]]);
            op2(e, 0x8b000000, b, b, a);
            access_reg(e, true, 4, reg, b, 0);
        }
    }
    bind(e, skip, e->n);
}

// An isolated register delay consumes guest time even when it has no
// visible body. Solve only whole laps up to the *current* deadline.
// The scheduler still runs interrupts, DMA and the final partial lap.
static bool delay_loop(Emit *e, const RSBlock *block, const RSFlow *flow)
{
    const RSPlan *p = &block->plan;
    const RSOp *end = block->op + p->count - 1;
    if (!p->loop || p->nmem || p->conditional) return false;
    const RSOp *change = NULL;
    for (const RSOp *o = block->op; o < end; ++o) {
        if (o->kind == RS_NOP) continue;
        if (change || o->dst >= 8 ||
            (o->kind != RS_DEC && o->kind != RS_INC &&
             !((o->kind == RS_SUB || o->kind == RS_ADD) && o->src == RS_IMM && o->imm == 1)))
            return false;
        change = o;
    }
    if (change) {
        if (end->kind != RS_JCC || end->cc != 5) return false;
    } else if (end->kind != RS_JMP && !(end->kind == RS_LOOP && end->cc == 2)) return false;

    // Count *additional* taken laps. A zero-valued byte, word or
    // dword counter wraps, allowing exactly 2^width trips if time permits.
    access_reg(e, false, 4, budget, frame, SLOT(budget));
    add(e, b, budget, -(int)p->minimum);
    imm(e, a, flow->cycles - end->cycles + rs_branch_cost(end));
    op2(e, 0x1ac00800, iterations, b, a); // udiv
    unsigned w = change ? change->width : end->mode & RS_AS32 ? 4 : 2;
    unsigned reg = change ? change->dst : RS_CX;
    unsigned index = w == 1 ? reg & 3 : reg;
    bool up = change && (change->kind == RS_INC || change->kind == RS_ADD);
    unsigned x = index + 1, old = zr;
    if (end->kind != RS_JMP) {
        access_reg(e, false, 4, x, frame, 4 * index);
        old = read_reg(e, r, reg, w);
        if (up) put(e, 0x2a2003e0 | (old << 16) | b); // ~x = (-x) - 1
        else add(e, b, old, -1);
        extract(e, b, b, 0, w * 8, false);
        op2(e, 0x6b000000, zr, b, iterations);
        op2(e, 0x1a800000 | (CC << 12), iterations, b, iterations);
    }
    add(e, iterations, iterations, 1);
    put(e, 0x1b008000 | (a << 16) | (budget << 10) | (iterations << 5) | budget); // msub
    if (end->kind == RS_JMP) imm(e, a, RS_TAKEN);
    else {
        op2(e, up ? 0x0b000000 : 0x4b000000, r, old, iterations);
        extract(e, r, r, 0, w * 8, false);
        if (change) {
            // Preserve the operands of the final INC/DEC/ADD/SUB so
            // the ordinary exit reconstructs every flag, including CF.
            add(e, lhs, r, up ? -1 : 1);
            extract(e, lhs, lhs, 0, w * 8, false);
            imm(e, rhs, 1);
            pair(e, true, SLOT(lhs), lhs, rhs);
        }
        write_reg(e, reg, w, r);
        access_reg(e, true, 4, x, frame, 4 * index);
        put(e, 0x7100001f | (r << 5));
        add(e, a, budget, (int)rs_branch_cost(end) - end->cycles);
        op2(e, 0x1a800000 | (EQ << 12), budget, a, budget);
        cset(e, a, NE);
    }
    access_reg(e, true, 4, budget, frame, SLOT(budget));
    pair(e, true, SLOT(taken), a, iterations);
    put(e, 0xd65f03c0);
    return true;
}

bool rs_arm64(const RSBlock *block, const RSFlow *flow, RSCode *out)
{
    Emit storage = { .words = out->words };
    Emit *e = &storage;
    const RSPlan *p = &block->plan;
    const RSOp *last = &block->op[p->count - 1];
    if (delay_loop(e, block, flow)) {
        out->bytes = e->n * 4;
        return !e->failed;
    }
    unsigned fail[2 * RS_MAX_MEMORY];
    unsigned guards = p->promoted ? 2 * p->nmem - 1 : p->nmem;
    unsigned saved = p->nmem + p->strided;
    unsigned cap = first_pointer + p->nmem;
    e->promoted = p->promoted;
    e->checked = p->checked;
    for (unsigned i = 0; i < 8; i += 2) pair(e, false, 4 * i, i + 1, i + 2);
    for (unsigned i = 0; i < saved; ++i)
        access_reg(e, true, 8, first_pointer + i, frame, SLOT(saved) + 8 * i);
    pair(e, false, SLOT(budget), budget, carry);
    access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    mov(e, iterations, zr);
    // A guard may fail before the first arithmetic operation.
    if (p->nmem && p->writer) { mov(e, lhs, zr); mov(e, rhs, zr); }

    if (p->bank) vector_bank(e, p, false);
    // Keep the remaining budget relative to the earliest next lap.
    // SUBS at the backedge supplies the deadline test for free. Video
    // waits vary between entries and retain their ordinary comparison.
    unsigned reserve = p->loop && !p->video ? p->minimum : 0;
    if (reserve) add(e, budget, budget, -(int)reserve);
    // Hoist only proven invariants. Guard failure still exits before
    // the first write, with zero completed iterations. Moving the
    // guard must not move a guest load, store or dirty-bit update.
    for (unsigned i = 0; i < p->nmem; ++i)
        if (flow->invariant & (1u << i)) fail[i] = guard(e, &block->op[p->memory[i]], i);
    if (p->promoted) load_words(e, block, flow, fail);
    unsigned recheck = e->n, memory = 0;
    bool first = true;
    for (unsigned i = 0; i < p->nmem; ++i) {
        if (flow->invariant & (1u << i)) continue;
        const RSOp *o = &block->op[p->memory[i]];
        fail[i] = guard(e, o, i);
        if (p->strided) stride_limit(e, o, flow->stride[i], cap, first);
        first = false;
    }
    unsigned top = e->n;
    if (p->video) {
        access_reg(e, false, 4, a, frame, SLOT(waits));
        op2(e, 0x4b000000, budget, budget, a);
    }
    unsigned pending = 0, join = 0, escape = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        if (join && i == join) { bind(e, pending, e->n); join = 0; }
        const RSOp *op = &block->op[i];
        if (i + 1 == p->count && op->kind >= RS_JMP) break;
        if (p->escape && i == p->escape) {
            escape = conditional(e, op, true);
            continue;
        }
        if (flow->join[i]) {
            join = flow->join[i];
            // Byte operations often alias AH/AL and lost throughput in
            // the mixed-byte trial. Keep their original control flow.
            if (rs_host_condition(op) && selectable(op, flow, i, join)) {
                for (unsigned j = i + 1; j < join; ++j)
                    lower_op(e, &block->op[j], 0, false, 0, op, j == i+1 ? flow->skip[i] : 0);
                i = join - 1;
                join = 0;
                continue;
            }
            const RSOp *body = op + 1;
            if (join == i + 2 && body->width > 1 && op->cc >= 2 && op->cc <= 5 && !flow->need[i+1] &&
                !rs_memory(body) && body->dst < 8 && body->kind != RS_XCHG &&
                body->kind != RS_TEST && body->kind != RS_CMP) {
                lower_op(e, body, 0, false, 0, op, flow->skip[i]);
                join = 0;
                ++i;
                continue;
            }
            if (flow->skip[i]) {
                unsigned fall = conditional(e, op, false);
                add(e, budget, budget, -flow->skip[i]);
                pending = put(e, 0x14000000);
                bind(e, fall, e->n);
            } else pending = conditional(e, op, true);
            continue;
        }
        unsigned source = first_pointer + memory;
        if (p->promoted && rs_memory(op)) source = first_pointer + flow->slot[memory];
        if (op->kind == RS_XMM_DIRECT) {
            vector_gpr(e, op);
        } else if (op->kind == RS_PACK) {
            RSOp v = *op;
            if (p->promoted) {
                if (v.src == RS_MEM) v.src = source;
                if (v.dst == RS_MEM) v.dst = source;
            }
            vector_op(e, &v, source);
        } else if (op->kind == RS_CURSOR) {
            RSOp move = *op;
            move.kind = RS_MOV;
            lower_op(e, &move, 0, false, source, NULL, 0);
            access_reg(e, false, 4, a, frame, SLOT(direction));
            unsigned shift = op->width == 4 ? 2 : op->width == 2 ? 1 : 0;
            op2(e, 0x0b000000 | (shift << 10), a, op->base + 1, a);
            write_reg(e, op->base, op->mode & RS_AS32 ? 4 : 2, a);
        } else {
            bool save = p->writer == i + 1 || p->escape == i + 1;
            // Only the serial PC-98 bus owner can call a locked trace.
            // Host fences order the actual load and store. No register
            // promotion, private RAM copy or worker can hide the write.
            if (rs_locked(op)) put(e, 0xd5033bbf); // DMB ISH
            lower_op(e, op, flow->need[i], save, source, NULL, 0);
            if (rs_locked(op)) put(e, 0xd5033bbf);
        }
        if (p->video && rs_stores(op)) mark_dirty(e, memory, op->width);
        if (rs_memory(op)) memory++;
    }
    if (join || memory != p->nmem) return false;
    add(e, iterations, iterations, 1);
    unsigned finished = 0;
    if (last->kind >= RS_JMP) {
        unsigned fall = 0;
        if (last->kind != RS_JMP) fall = conditional(e, last, false);
        unsigned cost = flow->cycles - last->cycles + rs_branch_cost(last);
        if (cost > 4095) return false;
        put(e, (reserve ? 0x71000000 : 0x51000000) | (cost << 10) | (budget << 5) | budget);
        if (p->loop) {
            if (p->video) {
                access_reg(e, false, 4, a, frame, SLOT(waits));
                op2(e, 0x4b000000, a, budget, a);
                put(e, 0x7100001f | (a << 5) | ((unsigned)p->minimum << 10));
            }
            if (p->strided) {
                unsigned stop = put(e, 0x54000000 | (GE ^ 1));
                put(e, 0x71000400 | (cap << 5) | cap); // subs wCap,wCap,#1
                for (unsigned i = 0; i < p->nmem; i++) {
                    int d = flow->stride[i];
                    if (!d) continue;
                    unsigned ptr = first_pointer + i;
                    unsigned step = d < 0 ? -d : d;
                    put(e, (d < 0 ? 0xd1000000 : 0x91000000) |
                           (step << 10) | (ptr << 5) | ptr);
                }
                // Never dereference a pointer after the last legal lap.
                // Recompute from guest registers, including address wrap.
                bind(e, put(e, 0x54000000 | CS), top);
                bind(e, put(e, 0x14000000), recheck);
                bind(e, stop, e->n);
            } else bind(e, put(e, 0x54000000 | GE), recheck);
        }
        for (unsigned i = 0; i < guards; ++i) bind(e, fail[i], e->n);
        imm(e, a, 1);
        if (fall) {
            finished = put(e, 0x14000000);
            bind(e, fall, e->n);
        }
    }
    if (last->kind != RS_JMP) {
        add(e, budget, budget, -(int)flow->cycles);
        if (last->kind < RS_JMP)
            for (unsigned i = 0; i < guards; ++i) bind(e, fail[i], e->n);
        mov(e, a, zr);
    }
    if (escape) {
        unsigned done = put(e, 0x14000000);
        bind(e, escape, e->n);
        add(e, iterations, iterations, 1);
        unsigned charged = rs_branch_cost(&block->op[p->escape]);
        for (unsigned i = 0; i < p->escape; ++i) charged += block->op[i].cycles;
        add(e, budget, budget, -(int)charged);
        imm(e, a, RS_ESCAPE);
        bind(e, done, e->n);
    }
    if (finished) bind(e, finished, e->n);
    if (reserve) add(e, budget, budget, reserve);
    for (unsigned i = 0; i < 8; i += 2) pair(e, true, 4 * i, i + 1, i + 2);
    pair(e, true, SLOT(budget), budget, carry);
    if (p->writer) pair(e, true, SLOT(lhs), lhs, rhs);
    pair(e, true, SLOT(taken), a, iterations);
    if (p->checked) {
        // A checked trace can only have modified its disposable frame
        // or a worker-private copy. Suppress every promoted store and
        // report zero completed iterations when replay is required.
        put(e, 0xd53b4420 | r);
        imm(e, a, RSF_RETRY);
        op2(e, 0x0a000000, a, r, a);
        unsigned ok = put(e, 0x34000000 | a);
        mov(e, iterations, zr);
        access_reg(e, true, 4, iterations, frame, SLOT(iterations));
        bind(e, ok, e->n);
    }
    if (p->promoted) store_words(e, block, flow);
    if (p->bank) vector_bank(e, p, true);
    for (unsigned i = 0; i < saved; ++i)
        access_reg(e, false, 8, first_pointer + i, frame, SLOT(saved) + 8 * i);
    put(e, 0xd65f03c0); // ret, never a guest address
    if (e->failed) return false;
    out->bytes = e->n * 4;
    return true;
}

#include "arm64_chain.h"
#include "arm64_x87.h"
#include "arm64_region.h"
