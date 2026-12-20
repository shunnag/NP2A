// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c to share its private emitter and integer lowering.
#include "real.h"
#define REAL_SLOT(field) ((unsigned)offsetof(RSReal, field))
enum { ram = 19, ptr = 20, bound = 21, pc_base = 22, n_saved = 4 };

typedef struct {
    unsigned guard[3], guards, cycles;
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

static void guard_branch(Emit *e, SideExit *side, unsigned cond)
{
    if (side->guards >= 3) { e->failed = true; return; }
    side->guard[side->guards++] = put(e, 0x54000000 | cond);
}

// The guest offset is in w12. A single unsigned comparison excludes
// the whole device/banked address space and accesses spanning its edge.
// Writes to the BIOS hook and to any portion of this block side-exit
// before any part of the instruction (including SP changes) commits.
static void low_pointer(Emit *e, const RSBlock *block, SideExit *side,
                        unsigned seg, unsigned width, bool write)
{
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

static void real_op(Emit *e, const RSBlock *block, unsigned i, SideExit *side, RSProgress *out)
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
        bool flags = k <= RS_NEG || rs_is_shift(k);
        if (flags) out->writer = i + 1;
        unsigned need = k == RS_ROL || k == RS_ROR ? NEED_C : NEED_C | NEED_Z;
        lower_op(e, o, flags ? need : 0, flags, ptr, NULL, 0);
    }
}

bool rs_lower_real(RSBlock *block, RSCode *out)
{
    if (block->mode) return false;
    Emit storage = { .words = out->words };
    Emit *e = &storage;
    SideExit side[RS_MAX_OPS];
    for (unsigned i = 0; i < 8; i += 2) pair(e, false, 4*i, i+1, i+2);
    for (unsigned i = 0; i < n_saved; ++i)
        access_reg(e, true, 8, ram + i, frame, SLOT(saved) + 8*i);
    pair(e, false, SLOT(budget), budget, carry);
    access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    access_reg(e, false, 8, ram, frame, REAL_SLOT(ram));
    imm(e, bound, RS_LOW_SIZE - 2);
    if (block->tag < RS_LOW_SIZE) imm(e, pc_base, block->tag);
    mov(e, lhs, zr);
    mov(e, rhs, zr);
    mov(e, a, zr);
    RSProgress pos = {0};
    unsigned clocks = 0;
    for (unsigned i = 0; i < block->count; ++i) {
        const RSOp *o = block->op + i;
        if (!real_supported(o, &pos)) break;
        side[i] = (SideExit){.cycles = clocks, .progress = rs_pack(pos)};
        real_op(e, block, i, &side[i], &pos);
        clocks += o->cycles;
        if (o->kind >= RS_CALL) break;
    }
    if (!pos.count) return false;
    const RSOp *last = &block->op[pos.count - 1];
    if (pos.count < 3 && last->kind < RS_CALL) return false;
    add(e, budget, budget, -(int)clocks);
    imm(e, iterations, rs_pack(pos));
    unsigned done = e->n;
    for (unsigned i = 0; i < 8; i += 2) pair(e, true, 4*i, i+1, i+2);
    pair(e, true, SLOT(budget), budget, carry);
    pair(e, true, SLOT(lhs), lhs, rhs);
    pair(e, true, SLOT(taken), a, iterations);
    for (unsigned i = 0; i < n_saved; ++i)
        access_reg(e, false, 8, ram + i, frame, SLOT(saved) + 8*i);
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
    block->plan = (RSPlan){.real = true, .count = pos.count, .size = pos.size,
                           .minimum = clocks - last->cycles + 1};
    out->bytes = 4 * e->n;
    return true;
}
#undef REAL_SLOT
