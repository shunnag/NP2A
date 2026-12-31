// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c to share its private emitter and integer lowering.
#include "chain.h"
#define CHAIN_SLOT(field) ((unsigned)offsetof(RSChain, field))
enum { ram = 19, ptr = 20, bound = 21, pc_base = 22, n_saved = 4 };

typedef struct {
    unsigned guard[8], guards;
    int cycles;
    uint32_t progress;
} SideExit;

// A variable shift may keep every flag (zero count) or the
// reference's undefined OF (>1). It can be a block's first writer.
// After an earlier writer, accept it only if the next instruction
// unconditionally replaces the full flags before any possible exit.
static bool replaces_flags(const RSOp *next)
{
    return next && !rs_memory(next) &&
           (next->kind <= RS_TEST || next->kind == RS_NEG);
}

// An immediate shift by more than one bit inherits undefined OF.
// Suppress a partial writer only when a compulsory full writer is
// reachable without a fault, branch, callback or live flags consumer.
// A whole chain reserves its clocks before entry.
static bool replaced_in_registers(const RSOp *o, unsigned count)
{
    for (; count; --count, ++o) {
        if (rs_memory(o) || rs_locked(o)) return false;
        unsigned k = o->kind;
        if (k == RS_ADC || k == RS_SBB) return false;
        if (k <= RS_TEST || k == RS_NEG) return true;
        if ((k >= RS_MOV && k <= RS_BSWAP) || k == RS_NOT || k == RS_NOP) continue;
        if (k >= RS_SHL && k <= RS_SAR && o->src == RS_IMM && o->imm) continue;
        return false;
    }
    return false;
}

static unsigned chain_sets(const RSOp *o)
{
    return o->kind == RS_WIDE && o->extra < 6 ? NEED_C : rs_sets(o);
}

static bool chain_supported(const RSOp *o, const RSProgress *prior, RSPath path, const RSOp *next,
                            RSChainLevel level, unsigned rest)
{
    unsigned k = o->kind;
    bool flat = path >= RS_FLAT;
    if (rs_locked(o)) return false;
    // The paged supervisor path only accepts a constant FS load. Its
    // page and access rights come from the current CPU's data TLB.
    if (flat && rs_memory(o) && o->seg != RS_SS && o->seg != RS_DS)
        return path >= RS_USER && k == RS_MOV && o->seg == RS_FS && o->width == 4 &&
               (path == RS_USER || !rs_stores(o)) &&
               (o->mode & RS_AS32) && o->base == RS_NONE && o->index == RS_NONE && o->disp <= 4092;
    if (path == RS_USER && level >= RS_CHAIN_XMM && rs_chain_vector(o)) {
        unsigned cc = o->cc;
        // Integer MMX only. No SSSE3/SSE4 instructions with extra feature bits.
        if (k == RS_PACK && o->width == 8 && !rs_xmm_encoding(cc)) {
            return cc >= RSV_MOVE && cc <= RSV_LSLI && !rs_vector_extension(cc);
        }
        return cc == RSF_RCP || cc == RSF_RSQRT ||
               (o->width == 16 && cc >= RSV_MOVE && cc <= RSV_LSLI && cc != RSV_ALIGNR) ||
               cc == RSV_ALIGNED || cc == RSV_UNALIGNED || cc == RSV_LOW64 || cc == RSV_HIGH64 ||
               (cc >= RSV_ANDPS && cc <= RSV_XORPS) || (level == RS_CHAIN_AFP && rs_chain_math(o));
    }
    if (path == RS_USER && level >= RS_CHAIN_XMM && k == RS_XMM_DIRECT && o->dst < 8 && o->src < 8)
        return o->cc == RSV_MOVMSK || (o->cc == RSV_BYTE_MASK && o->width == 16) ||
               ((o->cc == RSV_LOAD32 || o->cc == RSV_STORE32) && o->extra);
    if (k < RS_IMUL) {
        if (k == RS_CMOV || k == RS_SET) return o->cc >= 2 && o->cc <= 7;
        return true;
    }
    if (path == RS_USER && level != RS_CHAIN_SCALAR && o->width == 4) {
        if (k == RS_SIGN) return true;
        if (k == RS_WIDE && o->extra >= 6) return true;
        if (k == RS_WIDE || k == RS_IMUL)
            return !prior->writer || replaced_in_registers(next, rest);
        if (k >= RS_SHL && k <= RS_SAR && o->src == RS_IMM && o->imm > 1 &&
            prior->writer && replaced_in_registers(next, rest)) return true;
    }
    if (rs_variable_shift(o)) return !prior->writer || replaces_flags(next);
    if (rs_is_shift(k))
        return (k >= RS_SHL || (k <= RS_ROR && !prior->writer)) &&
               o->src == RS_IMM && (o->imm == 1 || (flat && !prior->writer && o->imm));
    // The host commits a terminal EMMS only after every guard preceding
    // it has passed. Do not include the next use of the x87 stack.
    if (k == RS_EMMS) return path == RS_USER && level != RS_CHAIN_SCALAR && !rest;
    if (k == RS_FLAG) return o->opcode == 0xfa || o->opcode == 0xfc || o->opcode == 0xfd;
    if (k == RS_READ_CR || k == RS_WRITE_CR)
        return path == RS_FLAT || path >= RS_SUPER;
    if (k == RS_INVLPG)
        return (path == RS_FLAT || path >= RS_SUPER) && (o->seg == RS_DS || o->seg == RS_SS);
    if (k == RS_INT || k == RS_IRET) return path == RS_REAL && o->width == 2;
    if (rs_far_link(o)) return path == RS_REAL;
    if (rs_stack_memory(o)) return path >= RS_USER;
    if (rs_register_frame(o) || rs_call_reg(o)) return o->width == (flat ? 4 : 2);
    if (k == RS_LSEG && o->extra == RS_SS) return false;
    if (k == RS_LSEG || k == RS_SSEG || k == RS_LFAR) return !flat;
    if (flat) {
        if (k == RS_PUSH)
            return o->width == 4 && (!o->extra || (o->extra == RS_STACK_FLAGS &&
                   !prior->writer && !prior->direction && !prior->cli));
        if (k == RS_POP) return o->width == 4 && !o->extra && o->dst != RS_SP;
        if (k == RS_POPF) return o->width == 4;
        return k >= RS_CALL && k <= RS_INDIRECT && (o->mode & RS_OP32);
    }
    if (k == RS_PUSH)
        return o->width == 2 && (o->extra != RS_STACK_FLAGS ||
               (!prior->writer && !prior->direction && !prior->cli));
    if (k == RS_POP) return o->width == 2 && o->dst != RS_SP;
    if (k == RS_POPF) return o->width == 2;
    return k >= RS_CALL && k <= RS_INDIRECT && !(o->mode & RS_OP32);
}

typedef struct {
    unsigned count, reads, writes, incoming;
    uint16_t ram;
    bool alias, requires_if;
    RSPlan simd;
    bool save[RS_MAX_OPS];
    uint8_t need[RS_MAX_OPS];
} ChainFlow;

// A side exit consumes the last flag writer *before* the faulting
// instruction. Save actual operands only for writers that can reach an
// exit, and forward carry/zero only if a later instruction needs them.
static void chain_flow(const RSBlock *block, ChainFlow *flow, RSPath path, RSChainLevel level)
{
    RSProgress pos = {0};
    for (unsigned i = 0; i < block->count; ++i) {
        const RSOp *o = block->op + i;
        unsigned k = o->kind;
        unsigned rest = block->count - i - 1;
        if (!chain_supported(o, &pos, path, rest ? o + 1 : NULL, level, rest)) break;
        unsigned bank = k == RS_PACK && o->width == 8 && !rs_xmm_encoding(o->cc) ? 8 : 16;
        if ((k == RS_PACK || k == RS_XMM_DIRECT) && flow->simd.bank && flow->simd.bank != bank)
            break;
        // These forms require a live privilege guard before entry.
        if (path == RS_V86 && (k == RS_POPF || (k == RS_PUSH && o->extra == RS_STACK_FLAGS)))
            flow->requires_if = true;
        flow->count++;
        if (k == RS_READ_CR || k == RS_WRITE_CR) flow->ram |= RS_PRIVILEGED;
        if (k == RS_INVLPG) {
            flow->ram |= RS_PRIVILEGED | rs_access(o->seg, false);
            flow->reads |= rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
            break;
        }
        if (rs_register_frame(o)) {
            bool save = o->opcode == 0x60;
            flow->ram |= rs_access(RS_SS, save);
            flow->alias |= save;
            flow->reads |= o->opcode == 0xc9 ? 1u << RS_BP : 0xff;
            flow->writes |= 1u << RS_SP;
            if (!save) flow->writes |= o->opcode == 0xc9 ? 1u << RS_BP : 0xff;
            if (pos.writer) flow->save[pos.writer - 1] = true;
            continue;
        }
        bool far = rs_far_link(o) || k == RS_INT || k == RS_IRET;
        if (k == RS_INT) {
            flow->ram |= RS_LOW_IVT | rs_access(RS_SS, true);
            flow->alias = true;
        }
        bool call = k == RS_CALL || rs_call_indirect(o) || (far && o->opcode == 0x9a);
        bool push = k == RS_PUSH || (rs_stack_memory(o) && o->extra == 6);
        if (far && call) flow->ram |= RS_FAR_STACK;
        bool stack = far || call || k == RS_RET || push || k == RS_POP || k == RS_POPF;
        if (stack || rs_memory(o)) {
            if (stack) flow->ram |= rs_access(RS_SS, push || call);
            if (rs_memory(o)) {
                unsigned access = rs_access(o->seg, rs_stores(o));
                flow->ram |= path >= RS_USER && o->seg == RS_FS ? access << RS_FS_SHIFT : access;
            }
            if (pos.writer) flow->save[pos.writer - 1] = true;
            if (rs_stores(o) || push || call) flow->alias = true;
        }
        if (k == RS_WIDE) {
            flow->writes |= (1u << RS_AX) | (1u << RS_DX);
            if (o->extra >= 6 && pos.writer) flow->save[pos.writer - 1] = true;
        }
        if (k == RS_PACK || k == RS_XMM_DIRECT) {
            RSPlan *v = &flow->simd;
            v->bank = bank;
            v->xmm = bank == 16;
            flow->reads |= rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
            if (rs_chain_vector(o) || o->cc == RSV_LOAD32) {
                // Side exits save the whole output set, including destinations
                // after the faulting guard. Always load their old values first.
                if (o->dst < 8) {
                    v->vector_inputs |= 1u << o->dst;
                    v->vector_outputs |= 1u << o->dst;
                }
                if (rs_chain_vector(o)) {
                    if (o->src < 8) v->vector_inputs |= 1u << o->src;
                    v->saturates |= rs_saturating(o->cc);
                    v->floating |= rs_chain_math(o);
                } else flow->reads |= 1u << o->src;
            } else {
                v->vector_inputs |= 1u << o->src;
                flow->writes |= 1u << o->dst;
            }
            continue;
        }
        if (stack) flow->writes |= 1u << RS_SP;
        unsigned src = rs_reg_mask(o->src, rs_src_width(o));
        unsigned dst = rs_reg_mask(o->dst, o->width);
        flow->reads |= src | dst | rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
        if (k != RS_CMP && k != RS_TEST && k != RS_PUSH) flow->writes |= dst;
        if (k == RS_XCHG) flow->writes |= src;
        if (chain_sets(o)) pos.writer = i + 1;
        if (k == RS_FLAG && o->opcode == 0xfa) {
            pos.cli = true;
            if (path != RS_REAL) flow->requires_if = true;
        } else if (k == RS_FLAG) pos.direction = RS_DF_SET; // PUSHF can no longer use the entry value
        if (k >= RS_CALL && !push) break;
    }
    flow->reads |= flow->writes;
    if (pos.writer) flow->save[pos.writer - 1] = true;
    unsigned live = 0;
    for (unsigned j = flow->count; j > 0; --j) {
        unsigned i = j - 1;
        const RSOp *o = block->op + i;
        if (o->kind >= RS_JMP) continue; // resolved after materializing flags on exit
        if (flow->save[i] && (o->kind == RS_INC || o->kind == RS_DEC)) live |= NEED_C;
        flow->need[i] = live & chain_sets(o);
        // A masked zero count forwards the old C and Z.
        if (!rs_variable_shift(o)) live &= ~chain_sets(o);
        live |= rs_uses(o);
    }
    flow->incoming = live;
}

// The linked address guards use x19..x22. Preserve them in pairs
// only when the block actually uses an address or touches the stack.
static void preserve(Emit *e, bool save)
{
    for (unsigned i = 0; i < n_saved; i += 2)
        put(e, (save ? 0xa9000000 : 0xa9400000) | ((SLOT(saved) / 8 + i) << 15) |
               ((ram + i + 1) << 10) | (ram + i));
}

static void guard_branch(Emit *e, SideExit *side, unsigned cond)
{
    if (side->guards >= 8) { e->failed = true; return; }
    side->guard[side->guards++] = put(e, 0x54000000 | cond);
}

static void require_bit(Emit *e, SideExit *side, unsigned reg, unsigned bit)
{
    if (side->guards >= 8) { e->failed = true; return; }
    side->guard[side->guards++] = put(e, 0x36000000 | (bit << 19) | reg);
}

// Consult the machine's live DTLB. The companion patch checks this
// layout and the permission/direct bits against the pinned upstream sources.
// No speculative page walk, A/D update or pointer to a device. A write
// needs BOTH the dirty, permitted mapping and a direct writable backing.
static void page_pointer(Emit *e, unsigned code_size, SideExit *side,
                         unsigned seg, unsigned width, bool write, bool local)
{
    if (e->path == RS_V86) {
        unsigned end = bound; // 0x10000 - 2
        if (width != 2) { add(e, b, bound, 2 - (int)width); end = b; }
        op2(e, 0x6b000000, zr, a, end);
        guard_branch(e, side, HI);
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(base) + 4 * seg);
        op2(e, 0x0b000000, a, a, b);
    }

    if (e->path >= RS_USER && seg == RS_FS) {
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(fs_base));
        op2(e, 0x0b000000, a, a, b);
    }
    if (e->path == RS_USER) {
        // Select the write array in parallel with extracting the page.
        // Both paths use the same unmodified 20-bit page number.
        _Static_assert(sizeof(uintptr_t) == 8 && RS_USER_PAGES == (1u << 20) &&
                       offsetof(RSUserMap, write) == RS_USER_PAGES * 8, "user translations");
        extract(e, b, a, 12, 20, false);
        if (write) put(e, 0x91600000 | (ram << 5) | ptr); // ADD Xptr,Xram,#2048,LSL #12
        op2(e, 0xf8605800, ptr, write ? ptr : ram, b); // LDR Xptr,[Xbase,Wb,UXTW #3]
        // Check the offset while the user map load is pending.
        // Preserve the full linear address until the last add.
        if (width != 1 || write) {
            extract(e, b, a, 0, 12, false);
            unsigned end = width == 1 ? 0x457 : 4096 - width;
            put(e, 0x7100001f | (end << 10) | (b << 5));
            guard_branch(e, side, width == 1 ? EQ : HI);
        }
        if (side->guards >= 8) { e->failed = true; return; }
        side->guard[side->guards++] = put(e, 0xb4000000 | ptr); // CBZ Xptr
        put(e, user_add(ptr));
        if (!write) e->user_add_end = e->n;
        if (write) {
            op2(e, 0xcb000000, r, ptr, pc_base);
            if (width > 1) put(e, 0x91000000 | ((width - 1) << 10) | (r << 5) | r);
            put(e, 0xf100001f | ((code_size + width - 1) << 10) | (r << 5));
            guard_branch(e, side, CC);
        }
        return;
    }
    extract(e, b, a, 12, RS_TLB_BITS, false);
    op2(e, 0x0b000400, b, b, b);
    op2(e, 0x8b000c00, ptr, ram, b); // DTLB + index * 24
    access_reg(e, false, 4, b, ptr, 0);
    bool super = e->path == RS_SUPER || e->path == RS_SUPER_WP;
    unsigned permission = rs_page_key(e->path, write);
    bool io = local && super && seg != RS_FS && !write && width == 4;
    if (io) {
        access_reg(e, false, 4, r, ptr, 16);
        require_bit(e, side, b, 0);
        require_bit(e, side, r, permission);
    } else {
        // A single tag contains both page identity and the five
        // direct permissions. An invalidated tag is always zero.
        require_bit(e, side, b, rs_direct_bit(permission));
    }
    op2(e, 0x4a000000, b, b, a);
    put(e, 0x7140041f | (b << 5)); // cmp (tag ^ linear), #4096
    guard_branch(e, side, CS);
    unsigned ready = 0;
    if (io) {
        // Only MOV r32, [base + 20h] and related displacement forms.
        // A direct hit retains the ordinary boundary checks. On a
        // non-direct page compare the entire translated address with
        // the sole side-effect-free register supplied for this CPU.
        unsigned direct = put(e, 0x37000000 | (8 << 19) | r);
        access_reg(e, false, 4, b, ptr, 4); // physical page
        extract(e, a, a, 0, 12, false);
        op2(e, 0x0b000000, r, b, a);
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(local_address));
        require_bit(e, side, b, 31); // zero when unavailable
        op2(e, 0x6b000000, zr, r, b);
        guard_branch(e, side, NE);
        put(e, 0x91000000 | (CHAIN_SLOT(local_value) << 10) | (frame << 5) | ptr);
        ready = put(e, 0x14000000);
        bind(e, direct, e->n);
    }
    extract(e, a, a, 0, 12, false);
    if (width != 1) {
        put(e, 0x7100001f | ((4096 - width) << 10) | (a << 5));
        guard_branch(e, side, HI);
    } else if (write) {
        put(e, 0x7100001f | (0x457 << 10) | (a << 5));
        guard_branch(e, side, EQ);
    }
    access_reg(e, false, 8, ptr, ptr, 8);
    op2(e, 0x8b000000, ptr, ptr, a);
    if (ready) bind(e, ready, e->n);
    if (write) {
        op2(e, 0xcb000000, r, ptr, pc_base);
        if (width > 1) put(e, 0x91000000 | ((width - 1) << 10) | (r << 5) | r);
        put(e, 0xf100001f | ((code_size + width - 1) << 10) | (r << 5));
        guard_branch(e, side, CC);
    }
}

// Real and V86 segments share the ordinary 64 KiB window. Check the
// offset before adding the base. Wider hidden limits and the legacy
// preset's permissive addressing remain available in scalar execution.
static void guard16(Emit *e, SideExit *side, unsigned offset, unsigned width)
{
    imm(e, b, 0x10000 - width);
    op2(e, 0x6b000000, zr, offset, b);
    guard_branch(e, side, HI);
}

// The guest offset is in w12. Conventional RAM, HMA and extended RAM
// are disjoint. Exclude accesses spanning any window's edge.
// Writes to the BIOS hook and to any portion of this block side-exit
// before any part of the instruction (including SP changes) commits.
static void low_pointer(Emit *e, const RSBlock *block, SideExit *side,
                        unsigned seg, unsigned width, bool write, bool local)
{
    if (rs_paged_path(e->path)) {
        page_pointer(e, block->size, side, seg, width, write, local);
        return;
    }
    if (e->path == RS_REAL) {
        guard16(e, side, a, width);
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(base) + 4 * seg);
        op2(e, 0x0b000000, a, a, b);
    }
    unsigned end = bound;
    if (width != 2) { add(e, b, bound, 2 - (int)width); end = b; }
    op2(e, 0x6b000000, zr, a, end);
    if (e->path == RS_FLAT) {
        unsigned low = put(e, 0x54000000 | (HI ^ 1)); // b.ls
        // Above conventional RAM, address XOR 0x100000 is in [0,64K)
        // exactly for an HMA address. XOR zero always fails here.
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(hma));
        op2(e, 0x4a000000, r, a, b);
        imm(e, b, 0x10000 - width);
        op2(e, 0x6b000000, zr, r, b);
        unsigned hma = put(e, 0x54000000 | (HI ^ 1));
        // Above HMA use only installed, unmasked 64 KiB banks. Check
        // the live MMIO count before forming a host pointer. A store
        // and a load spanning banks must go through the regular bus.
        put(e, 0x51400000 | (0x110 << 10) | (a << 5) | r); // sub w14,w12,#0x110000
        extract(e, r, r, 16, 16, false);
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(banks));
        op2(e, 0x6b000000, zr, r, b);
        guard_branch(e, side, CS);
        access_reg(e, false, 8, ptr, frame, CHAIN_SLOT(devices));
        op2(e, 0x8b000800, ptr, ptr, r);
        access_reg(e, false, 4, b, ptr, 0);
        op2(e, 0x6b000000, zr, b, zr);
        guard_branch(e, side, NE);
        if (width != 1) {
            extract(e, r, a, 0, 16, false);
            imm(e, b, 0x10000 - width);
            op2(e, 0x6b000000, zr, r, b);
            guard_branch(e, side, HI);
        }
        access_reg(e, false, 8, ptr, frame, CHAIN_SLOT(extended));
        unsigned high = put(e, 0x14000000);
        bind(e, hma, e->n);
        bind(e, low, e->n);
        put(e, 0xaa0003e0 | (ram << 16) | ptr);
        bind(e, high, e->n);
    } else guard_branch(e, side, HI);
    if (write && width == 1) {
        put(e, 0x7100001f | (0x457 << 10) | (a << 5));
        guard_branch(e, side, EQ);
    }
    if (write && (e->path == RS_FLAT || block->tag < RS_LOW_SIZE)) {
        op2(e, 0x4b000000, r, a, pc_base);
        add(e, r, r, width - 1);
        put(e, 0x7100001f | ((block->size + width - 1) << 10) | (r << 5));
        guard_branch(e, side, CC);
    }
    op2(e, 0x8b000000, ptr, e->path == RS_FLAT ? ptr : ram, a);
}

static void assign_segment(Emit *e, RSProgress *out, unsigned seg, unsigned value)
{
    access_reg(e, true, 2, value, frame, CHAIN_SLOT(selector) + 2 * seg);
    // UBFIZ w14, value, #4, #16
    put(e, 0x53000000 | (28 << 16) | (15 << 10) | (value << 5) | r);
    access_reg(e, true, 4, r, frame, CHAIN_SLOT(base) + 4 * seg);
    out->segments |= 1u << seg;
}

static void chain_stack(Emit *e, const RSBlock *block, const RSOp *o,
                       SideExit *side, RSProgress *out)
{
    bool load = o->kind == RS_POP || o->kind == RS_RET || o->kind == RS_POPF;
    unsigned sp = RS_SP + 1, width = o->width;
    bool source = rs_stack_memory(o);
    if (source) {
        // Read before decrementing ESP, even if the slots overlap.
        // w15 is scratch until the progress word is written on exit.
        // Both paths require live direct DTLB permissions. A failing
        // stack guard can discard this side-effect-free read.
        address(e, o);
        low_pointer(e, block, side, o->seg, width, false, false);
        access_reg(e, false, width, iterations, ptr, 0);
    }
    add(e, a, sp, load ? 0 : -(int)width);
    if (width == 2) extract(e, a, a, 0, 16, false);
    low_pointer(e, block, side, RS_SS, width, !load, false);
    bool call = o->kind == RS_CALL || rs_call_indirect(o);
    if (o->kind == RS_RET || call || (load && o->extra)) {
        access_reg(e, true, 4, sp, frame, CHAIN_SLOT(prev_sp));
        out->prev = true;
    }
    if (load) {
        access_reg(e, false, width, b, ptr, 0);
        if (o->kind == RS_RET) {
            // Keep the loaded target in w12 for the common exit.
            mov(e, a, b);
            imm(e, b, o->imm + width);
            op2(e, 0x0b000000, r, sp, b);
        } else {
            if (o->kind == RS_POPF) mov(e, a, b); // restore on the host
            else if (o->extra) assign_segment(e, out, o->extra - 1, b);
            else write_reg(e, o->dst, width, b);
            add(e, r, sp, width);
        }
    } else {
        unsigned value = b;
        if (call) {
            access_reg(e, false, 4, b, frame, CHAIN_SLOT(pc));
            add(e, b, b, out->size);
        } else if (source) value = iterations;
        else if (o->extra == RS_STACK_FLAGS) {
            access_reg(e, false, 4, b, frame, CHAIN_SLOT(push_flags));
        } else if (o->extra) {
            access_reg(e, false, 2, b, frame, CHAIN_SLOT(selector) + 2 * (o->extra - 1));
        } else if (o->src == RS_IMM) imm(e, b, o->imm);
        else value = o->src + 1;
        access_reg(e, true, width, value, ptr, 0);
        if (rs_call_reg(o)) extract(e, a, o->src + 1, 0, 8 * width, false);
        if (call && source) mov(e, a, iterations);
        add(e, r, sp, -(int)width);
    }
    write_reg(e, RS_SP, width, r);
}

// INT and IRET always terminate a fragment. Validate all six bytes
// before touching SP. Return the live CS:IP in w12. The CPU thread
// materializes the last ALU writer and completes the INT frame before
// looking up the first handler instruction. The low-IVT entry guard
// certifies base zero and limit >= 03ffh for this whole chain.
static void chain_interrupt(Emit *e, const RSBlock *block, const RSOp *o,
                            SideExit *side, RSProgress *out)
{
    bool save = o->kind == RS_INT;
    unsigned sp = RS_SP + 1;
    extract(e, a, sp, 0, 16, false);
    if (save) add(e, a, a, -6);
    low_pointer(e, block, side, RS_SS, 6, save, false);
    if (save) {
        // Keep alias-dependent IVT latch order on the machine path.
        unsigned index = o->imm * 4;
        add(e, b, a, 5 - (int)index);
        put(e, 0x7100001f | (9 << 10) | (b << 5)); // cmp w13, #9
        guard_branch(e, side, CC);
        access_reg(e, true, 4, a, frame, CHAIN_SLOT(interrupt));
        access_reg(e, false, 4, a, ram, index);
    } else {
        access_reg(e, false, 4, a, ptr, 0);
        access_reg(e, false, 2, b, ptr, 4);
        access_reg(e, true, 4, b, frame, CHAIN_SLOT(interrupt));
    }
    access_reg(e, true, 4, sp, frame, CHAIN_SLOT(prev_sp));
    out->prev = true;
    add(e, r, sp, save ? -6 : 6);
    write_reg(e, RS_SP, 2, r);
}

// Return the complete destination in w12. The caller commits CS
// before looking up any linked successor, including ROM and aliases.
static void chain_far(Emit *e, const RSBlock *block, const RSOp *o,
                      SideExit *side, RSProgress *out)
{
    bool call = o->opcode == 0x9a;
    unsigned sp = RS_SP + 1;
    extract(e, a, sp, 0, 16, false);
    // A wrap while pushing a call must reach the segment checker.
    if (call) add(e, a, a, -4);
    low_pointer(e, block, side, RS_SS, 4, call, false);
    if (call) {
        access_reg(e, false, 2, b, frame, CHAIN_SLOT(selector) + 2 * RS_CS);
        access_reg(e, true, 2, b, ptr, 2);
        access_reg(e, false, 4, b, frame, CHAIN_SLOT(pc));
        add(e, b, b, out->size);
        access_reg(e, true, 2, b, ptr, 0);
        imm(e, a, o->imm | (o->disp << 16));
        add(e, r, sp, -4);
    } else {
        access_reg(e, true, 4, sp, frame, CHAIN_SLOT(prev_sp));
        out->prev = true;
        access_reg(e, false, 4, a, ptr, 0);
        imm(e, b, o->imm + 4);
        op2(e, 0x0b000000, r, sp, b);
    }
    write_reg(e, RS_SP, 2, r);
}

// Check the whole guest span before the first store or register
// change. Preserve the high halves on a 16-bit stack and do not read
// the unused SP slot of POPA. The saved SP is the pre-instruction one.
static void chain_registers(Emit *e, const RSBlock *block, const RSOp *o,
                            SideExit *side, RSProgress *out)
{
    bool save = o->opcode == 0x60, leave = o->opcode == 0xc9;
    unsigned w = o->width, bytes = leave ? w : 8 * w;
    unsigned sp = RS_SP + 1, base = leave ? RS_BP + 1 : sp;
    int delta = save ? -(int)bytes : (int)bytes;
    add(e, a, base, save ? delta : 0);
    if (w == 2) extract(e, a, a, 0, 16, false);
    low_pointer(e, block, side, RS_SS, bytes, save, false);
    access_reg(e, true, 4, sp, frame, CHAIN_SLOT(prev_sp));
    out->prev = true;
    add(e, r, base, delta);
    if (leave) {
        access_reg(e, false, w, b, ptr, 0);
        write_reg(e, RS_BP, w, b);
    } else for (unsigned i = 0; i < 8; ++i) {
        unsigned off = (7 - i) * w;
        if (save) access_reg(e, true, w, i + 1, ptr, off);
        else if (i != RS_SP) {
            access_reg(e, false, w, b, ptr, off);
            write_reg(e, i, w, b);
        }
    }
    write_reg(e, RS_SP, w, r);
}

// DWORD multiply and divide. Read the opcode operand before updating
// EAX or EDX, including the two aliasing register forms. Preserve all
// candidate flag operands and architectural registers on a #DE edge.
// Integer DIV has no flag effect for the RS-CPU identity.
static void chain_product(Emit *e, const RSOp *o, const ChainFlow *flow, unsigned i,
                          SideExit *side, RSProgress *out)
{
    const unsigned ax = RS_AX + 1, dx = RS_DX + 1;
    if (o->kind == RS_SIGN) {
        extract(e, dx, ax, 31, 1, true);
        return;
    }
    if (o->src == RS_MEM) access_reg(e, false, 4, b, ptr, 0);
    else mov(e, b, o->src + 1);
    if (o->kind == RS_WIDE && o->extra >= 6) {
        bool sign = o->extra == 7;
        if (sign) {
            put(e, 0x7100001f | (b << 5)); // CMP Wb,#0
            guard_branch(e, side, EQ);
            put(e, 0x93407c00 | (b << 5) | b); // SXTW
        } else {
            op2(e, 0x6b000000, zr, dx, b);
            guard_branch(e, side, CS); // high >= divisor (also catches zero)
        }
        op2(e, 0xaa008000, a, ax, dx); // ORR Xa,Xax,Xdx,LSL #32
        op2(e, sign ? 0x9ac00c00 : 0x9ac00800, r, a, b); // SDIV / UDIV
        if (sign) {
            // This test also rejects INT64_MIN / -1 on Arm.
            op2(e, 0xeb20c000, zr, r, r); // CMP Xr,Wr,SXTW
            guard_branch(e, side, NE);
        }
        op2(e, 0x1b008000 | (a << 10), dx, r, b); // MSUB Wdx,Wr,Wb,Wa
        mov(e, ax, r);
        return;
    }
    bool both = o->kind == RS_WIDE, sign = !both || o->extra == 5;
    unsigned x = ax;
    if (!both) {
        if (o->opcode == 0x0f) x = o->dst + 1;
        else { imm(e, a, o->imm); x = a; }
    }
    if (flow->save[i]) {
        mov(e, lhs, x);
        mov(e, rhs, b);
        out->writer = i + 1;
    }
    op2(e, sign ? 0x9b207c00 : 0x9ba07c00, r, x, b); // SMULL / UMULL
    if (both) put(e, 0xd360fc00 | (r << 5) | dx); // LSR Xdx,Xr,#32
    if (flow->need[i] & NEED_C) {
        if (sign) op2(e, 0xeb20c000, zr, r, r); // CMP Xr,Wr,SXTW
        else put(e, 0x7100001f | (dx << 5)); // CMP Wdx,#0
        put(e, 0x1a9f07e0 | carry); // CSET Wcarry,NE
    }
    mov(e, both ? ax : o->dst + 1, r);
}

static void chain_op(Emit *e, const RSBlock *block, unsigned i, const ChainFlow *flow,
                    SideExit *side, RSProgress *out)
{
    const RSOp *o = block->op + i;
    unsigned k = o->kind;
    out->size += o->len;
    out->count++;
    if (k == RS_INT || k == RS_IRET) {
        chain_interrupt(e, block, o, side, out);
        return;
    }
    if (rs_far_link(o)) {
        chain_far(e, block, o, side, out);
        return;
    }
    if (rs_register_frame(o)) {
        chain_registers(e, block, o, side, out);
        return;
    }
    if (k == RS_READ_CR) {
        access_reg(e, false, 4, o->dst + 1, frame, CHAIN_SLOT(control) + o->extra * 4);
        return;
    }
    if (k == RS_WRITE_CR) { mov(e, a, o->src + 1); return; }
    // Produce a linear address only. No memory access, translation or
    // page-bit update. The host invalidates before looking up a successor.
    if (k == RS_INVLPG) { address(e, o); return; }
    if (k == RS_INDIRECT) {
        if (o->src == RS_MEM) {
            address(e, o);
            low_pointer(e, block, side, o->seg, o->width, false, false);
            access_reg(e, false, o->width, a, ptr, 0);
        } else extract(e, a, o->src + 1, 0, 8 * o->width, false);
        return;
    }
    if (k == RS_PUSH || k == RS_POP || k == RS_CALL || k == RS_RET ||
        k == RS_POPF || rs_call_reg(o) || rs_stack_memory(o)) {
        chain_stack(e, block, o, side, out);
        return;
    }
    if (k >= RS_JMP) return; // branch resolved after flags in the host
    if (k == RS_FLAG) {
        if (o->opcode == 0xfa) out->cli = true;
        else out->direction = o->opcode == 0xfd ? RS_DF_SET : RS_DF_CLEAR;
        return;
    }
    if (rs_memory(o)) {
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        if (k == RS_LFAR) w += 2;
        address(e, o);
        if (rs_chain_vector(o) && rs_xmm_aligned(o)) {
            put(e, 0x72000c1f | (a << 5)); // TST Wa,#15
            guard_branch(e, side, NE);
        }
        low_pointer(e, block, side, o->seg, w, rs_stores(o),
                    k == RS_MOV && (o->disp & 4095) == 0x20);
    }
    if (k == RS_WIDE || k == RS_SIGN || k == RS_IMUL) chain_product(e, o, flow, i, side, out);
    else if (rs_chain_vector(o)) vector_op(e, o, ptr);
    else if (k == RS_XMM_DIRECT) vector_gpr(e, o);
    else if (k == RS_SSEG) {
        access_reg(e, false, 2, b, frame, CHAIN_SLOT(selector) + 2 * o->extra);
        if (o->dst == RS_MEM) access_reg(e, true, 2, b, ptr, 0);
        else write_reg(e, o->dst, o->width, b);
    } else if (k == RS_LSEG || k == RS_LFAR) {
        if (k == RS_LFAR) {
            access_reg(e, false, o->width, a, ptr, 0);
            write_reg(e, o->dst, o->width, a);
        }
        if (o->src == RS_MEM) {
            access_reg(e, false, 2, b, ptr, k == RS_LFAR ? o->width : 0);
            assign_segment(e, out, o->extra, b);
        } else assign_segment(e, out, o->extra, o->src + 1);
    } else {
        if (flow->save[i]) out->writer = i + 1;
        lower_op(e, o, flow->need[i], flow->save[i], ptr, NULL, 0);
    }
}

bool rs_lower_chain_target(RSBlock *block, RSCode *out, RSPath path, RSChainLevel level)
{
    if (!path || (block->mode & ~RS_386) != (path >= RS_FLAT ? RS_OP32 | RS_AS32 : 0)) return false;
    Emit storage = { .words = out->words, .path = path };
    Emit *e = &storage;
    SideExit side[RS_MAX_OPS];
    ChainFlow flow = {0};
    chain_flow(block, &flow, path, block->mode & RS_386 ? RS_CHAIN_SCALAR : level);
    // A short integer prefix can keep all eight GPRs in the same
    // frame as its successor, including a separately translated suffix.
    // Keep the original threshold for SIMD and the other CPU modes.
    if (!flow.count) return false;
    if (flow.count < 3 && block->op[flow.count - 1].kind < RS_CALL) {
        if (path != RS_USER || level == RS_CHAIN_SCALAR) return false;
        bool before_x87 = flow.count < block->count && block->op[flow.count].kind == RS_X87;
        if (!before_x87 && (flow.simd.bank || (block->mode & RS_386))) return false;
    }
    for (unsigned i = 0; i < 8; i += 2)
        if (flow.reads & (3u << i)) pair(e, false, 4*i, i+1, i+2);
    pair(e, false, SLOT(budget), budget, carry);
    if (flow.incoming & NEED_Z) access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    if (flow.simd.bank) vector_bank(e, &flow.simd, false);
    bool guard_ram = (flow.ram & ~RS_PRIVILEGED) != 0;
    if (guard_ram) {
        preserve(e, true);
        access_reg(e, false, 8, ram, frame, CHAIN_SLOT(ram));
        if (path == RS_V86) imm(e, bound, 0x10000 - 2);
        if (path == RS_REAL || path == RS_FLAT) imm(e, bound, RS_LOW_SIZE - 2);
        if (flow.alias && rs_paged_path(path)) access_reg(e, false, 8, pc_base, frame, CHAIN_SLOT(code));
        else if (flow.alias && (path == RS_FLAT || block->tag < RS_LOW_SIZE)) imm(e, pc_base, block->tag);
    }
    mov(e, lhs, zr);
    mov(e, rhs, zr);
    mov(e, a, zr);
    RSProgress pos = {0};
    unsigned clocks = 0, extra = 0;
    for (unsigned i = 0; i < flow.count; ++i) {
        const RSOp *o = block->op + i;
        side[i] = (SideExit){.cycles = clocks, .progress = rs_pack(pos)};
        chain_op(e, block, i, &flow, &side[i], &pos);
        if (o->kind == RS_PUSH && o->extra == RS_STACK_FLAGS) flow.simd.reads_flags = true;
        clocks += o->cycles;
        if (rs_variable_shift(o)) extra += 31;
    }
    const RSOp *last = &block->op[pos.count - 1];
    add(e, budget, budget, -(int)clocks);
    imm(e, iterations, rs_pack(pos));
    unsigned done = e->n;
    for (unsigned i = 0; i < 8; i += 2)
        if (flow.writes & (3u << i)) pair(e, true, 4*i, i+1, i+2);
    pair(e, true, SLOT(budget), budget, carry);
    if (pos.writer) pair(e, true, SLOT(lhs), lhs, rhs);
    pair(e, true, SLOT(taken), a, iterations);
    if (flow.simd.bank) vector_bank(e, &flow.simd, true);
    if (guard_ram) preserve(e, false);
    put(e, 0xd65f03c0);
    for (unsigned i = 0; i < pos.count; ++i) {
        if (!side[i].guards) continue;
        for (unsigned j = 0; j < side[i].guards; ++j) bind(e, side[i].guard[j], e->n);
        add(e, budget, budget, -(int)side[i].cycles);
        imm(e, iterations, side[i].progress);
        unsigned jump = put(e, 0x14000000);
        bind(e, jump, done);
    }
    if (e->failed) return false;
    block->plan = (RSPlan){.bank = flow.simd.bank, .xmm = flow.simd.xmm, .floating = flow.simd.floating,
                           .path = path, .chain_ram = flow.ram, .count = pos.count, .size = pos.size,
                           .emms = last->kind == RS_EMMS,
                           .minimum = clocks + extra - last->cycles + 1, .requires_if = flow.requires_if,
                           .reads_flags = flow.simd.reads_flags};
    out->bytes = 4 * e->n;
    return true;
}
#undef CHAIN_SLOT
