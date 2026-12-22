// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_LOWER_H
#define NP2A_RS_LOWER_H
#include "trace.h"
enum { NEED_C = 1, NEED_Z = 2, NEED_NZCV = 4, NEED_PARITY = 8 };
static inline bool rs_host_condition(const RSOp *o)
{
    return (o->kind == RS_SET || o->kind == RS_CMOV || o->kind == RS_JCC) &&
           (o->cc < 2 || o->cc >= 8);
}
static inline unsigned rs_uses(const RSOp *o)
{
    switch (o->kind) {
    case RS_ADC: case RS_SBB: return NEED_C;
    case RS_LOOP: return o->cc == 2 ? 0 : NEED_Z;
    case RS_SET: case RS_CMOV: case RS_JCC:
        if (rs_host_condition(o)) return 0;
        return o->cc < 4 ? NEED_C : o->cc < 6 ? NEED_Z : NEED_C | NEED_Z;
    default: return 0;
    }
}

static inline bool rs_variable_shift(const RSOp *o)
{
    return o->kind >= RS_SHL && o->kind <= RS_SAR && o->src == RS_CX;
}

static inline unsigned rs_sets(const RSOp *o)
{
    unsigned k = o->kind;
    if (k == RS_INC || k == RS_DEC) return NEED_Z;
    // The 386 partial product also changes the undefined ZF. Do not
    // reuse a stale zero test if it is consumed before the next writer.
    if (k == RS_IMUL) return (o->mode & RS_386) ? NEED_C | NEED_Z : NEED_C;
    if (k <= RS_NEG) return NEED_C | NEED_Z;
    if (rs_is_shift(k) && (o->imm || rs_variable_shift(o))) return k < RS_SHL ? NEED_C : NEED_C | NEED_Z;
    return 0;
}

static inline unsigned rs_reg_mask(unsigned r, unsigned w)
{
    return r < 8 ? 1u << (w == 1 ? r & 3 : r) : 0;
}

typedef struct {
    unsigned cycles, invariant; // bit per loop-invariant memory operand
    unsigned writeback;
    int16_t stride[RS_MAX_MEMORY]; // byte steps, zero for invariant operands
    uint8_t slot[RS_MAX_MEMORY]; // first reference to each promoted word
    int skip[RS_MAX_OPS];
    unsigned join[RS_MAX_OPS], need[RS_MAX_OPS];
} RSFlow;
bool rs_arm64(const RSBlock *, const RSFlow *, RSCode *);
#endif
