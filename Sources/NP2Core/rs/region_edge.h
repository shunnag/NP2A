// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A timer may split any instruction pair. Run a bounded prefix to
// reach the existing Arm entry and an exact suffix up to the common
// deadline. Use only the already validated graph, never decode, follow
// guest pointers, take faults or publish code on a worker.
#ifndef NP2A_RS_REGION_EDGE_H
#define NP2A_RS_REGION_EDGE_H
#include "region.h"

typedef struct {
    uint32_t pc, prev;
    RSFlags flags;
    const RSOp *last;
} RSEdge;

static inline uint32_t rs_edge_get(const RSFrame *s, unsigned reg, unsigned w)
{
    if (w == 1 && reg >= 4) return (s->r[reg - 4] >> 8) & 255;
    return s->r[reg] & rs_mask(w);
}

static inline void rs_edge_put(RSFrame *s, unsigned reg, unsigned w, uint32_t value)
{
    if (w == 1 && reg >= 4)
        s->r[reg - 4] = (s->r[reg - 4] & ~0xff00u) | ((value & 255) << 8);
    else s->r[reg] = (s->r[reg] & ~rs_mask(w)) | (value & rs_mask(w));
}

// Only the non-stack subset admitted by rs_region_node in 32-bit
// protected mode. All arithmetic and branch conditions use the same
// functions as the interpreter. A miss discards the private frame.
static inline bool rs_edge_step(const RSOp *o, RSChain *x, RSEdge *e)
{
    RSFrame *s = &x->frame;
    unsigned k = o->kind, w = o->width;
    uint32_t next = e->pc + o->len;
    unsigned cost = o->cycles;
    if (k >= RS_JMP && k <= RS_JCXZ) {
        unsigned aw = o->mode & RS_AS32 ? 4 : 2;
        uint32_t cx = rs_edge_get(s, RS_CX, aw);
        if (rs_take(o, e->flags, cx)) {
            cost = rs_branch_cost(o);
            next += o->imm;
        }
        if (k == RS_LOOP) rs_edge_put(s, RS_CX, aw, cx - 1);
    } else if (k != RS_NOP) {
        if ((k > RS_SET && !(k >= RS_SHL && k <= RS_SAR)) || rs_memory(o) || o->dst >= 8)
            return false;
        unsigned sw = rs_src_width(o);
        uint32_t a = rs_edge_get(s, o->dst, w);
        uint32_t b = o->src < 8 ? rs_edge_get(s, o->src, sw) : o->imm;
        uint32_t r;
        if (rs_is_shift(k)) {
            if (o->src == RS_CX) cost += b & 31;
            r = rs_shift(o, a, b, &e->flags);
        } else if (k == RS_LEA) r = rs_frame_offset(s, o);
        else if (k == RS_XCHG) {
            if (o->src >= 8) return false;
            rs_edge_put(s, o->src, w, a);
            r = b;
        } else if (k == RS_MOVSX) r = rs_sext(b, sw);
        else if (k == RS_CMOV) r = rs_condition(o->cc, e->flags) ? b : a;
        else if (k == RS_SET) r = rs_condition(o->cc, e->flags);
        else r = rs_alu(k, w, a, b, &e->flags);
        if (k != RS_CMP && k != RS_TEST) rs_edge_put(s, o->dst, w, r);
    }
    s->budget -= (int32_t)cost;
    e->prev = e->pc;
    e->pc = next;
    e->last = o;
    return true;
}

static inline bool rs_walk_edge(const RSRegion *g, RSChain *x, RSEdge *e, bool prefix)
{
    if (g->path < RS_FLAT || g->padding || g->ram) return false;
    uint32_t head = g->low + g->offset[1];
    unsigned id = 1, left = 96;
    while (prefix ? e->pc != head : x->frame.budget > 0) {
        if (!left-- || x->frame.budget <= 0) return false;
        uint32_t offset = e->pc - g->low;
        if (offset >= g->span) return false;
        if (id > g->count || g->offset[id] != offset) {
            for (id = 1; id <= g->count && g->offset[id] != offset; id++) {}
            if (id > g->count) return false;
        }
        if (!rs_edge_step(&g->op[id++], x, e)) return false;
    }
    return true;
}
#endif
