// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_TRACE_H
#define NP2A_RS_TRACE_H
#include "block.h"
#include "arith386.h"
#include "packed.h"

// The same frame is passed to all generated code. The prefix ending at
// window is the complete serialization format for register-only vCPUs.
// No return PCs, pointers or caller-saved state cross that boundary.
typedef struct {
    uintptr_t bias;
    uint32_t first, span;     // (offset - first) <= span for the full width
} RSWindow;

// The displacement in Arm address generation is 64-bit. A range
// straddling the 32-bit wrap must be split at the wrap, even when both
// pages of guest RAM are accessible.
static inline RSWindow rs_window(uintptr_t bias, uint32_t first, uint32_t span)
{
    if (span > UINT32_MAX - first) span = UINT32_MAX - first;
    return (RSWindow){bias, first, span};
}

enum { RS_FALLTHROUGH, RS_TAKEN, RS_ESCAPE };

typedef struct {
    uint32_t r[8];
    int32_t budget;
    uint32_t carry, zero_value, lhs, rhs, carry_in, taken, iterations;
    union {
        RSWindow window[RS_MAX_MEMORY];
        uint64_t regional[10]; // x19..x28 in a region (no trace windows)
    };
    uint64_t saved[RS_MAX_MEMORY]; // host x19-x26 only in direct RAM traces
    // Only a specialized display trace reads these fields. A zero delta
    // denotes ordinary RAM. All dirty bits share the current display bank.
    uintptr_t dirty[RS_MAX_MEMORY];
    uint32_t plane_mask, waits;
    uint32_t host_fpsr, host_fpcr, guest_fpsr, guest_fpcr;
    uint32_t fp_scope; // 0 = independent, 1 = may keep FP state, 2 = state is live
    int32_t direction; // +1 or -1 for single string instructions
    _Alignas(16) RSVector vectors[8];
} RSFrame;

static inline uint32_t rs_frame_offset(const RSFrame *s, const RSOp *o)
{
    uint32_t a = o->disp;
    if (o->base < 8) a += s->r[o->base];
    if (o->index < 8) a += s->r[o->index] << o->scale;
    return (o->mode & RS_AS32) ? a : (uint16_t)a;
}

typedef struct {
    uint32_t words[RS_HOST_MAX_CODE / 4];
    unsigned bytes;
} RSCode;

// Waits are debited once per iteration. An early exit is safe only
// when every access precedes the first branch (exit_test proves this
// prefix is straight-line). Never pre-charge a skipped display access.
static inline bool rs_fixed_accesses(const RSPlan *p)
{
    return !p->conditional || (p->escape && p->nmem && p->memory[p->nmem - 1] < p->escape);
}

// Returns false if any effect cannot be proven restartable. Only a
// successful lowering may be published. The caller checks the code
// bytes, CS limit and budget again on every entry.
void rs_decode_block(RSBlock *, const uint8_t *, unsigned size, unsigned mode);

static inline void rs_decode_profile(RSBlock *b, const uint8_t *code, unsigned size,
                                     unsigned mode, bool issue)
{
    rs_decode_block(b, code, size, mode);
    if (issue && mode == (RS_OP32 | RS_AS32))
        for (unsigned i = 0; i < b->count; ++i) b->op[i].cycles = rs_issue_cost(b->op + i);
}

// Checked FP traces can only write through promoted words or private
// scratch. Never publish a trace that may need to undo a visible store.
bool rs_lower_target(RSBlock *, RSCode *, bool video, bool afp, bool scratch);
static inline bool rs_lower_mode(RSBlock *b, RSCode *code, bool video)
{
    return rs_lower_target(b, code, video, false, false);
}
static inline bool rs_lower(RSBlock *b, RSCode *code)
{
    return rs_lower_mode(b, code, false);
}
bool rs_vm_memory(RSVirtual *, const uint32_t *, unsigned, const RSBlock *, RSFrame *);
bool rs_wait(const RSBlock *, uint32_t, const uint8_t *);
bool rs_spin(const RSBlock *, uint32_t, const uint8_t *);
bool rs_native(RSBlock *, const uint8_t *code, uint32_t pc);
static inline RSFlags rs_writer_flags(const RSOp *op, const RSFrame *s, RSFlags f)
{
    // Keep the frequent exit paths small. TEST and AND set identical
    // flags, as do CMP and SUB. Preserve the full-width overflow bit
    // by using the same scalar ALU with a constant opcode.
    if (op->kind == RS_TEST || op->kind == RS_AND) {
        rs_alu(RS_TEST, op->width, s->lhs, s->rhs, &f);
        return f;
    }
    if ((op->kind == RS_CMP || op->kind == RS_SUB) && op->width == 4) {
        rs_alu(RS_CMP, 4, s->lhs, s->rhs, &f);
        return f;
    }
    if (op->kind == RS_ADD && op->width == 4) {
        rs_alu(RS_ADD, 4, s->lhs, s->rhs, &f);
        return f;
    }
    if (rs_is_shift(op->kind)) {
        rs_shift(op, s->lhs, op->src == RS_CX ? s->rhs : op->imm, &f);
        return f;
    }
    if (op->kind == RS_WIDE) {
        rs_product(op->width, op->extra & 1, s->lhs, s->rhs, &f);
        return f;
    }
    if (op->kind == RS_IMUL && (op->mode & RS_386)) {
        rs_imul_386(op->opcode, op->width, s->lhs, s->rhs, &f);
        return f;
    }
    if (op->kind == RS_ADC || op->kind == RS_SBB) f.low = s->carry_in;
    else if (op->kind == RS_INC || op->kind == RS_DEC) f.low = s->carry;
    rs_alu(op->kind, op->width, s->lhs, s->rhs, &f);
    return f;
}
static inline RSFlags rs_exit_flags(const RSBlock *b, const RSFrame *s, RSFlags f, unsigned writer)
{
    return writer ? rs_writer_flags(b->op + writer - 1, s, f) : f;
}
static inline RSFlags rs_trace_flags(const RSBlock *b, const RSFrame *s, RSFlags f)
{
    unsigned writer = b->plan.escape && s->taken == RS_ESCAPE ? b->plan.escape : b->plan.writer;
    return rs_exit_flags(b, s, f, writer);
}
#endif
