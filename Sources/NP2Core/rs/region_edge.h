// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A timer may split any instruction pair. Run a bounded prefix to
// reach the existing Arm entry and an exact suffix up to the common
// deadline. Use only the already validated graph, never decode, follow
// guest pointers, take faults or publish code on a worker.
#ifndef NP2A_RS_REGION_EDGE_H
#define NP2A_RS_REGION_EDGE_H
#include "region.h"
#include <string.h>

// Same layout as the direct lookup emitted by page_pointer. Only the
// tag and private host pointer are visible to a region. Never place a
// borrowed RAM pointer, a device mapping or a page walk in this table.
typedef struct {
    uint32_t tag, reserved;
    uint8_t *host;
    uint32_t unused[2];
} RSEdgePage;
_Static_assert(sizeof(RSEdgePage) == 24 && offsetof(RSEdgePage, host) == 8, "DTLB view");

// Separate the address proof from the region's code exclusion proof.
// A serial chain must check a successful store for aliases itself.
static inline uint8_t *rs_chain_address(RSPath path, const RSChain *x,
                                         uint32_t a, unsigned width, bool store)
{
    if (!x->ram || path < RS_USER) return NULL;
    if (path == RS_USER) {
        const RSUserPage *p = (const RSUserPage *)x->ram + (a >> 12);
        uintptr_t bias = store ? p->write : p->read;
        unsigned off = a & 4095;
        if (!bias || off > 4096 - width || (store && width == 1 && off == 0x457)) return NULL;
        return (uint8_t *)(bias + a);
    }
    const RSEdgePage *pages = x->ram;
    const RSEdgePage *p = &pages[(a >> 12) & RS_TLB_MASK];
    unsigned key = rs_page_key(path, store), offset = a & 4095;
    if ((p->tag ^ a) >= 4096 || !(p->tag & (1u << rs_direct_bit(key))) ||
        offset > 4096 - width || (store && width == 1 && offset == 0x457)) return NULL;
    return p->host + offset;
}

static inline uint8_t *rs_edge_address(const RSRegion *g, const RSChain *x,
                                       uint32_t a, unsigned width, bool store)
{
    // Physical overlap with code was ruled out before dispatch for
    // every byte of any page that was granted write permission.
    return rs_chain_address(g->path, x, a, width, store);
}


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

// No stack, device, SIMD, privilege or control-state operations.
// The caller supplies an exact-width private operand or NULL.
// All arithmetic and branch conditions use the interpreter's helpers.
static inline bool rs_edge_op(const RSOp *o, RSChain *x, RSEdge *e, uint8_t *p)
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
        if (k > RS_SAR || o->dst > RS_MEM) return false;
        unsigned sw = rs_src_width(o);
        uint32_t data = 0;
        if (rs_memory(o)) {
            if (!p) return false;
            memcpy(&data, p, o->src == RS_MEM ? sw : w);
        }
        uint32_t a = o->dst == RS_MEM ? data : rs_edge_get(s, o->dst, w);
        uint32_t b = o->src == RS_MEM ? data : o->src < 8 ? rs_edge_get(s, o->src, sw) : o->imm;
        uint32_t r;
        if (k == RS_IMUL && o->opcode != 0x0f) a = o->imm;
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
        else if (k == RS_IMUL && (o->mode & RS_386)) r = rs_imul_386(o->opcode, w, a, b, &e->flags);
        else r = rs_alu(k, w, a, b, &e->flags);
        if (rs_stores(o)) memcpy(p, &r, w);
        else if (k != RS_CMP && k != RS_TEST) rs_edge_put(s, o->dst, w, r);
    }
    s->budget -= (int32_t)cost;
    e->prev = e->pc;
    e->pc = next;
    e->last = o;
    return true;
}

static inline bool rs_edge_step(const RSRegion *g, const RSOp *o, RSChain *x, RSEdge *e)
{
    uint8_t *p = NULL;
    if (rs_memory(o)) {
        unsigned width = o->src == RS_MEM ? rs_src_width(o) : o->width;
        p = rs_edge_address(g, x, rs_frame_offset(&x->frame, o), width, rs_stores(o));
    }
    return rs_edge_op(o, x, e, p);
}

// A conditional loop may have several different lap times. A small
// remainder can therefore retire its final branch even when the
// worst-case straight-line budget is unavailable. Follow at most
// one lap, including skipped operands, on the same private windows.
// The prefix must reach the loop entry. The suffix must reach zero.
static inline bool rs_trace_edge(const RSBlock *b, RSChain *x, RSEdge *e, bool prefix)
{
    const RSPlan *p = &b->plan;
    unsigned id = 0, offset = 0, mi = 0;
    while (x->frame.budget > 0) {
        uint32_t pc = e->pc - b->tag;
        if (!pc && (prefix || id)) return prefix;
        if (pc >= p->size) return false;
        while (offset < pc && id < p->count) offset += b->op[id++].len;
        if (offset != pc || id >= p->count) return false;
        const RSOp *o = b->op + id;
        uint8_t *address = NULL;
        if (rs_memory(o)) {
            while (mi < p->nmem && p->memory[mi] < id) mi++;
            if (mi >= p->nmem || p->memory[mi] != id) return false;
            const RSWindow *w = x->frame.window + mi;
            uint32_t linear = rs_frame_offset(&x->frame, o);
            if (linear - w->first > w->span) return false;
            address = (uint8_t *)(w->bias + linear);
        }
        if (!rs_edge_op(o, x, e, address)) return false;
        offset += o->len;
        id++;
    }
    return !prefix;
}

static inline bool rs_walk_edge(const RSRegion *g, RSChain *x, RSEdge *e, bool prefix)
{
    if (g->path < RS_FLAT || g->padding || rs_region_fp(g) || (g->ram && g->path == RS_FLAT)) return false;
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
        if (!rs_edge_step(g, &g->op[id++], x, e)) return false;
    }
    return true;
}
#endif
