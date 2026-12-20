// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A bounded graph of previously linked flat 32-bit blocks. A node
// accepts one existing entry point. Targets outside the graph exit.
// The code generator never follows guest pointers or reads guest RAM.
#ifndef NP2A_RS_REGION_H
#define NP2A_RS_REGION_H
#include "chain.h"

enum {
    RS_REGION_NODES = 32, RS_REGION_OPS = 240, RS_REGION_BYTES = 2048,
    RS_REGION_TAKEN = 256
};

typedef struct {
    uint32_t low, span;
    uint32_t base, disp; // invariant frame register, lowest slot displacement
    RSPath path;
    bool padding;
    // 1-based IDs. ID zero means no instruction or no flag change.
    uint16_t offset[RS_REGION_OPS + 1];
    RSOp op[RS_REGION_OPS + 1];
} RSRegion;

enum { RS_HOT = 512, RS_LINKED, RS_DECLINED };
bool rs_region_node(const RSBlock *);
void rs_region_build(RSBlock *);
const RSOp *rs_region_run(RSBlock *, RSChain *, const uint8_t *, uint32_t *, uint32_t *, RSFlags *);
bool rs_lower_region(const RSBlock *const nodes[], unsigned count, RSRegion *, RSCode *);

// A failed first guard has no effects. Otherwise reconstruct PREV_EIP
// even if the first access of a *different* block failed. The active
// writer and the last retired instruction may be in different blocks.
static inline const RSOp *rs_region_finish(const RSRegion *g, const RSChain *x,
                                           uint32_t *pc, uint32_t *prev, RSFlags *flags)
{
    if (!x->last) return NULL;
    unsigned id = x->last & 255;
    const RSOp *o = g->op + id;
    *prev = g->low + g->offset[id];
    *pc = *prev + o->len + ((x->last & RS_REGION_TAKEN) ? o->imm : 0);
    if (x->writer) {
        const RSOp *writer = g->op + x->writer;
        if (rs_is_shift(writer->kind)) flags->ov = x->overflow;
        *flags = rs_writer_flags(writer, &x->frame, *flags);
    }
    return o;
}
#endif
