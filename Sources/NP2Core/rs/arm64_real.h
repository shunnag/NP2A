// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c to share its private emitter and integer lowering.
#include "real.h"
#define REAL_SLOT(field) ((unsigned)offsetof(RSReal, field))
enum { ram = 19, ptr = 20, bound = 21, pc_base = 22, n_saved = 4 };

typedef struct {
    unsigned guard[8], guards, cycles;
    uint32_t progress;
} SideExit;

static bool real_supported(const RSOp *o, const RSProgress *prior)
{
    unsigned k = o->kind;
    if (k < RS_IMUL) {
        if (k == RS_CMOV || k == RS_SET) return o->cc >= 2 && o->cc <= 7;
        return true;
    }
    if (rs_is_shift(k))
        return (k >= RS_SHL || (k <= RS_ROR && !prior->writer)) &&
               o->src == RS_IMM && o->imm == 1;
    if (k == RS_FLAG) return o->opcode == 0xfc || o->opcode == 0xfd;
    if (k == RS_LSEG || k == RS_SSEG || k == RS_LFAR) return true;
    if (k == RS_PUSH)
        return o->width == 2 && (o->extra != RS_STACK_FLAGS ||
               (!prior->writer && !prior->direction));
    if (k == RS_POP) return o->width == 2 && o->dst != RS_SP;
    if (k == RS_POPF) return o->width == 2;
    return k >= RS_CALL && k <= RS_INDIRECT && !(o->mode & RS_OP32);
}

typedef struct {
    unsigned count, reads, writes, incoming;
    bool ram, alias;
    bool save[RS_MAX_OPS];
    uint8_t need[RS_MAX_OPS];
} RealFlow;

// A side exit consumes the last flag writer *before* the faulting
// instruction. Save actual operands only for writers that can reach an
// exit, and forward carry/zero only if a later instruction needs them.
static void real_flow(const RSBlock *block, RealFlow *flow, bool vm86)
{
    RSProgress pos = {0};
    for (unsigned i = 0; i < block->count; ++i) {
        const RSOp *o = block->op + i;
        unsigned k = o->kind;
        if (!real_supported(o, &pos)) break;
        // IOPL and VME can change the semantics or raise #GP.
        if (vm86 && (k == RS_POPF || (k == RS_PUSH && o->extra == RS_STACK_FLAGS))) break;
        flow->count++;
        bool stack = k == RS_CALL || k == RS_RET || k == RS_PUSH || k == RS_POP || k == RS_POPF;
        if (stack || rs_memory(o)) {
            flow->ram = true;
            if (pos.writer) flow->save[pos.writer - 1] = true;
            if (rs_stores(o) || k == RS_PUSH || k == RS_CALL) flow->alias = true;
        }
        if (stack) flow->writes |= 1u << RS_SP;
        unsigned src = rs_reg_mask(o->src, rs_src_width(o));
        unsigned dst = rs_reg_mask(o->dst, o->width);
        flow->reads |= src | dst | rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
        if (k != RS_CMP && k != RS_TEST && k != RS_PUSH) flow->writes |= dst;
        if (k == RS_XCHG) flow->writes |= src;
        if (rs_sets(o)) pos.writer = i + 1;
        if (k == RS_FLAG) pos.direction = RS_DF_SET; // PUSHF can no longer use the entry value
        if (k >= RS_CALL) break;
    }
    flow->reads |= flow->writes;
    if (pos.writer) flow->save[pos.writer - 1] = true;
    unsigned live = 0;
    for (unsigned j = flow->count; j > 0; --j) {
        unsigned i = j - 1;
        const RSOp *o = block->op + i;
        if (o->kind >= RS_JMP) continue; // resolved after materializing flags on exit
        if (flow->save[i] && (o->kind == RS_INC || o->kind == RS_DEC)) live |= NEED_C;
        flow->need[i] = live & rs_sets(o);
        live = rs_uses(o) | (live & ~rs_sets(o));
    }
    flow->incoming = live;
}

// The real-mode address guards use x19..x22. Preserve them in pairs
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
// layout and the user/direct bits against the pinned upstream sources.
// No speculative page walk, A/D update or pointer to a device. A write
// needs BOTH the dirty user mapping and a direct writable backing.
static void v86_pointer(Emit *e, const RSBlock *block, SideExit *side,
                        unsigned seg, unsigned width, bool write)
{
    unsigned end = bound; // 0x10000 - 2
    if (width != 2) { add(e, b, bound, 2 - (int)width); end = b; }
    op2(e, 0x6b000000, zr, a, end);
    guard_branch(e, side, HI);
    access_reg(e, false, 4, b, frame, REAL_SLOT(base) + 4 * seg);
    op2(e, 0x0b000000, a, a, b);

    extract(e, b, a, 12, 6, false);
    op2(e, 0x0b000400, b, b, b);
    op2(e, 0x8b000c00, ptr, ram, b); // DTLB + ((linear >> 12) & 63) * 24
    access_reg(e, false, 4, b, ptr, 0);
    access_reg(e, false, 4, r, ptr, 16);
    require_bit(e, side, b, 0);
    op2(e, 0x4a000000, b, b, a);
    put(e, 0x7140041f | (b << 5)); // cmp (tag ^ linear), #4096
    guard_branch(e, side, CS);
    require_bit(e, side, r, write ? 4 : 1);
    require_bit(e, side, r, write ? 9 : 8);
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
    if (write) {
        op2(e, 0xcb000000, r, ptr, pc_base);
        if (width > 1) put(e, 0x91000000 | ((width - 1) << 10) | (r << 5) | r);
        put(e, 0xf100001f | ((block->size + width - 1) << 10) | (r << 5));
        guard_branch(e, side, CC);
    }
}

// The guest offset is in w12. A single unsigned comparison excludes
// the whole device/banked address space and accesses spanning its edge.
// Writes to the BIOS hook and to any portion of this block side-exit
// before any part of the instruction (including SP changes) commits.
static void low_pointer(Emit *e, const RSBlock *block, SideExit *side,
                        unsigned seg, unsigned width, bool write)
{
    if (e->vm86) {
        v86_pointer(e, block, side, seg, width, write);
        return;
    }
    access_reg(e, false, 4, b, frame, REAL_SLOT(base) + 4 * seg);
    op2(e, 0x0b000000, a, a, b);
    unsigned end = bound;
    if (width != 2) { add(e, b, bound, 2 - (int)width); end = b; }
    op2(e, 0x6b000000, zr, a, end);
    guard_branch(e, side, HI);
    if (write && width == 1) {
        put(e, 0x7100001f | (0x457 << 10) | (a << 5));
        guard_branch(e, side, EQ);
    }
    if (write && block->tag < RS_LOW_SIZE) {
        op2(e, 0x4b000000, r, a, pc_base);
        add(e, r, r, width - 1);
        put(e, 0x7100001f | ((block->size + width - 1) << 10) | (r << 5));
        guard_branch(e, side, CC);
    }
    op2(e, 0x8b000000, ptr, ram, a);
}

static void assign_segment(Emit *e, RSProgress *out, unsigned seg, unsigned value)
{
    access_reg(e, true, 2, value, frame, REAL_SLOT(selector) + 2 * seg);
    // UBFIZ w14, value, #4, #16
    put(e, 0x53000000 | (28 << 16) | (15 << 10) | (value << 5) | r);
    access_reg(e, true, 4, r, frame, REAL_SLOT(base) + 4 * seg);
    out->segments |= 1u << seg;
}

static void real_stack(Emit *e, const RSBlock *block, const RSOp *o,
                       SideExit *side, RSProgress *out)
{
    bool load = o->kind == RS_POP || o->kind == RS_RET || o->kind == RS_POPF;
    unsigned sp = RS_SP + 1;
    add(e, a, sp, load ? 0 : -2);
    extract(e, a, a, 0, 16, false);
    low_pointer(e, block, side, RS_SS, 2, !load);
    if (o->kind == RS_RET || o->kind == RS_CALL || (load && o->extra)) {
        access_reg(e, true, 4, sp, frame, REAL_SLOT(prev_sp));
        out->prev = true;
    }
    if (load) {
        access_reg(e, false, 2, b, ptr, 0);
        if (o->kind == RS_RET) {
            // Keep the loaded target in w12 for the common exit.
            mov(e, a, b);
            imm(e, b, o->imm + 2);
            op2(e, 0x0b000000, r, sp, b);
        } else {
            if (o->kind == RS_POPF) mov(e, a, b); // restore on the host
            else if (o->extra) assign_segment(e, out, o->extra - 1, b);
            else write_reg(e, o->dst, 2, b);
            add(e, r, sp, 2);
        }
    } else {
        unsigned value = b;
        if (o->kind == RS_CALL) {
            access_reg(e, false, 4, b, frame, REAL_SLOT(pc));
            add(e, b, b, out->size);
        } else if (o->extra == RS_STACK_FLAGS) {
            access_reg(e, false, 4, b, frame, REAL_SLOT(push_flags));
        } else if (o->extra) {
            access_reg(e, false, 2, b, frame, REAL_SLOT(selector) + 2 * (o->extra - 1));
        } else if (o->src == RS_IMM) imm(e, b, o->imm);
        else value = o->src + 1;
        access_reg(e, true, 2, value, ptr, 0);
        add(e, r, sp, -2);
    }
    write_reg(e, RS_SP, 2, r);
}

static void real_op(Emit *e, const RSBlock *block, unsigned i, const RealFlow *flow,
                    SideExit *side, RSProgress *out)
{
    const RSOp *o = block->op + i;
    unsigned k = o->kind;
    out->size += o->len;
    out->count++;
    if (k == RS_INDIRECT) {
        if (o->src == RS_MEM) {
            address(e, o);
            low_pointer(e, block, side, o->seg, 2, false);
            access_reg(e, false, 2, a, ptr, 0);
        } else extract(e, a, o->src + 1, 0, 16, false);
        return;
    }
    if (k >= RS_JMP) return; // branch resolved after flags in the host
    if (k == RS_PUSH || k == RS_POP || k == RS_CALL || k == RS_RET || k == RS_POPF) {
        real_stack(e, block, o, side, out);
        return;
    }
    if (k == RS_FLAG) {
        out->direction = o->opcode == 0xfd ? RS_DF_SET : RS_DF_CLEAR;
        return;
    }
    if (rs_memory(o)) {
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        if (k == RS_LFAR) w += 2;
        address(e, o);
        low_pointer(e, block, side, o->seg, w, rs_stores(o));
    }
    if (k == RS_SSEG) {
        access_reg(e, false, 2, b, frame, REAL_SLOT(selector) + 2 * o->extra);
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

bool rs_lower_real(RSBlock *block, RSCode *out, bool vm86)
{
    if (block->mode) return false;
    Emit storage = { .words = out->words, .vm86 = vm86 };
    Emit *e = &storage;
    SideExit side[RS_MAX_OPS];
    RealFlow flow = {0};
    real_flow(block, &flow, vm86);
    if (!flow.count || (flow.count < 3 && block->op[flow.count - 1].kind < RS_CALL)) return false;
    for (unsigned i = 0; i < 8; i += 2)
        if (flow.reads & (3u << i)) pair(e, false, 4*i, i+1, i+2);
    pair(e, false, SLOT(budget), budget, carry);
    if (flow.incoming & NEED_Z) access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    if (flow.ram) {
        preserve(e, true);
        access_reg(e, false, 8, ram, frame, REAL_SLOT(ram));
        imm(e, bound, (vm86 ? 0x10000 : RS_LOW_SIZE) - 2);
        if (flow.alias && vm86) access_reg(e, false, 8, pc_base, frame, REAL_SLOT(code));
        else if (flow.alias && block->tag < RS_LOW_SIZE) imm(e, pc_base, block->tag);
    }
    mov(e, lhs, zr);
    mov(e, rhs, zr);
    mov(e, a, zr);
    RSProgress pos = {0};
    unsigned clocks = 0;
    for (unsigned i = 0; i < flow.count; ++i) {
        const RSOp *o = block->op + i;
        side[i] = (SideExit){.cycles = clocks, .progress = rs_pack(pos)};
        real_op(e, block, i, &flow, &side[i], &pos);
        clocks += o->cycles;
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
    if (flow.ram) preserve(e, false);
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
    block->plan = (RSPlan){.real = true, .vm86 = vm86, .count = pos.count, .size = pos.size,
                           .minimum = clocks - last->cycles + 1};
    out->bytes = 4 * e->n;
    return true;
}
#undef REAL_SLOT
