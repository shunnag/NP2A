// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A bounded graph of previously linked blocks in a single mode. A node
// accepts one existing entry point. Targets outside the graph exit.
// The code generator never follows guest pointers or reads guest RAM.
#ifndef NP2A_RS_REGION_H
#define NP2A_RS_REGION_H
#include "chain.h"

enum {
    RS_REGION_NODES = 32, RS_REGION_OPS = 240, RS_REGION_BYTES = 2048,
    RS_REGION_TAKEN = 256
};

// A hint for grouping independent CPU slices. Code may change the
// counter, wrap it, or take another exit. Correctness never relies
// on the estimate. A zero period means there is no usable hint.
typedef struct {
    uint32_t limit;
    unsigned period;
    uint8_t reg;
    bool down;
} RSRepeat;

static inline RSRepeat rs_repeat(const RSOp *end, unsigned count, unsigned period)
{
    if (count >= 2 && end->kind == RS_LOOP && end->cc == 2 && (end->mode & RS_AS32))
        return (RSRepeat){0, period, RS_CX, true};
    if (count >= 2 && end->kind == RS_JCC) {
        const RSOp *o = end - 1;
        if (o->dst >= 8 || o->width != 4) return (RSRepeat){0};
        if (end->cc == 5 && (o->kind == RS_DEC ||
            (o->kind == RS_SUB && o->src == RS_IMM && o->imm == 1)))
            return (RSRepeat){0, period, o->dst, true};
        // INC, CMP, JB/JNZ or JBE. Only the inclusive case has
        // another iteration once the unsigned operands compare equal.
        if ((end->cc == 2 || end->cc == 5 || end->cc == 6) && o->kind == RS_CMP &&
            o->src == RS_IMM && count >= 3 && o[-1].dst == o->dst &&
            o[-1].width == 4 && o[-1].kind == RS_INC)
            return (RSRepeat){o->imm + (end->cc == 6), period, o->dst, false};
    }
    return (RSRepeat){0};
}

typedef struct {
    RSRepeat repeat;
    uint32_t header; // target of the estimated backedge when period is nonzero
    uint32_t low, span;
    uint32_t base, disp; // invariant frame register, lowest slot displacement
    RSPath path;
    bool padding;
    uint8_t vectors; // none, 8-byte MMX or 16-byte XMM, never mixed
    bool floating, stack, fp_math, fp_stack;
    uint16_t ram;
    uint8_t count, fp_empty;
    uint8_t fp_precision; // zero for precision-independent predicates
    uint8_t other_precision; // zero unless the alternate entry was published
    uint16_t minimum; // budget required to enter the first node
    uint16_t slot_hint; // compilation hint, never authorizes an access
    // 1-based IDs. ID zero means no instruction or no flag change.
    uint16_t offset[RS_REGION_OPS + 1];
    RSOp op[RS_REGION_OPS + 1];
} RSRegion;

// A region can repeatedly retire a self-contained PC64 expression.
// Its final FCOMP must pop the only surviving temporary, exposing
// exactly the entry TOP and tags. No borrowed stack inputs or stores.
static inline bool rs_region_predicate(const RSBlock *b)
{
    const RSX87Plan *p = &b->plan.stack;
    if (p->required || !p->empty || !p->compare || p->top != 7 || p->live != 128 ||
        (p->arithmetic ? (!p->run || p->precision != 64) : (p->run || p->last > 2)) ||
        p->status_tail != 3 || p->last + 4u != b->plan.count ||
        b->plan.path != RS_USER || b->mode != (RS_OP32 | RS_AS32)) return false;
    const RSOp *o = b->op + p->last;
    if ((o->opcode != 0xd8 && o->opcode != 0xdc) ||
        o->src != RS_MEM || (o->imm & 0x38) != 0x18 ||
        o[1].kind != RS_X87 || o[1].dst != RS_AX ||
        o[2].kind != RS_TEST || o[3].kind != RS_JCC) return false;
    unsigned prefix = b->op->kind == RS_MOV;
    if (prefix && (b->op->dst >= 8 || p->arithmetic)) return false;
    if (!p->arithmetic && p->last != prefix + 1) return false;
    for (unsigned i = prefix; i <= p->last; ++i)
        if (b->op[i].kind != RS_X87 || rs_stores(b->op + i)) return false;
    return true;
}

// Stack coordinates in a graph are always relative to entry TOP.
// The first incoming edge suggests the height at each node. Generated
// code verifies it even on a loop and on every other incoming edge.
enum { RS_FP_TOP = 7u << 8, RS_FP_POP = 1u << 11, RS_FP_C1 = 1u << 12,
       RS_FP_PE = 1u << 13, RS_FP_MATH = 1u << 14, RS_FP_CARRY = 1u << 15 };
// A final FCOM[P]/FUCOM[P] or FCOMPP/FUCOMPP retired with FNSTSW,
// TEST and Jcc. The standalone plan still names the stack just before
// the pop. Only a graph keeps the post-comparison bank live in its frame.
static inline unsigned rs_region_pops(const RSBlock *b)
{
    const RSX87Plan *p = &b->plan.stack;
    if (!p->compare) return 0;
    const RSOp *o = b->op + p->last;
    return o->opcode == 0xda || o->opcode == 0xde ? 2 : (o->imm >> 3) & 1;
}

static inline bool rs_region_stack(const RSBlock *b)
{
    const RSX87Plan *p = &b->plan.stack;
    if ((p->precision != 64 && p->precision != 53 && p->precision != 24) ||
        b->plan.path != RS_USER || b->mode != (RS_OP32 | RS_AS32) ||
        !(p->empty || p->required) || p->last >= b->plan.count) return false;
    const RSOp *o = b->op + p->last;
    if (o->kind != RS_X87) return false;
    if (!p->compare) return !p->status_tail;
    return o->opcode != 0xd9 && p->status_tail == 3 && p->last + 4u == b->plan.count &&
           o[1].kind == RS_X87 && o[1].dst == RS_AX && o[2].kind == RS_TEST &&
           o[3].kind == RS_JCC && !rs_region_predicate(b);
}

static inline bool rs_region_fp(const RSRegion *g)
{
    return g->fp_stack || g->fp_empty;
}

bool rs_x87_enter(RSChain *, const RSRegion *);
void rs_x87_leave(RSChain *, const RSRegion *);

// Per-node intervals. A head has a nonzero width. Members use a
// byte displacement from that head's lowest address. This plan does
// not outlive compilation and never contains a guest RAM pointer.
typedef struct {
    uint32_t members, stores;
    uint8_t delta[RS_MAX_OPS], width[RS_MAX_OPS];
} RSLocalSlots;
void rs_local_slots(RSLocalSlots *, const RSRegion *, const RSOp *, unsigned);

// Owned by the serial compiler. All workers return before the next
// publication. The live mapping is validated separately for each CPU.
typedef struct {
    RSNative run, alternate;
    uint32_t pc, generation, mode;
    uint16_t prefix, suffix;
    RSRegion graph;
    uint8_t bytes[RS_REGION_BYTES];
} RSRegionCode;

// Calls and forward jumps can make a region sparse. Exclude at most
// its largest uncovered gap from the byte comparison, keeping both
// sides contiguous. Every decoded instruction stays covered, including
// overlapping decodes. Stores still guard the full original span.
static inline void rs_region_cover(RSRegionCode *e, const RSBlock *const *blocks, unsigned count)
{
    const RSRegion *g = &e->graph;
    e->prefix = e->suffix = g->span;
    if (g->span < 128 || count > RS_REGION_NODES) return;
    uint16_t start[RS_REGION_NODES], end[RS_REGION_NODES];
    for (unsigned i = 0; i < count; ++i) {
        unsigned offset = blocks[i]->tag - g->low, j = i;
        while (j && start[j-1] > offset) {
            start[j] = start[j-1];
            end[j] = end[j-1];
            --j;
        }
        start[j] = offset;
        end[j] = offset + blocks[i]->plan.size;
    }
    unsigned limit = 0, gap = 95;
    for (unsigned i = 0; i < count; ++i) {
        if (start[i] > limit + gap) {
            gap = start[i] - limit;
            e->prefix = limit;
            e->suffix = start[i];
        }
        if (end[i] > limit) limit = end[i];
    }
}

enum { RS_HOT = 512, RS_LINKED, RS_DECLINED };
enum { RS_SLOT_RETRY = 4 };
const RSRegionCode *rs_region_cached(const RSBlock *);
bool rs_region_node(const RSBlock *);
void rs_region_build(RSBlock *);
const RSOp *rs_region_run(RSBlock *, RSChain *, const uint8_t *, uint32_t *, uint32_t *, RSFlags *);
bool rs_lower_region_as(const RSBlock *const [], unsigned, RSRegion *, RSCode *, unsigned);
static inline bool rs_lower_region(const RSBlock *const nodes[], unsigned count, RSRegion *g, RSCode *out)
{
    return rs_lower_region_as(nodes, count, g, out, 0);
}

// A linear cache hit can have a different CS:IP. Do not permit
// fallthrough or a taken edge to enter a block across an IP wrap.
// Wrapped targets leave the graph, then resume at the masked IP.
static inline bool rs_region_fits(const RSRegion *g, uint32_t cs)
{
    return g->path >= RS_FLAT ||
           (g->low >= cs && g->low - cs <= 0x10000u - g->span);
}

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
    if (g->path < RS_FLAT) *prev -= x->base[RS_CS];
    *pc = *prev + o->len + ((x->last & RS_REGION_TAKEN) ? o->imm : 0);
    if (rs_dynamic_target(o)) *pc = x->frame.taken;
    if (g->path < RS_FLAT) *pc &= 0xffff;
    if (x->writer) {
        const RSOp *writer = g->op + x->writer;
        if (rs_is_shift(writer->kind)) flags->ov = x->overflow;
        *flags = rs_writer_flags(writer, &x->frame, *flags);
    }
    return o;
}
#endif
