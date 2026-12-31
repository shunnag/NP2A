// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Only the CPU thread builds regions, after committing an ordinary
// chain. No change to the decoder or guest-visible memory permissions.
#include "machine.h"
#include "cache.h"
#include "region.h"
#include "runtime.h"
#include "parallel.h"
#include "simd.h"
#include "rs_mp.h"

enum { SLOT_BITS = 11, SLOTS = 1u << SLOT_BITS, WAYS = 4, MIN_VISITS = 16 };
static RSRegionCode entries[SLOTS];

void rs_clear_regions(void)
{
    memset(entries, 0, sizeof(entries));
}

// Only the stable slot number lives in the decoded block. A hot hit
// still takes one lookup, with full identity checks. Pick a victim in
// the compiler, never during speculative execution on the other CPU.
static uint64_t last_use[SLOTS];

static unsigned select_slot(const RSBlock *head)
{
    unsigned start = ((head->tag * 2654435769u) >> (32 - SLOT_BITS)) & ~(WAYS-1);
    unsigned pick = start;
    for (unsigned i = start; i < start + WAYS; ++i) {
        const RSRegionCode *e = entries + i;
        if (!e->run || e->generation != rs_host_generation()) return i;
        if (e->pc == head->tag && e->mode == head->mode && e->graph.path == head->plan.path)
            return i;
        if (last_use[i] < last_use[pick]) pick = i;
    }
    return pick;
}

typedef struct {
    const RSBlock *node[RS_REGION_NODES];
    unsigned count, ops, mode;
    uint32_t first, end;
    uint32_t origin, size;
    const uint8_t *bytes;
    RSPath path;
} Graph;

static void consider(Graph *g, uint32_t pc)
{
    uint32_t offset = pc - g->origin;
    if (offset >= g->size || g->count == RS_REGION_NODES) return;
    const RSBlock *b = rs_slot(pc);
    if (b->tag != pc || b->mode != g->mode || b->plan.path != g->path ||
        b->plan.visits < MIN_VISITS || !b->plan.native ||
        b->plan.generation != rs_host_generation() || !rs_region_node(b) ||
        g->ops + b->plan.count > RS_REGION_OPS) return;
    for (unsigned i = 0; i < g->count; i++) if (g->node[i] == b) return;
    uint32_t first = g->first < pc ? g->first : pc;
    uint32_t end = pc + b->plan.size;
    if (end < g->end) end = g->end;
    if (end - first > RS_REGION_BYTES || b->size > g->size - offset ||
        !rs_same(b, g->bytes + offset)) return;
    g->first = first;
    g->end = end;
    g->ops += b->plan.count;
    g->node[g->count++] = b;
}

void rs_region_build(RSBlock *head)
{
    head->plan.visits = RS_DECLINED;
    // Graph edges use only the direct slots. A second mapping of
    // the same PC can run its own translation, but cannot be a root.
    if (head != rs_slot(head->tag)) return;
    Graph g = { .first = head->tag, .path = head->plan.path, .mode = head->mode,
                .size = RS_LOW_SIZE, .bytes = mem };
    if (rs_paged_path(g.path)) {
        // One live code translation only. No speculative page walk,
        // access-bit update or dependency on an adjacent mapping.
        unsigned available = 0;
        const uint8_t *p = rs_fetch_window(head->tag - CS_BASE, &available);
        unsigned offset = head->tag & CPU_PAGE_MASK;
        if (!p || available != CPU_PAGE_SIZE - offset) return;
        g.origin = head->tag - offset;
        g.size = CPU_PAGE_SIZE;
        g.bytes = p - offset;
    }
    consider(&g, head->tag);
    for (unsigned i = 0; i < g.count; i++) {
        const RSBlock *b = g.node[i];
        const RSOp *last = b->op + b->plan.count - 1;
        uint32_t pc = b->tag + b->plan.size;
        if (rs_dynamic_target(last)) consider(&g, b->return_hint);
        else if (last->kind == RS_CALL) consider(&g, pc + last->imm);
        else {
            if (last->kind >= RS_JMP) consider(&g, pc + last->imm);
            if (last->kind != RS_JMP) consider(&g, pc);
        }
    }
    if (g.count < 2) return;
    RSCode code;
    RSRegion region = {0};
    // Breadth-first order makes each smaller prefix a valid graph.
    // Shrink to fit the same code limit as a single trace.
    while (!rs_lower_region(g.node, g.count, &region, &code)) {
        g.count = g.count * 4 / 5;
        if (g.count < 2) return;
    }
    RSNative run = rs_host_publish(code.words, code.bytes), alternate = NULL;
    if (!run) return;
    unsigned pc = head->plan.region_precision;
    if (region.fp_stack && pc && pc != region.fp_precision) {
        // A second program shares all byte checks, offsets, retirement
        // indices and exits with the first one. Do not borrow a pointer
        // to the first program after a generation change.
        uint32_t generation = rs_host_generation();
        RSRegion other = region;
        if (rs_lower_region_as(g.node, g.count, &other, &code, pc)) {
            other.fp_precision = region.fp_precision;
            if (!memcmp(&region, &other, sizeof(region)))
                alternate = rs_host_publish(code.words, code.bytes);
            if (generation != rs_host_generation()) return;
            if (alternate) region.other_precision = pc;
        }
    }
    unsigned slot = select_slot(head);
    last_use[slot] = rs_runtime.region_runs;
    head->plan.region_slot = slot;
    RSRegionCode *e = entries + slot;
    e->pc = head->tag;
    e->mode = head->mode;
    e->generation = rs_host_generation();
    e->graph = region;
    rs_region_cover(e, g.node, g.count);
    memcpy(e->bytes, g.bytes + (region.low - g.origin), region.span);
    e->run = run;
    e->alternate = alternate;
    head->plan.visits = RS_LINKED;
    rs_runtime.regions++;
    rs_runtime.compiled++;
}

const RSRegionCode *rs_region_cached(const RSBlock *b)
{
    const RSRegionCode *e = entries + (b->plan.region_slot & (SLOTS - 1));
    if (e->pc != b->tag || e->mode != b->mode || e->generation != b->plan.generation ||
        e->graph.path != b->plan.path || !e->run) return NULL;
    return e;
}

// Revalidate every instruction, including branch destinations, against
// the current CPU's live memory. Never retain a RAM pointer.
#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
const RSOp *rs_region_run(RSBlock *b, RSChain *x, const uint8_t *code,
                          uint32_t *pc, uint32_t *prev, RSFlags *flags)
{
    // Byte identity at the same linear address is insufficient when
    // the permission regime differs. Rebase only after checking both.
    const RSRegionCode *e = rs_region_cached(b);
    if (!e) {
        b->plan.visits = 0;
        return NULL;
    }
    const RSRegion *g = &e->graph;
    if (!rs_region_fits(g, CS_BASE) || (x->blocked & g->ram)) return NULL;
    // A region records 16-bit exits only. Use the linked fragment
    // to distinguish a sequential 10000h from a branch to zero.
    if (g->path == RS_REAL && g->low - CS_BASE == 0x10000u - g->span && rs_checked())
        return NULL;
    x->code = code - (b->tag - g->low);
    if (!rs_same_span(x->code, e->bytes, e->prefix) ||
        (e->suffix < g->span && !rs_same_span(x->code + e->suffix,
                                              e->bytes + e->suffix, g->span - e->suffix))) {
        b->plan.visits = 0;
        return NULL;
    }
    if (g->padding && !rs_padding_safe(g->low - CS_BASE, g->span)) return NULL;
    RSNative run = e->run;
    if (rs_region_fp(g)) {
        rs_release_xmm(x);
        if (!rs_x87_enter(x, g)) {
            // Rebuild once, on the serial CPU thread, if Windows
            // switches between extended and narrow FP control words.
            if (g->fp_stack && x->fp_precision && x->fp_precision != g->fp_precision &&
                !b->plan.region_precision) {
                b->plan.region_precision = x->fp_precision;
                b->plan.visits = RS_HOT;
            }
            return NULL;
        }
        if (x->fp_precision != g->fp_precision) run = e->alternate;
    }
    if (g->vectors == 8) {
        if (x->vectors || !rs_xmm_context() || !rs_simd_ready(8)) return NULL;
        rs_release_xmm(x);
        rs_simd_load(x->frame.vectors, 8);
    } else if (g->vectors && !rs_chain_xmm(x, g->floating)) return NULL;
    x->overflow = flags->ov;
    run(x);
    if (!x->last) {
        // A frame can straddle two readable pages for an entire call.
        // An eager test of the whole frame then rejects every iteration,
        // even when the executed path uses only a few slots. Ask the
        // serial compiler for one replacement without that assumption.
        // Keep the ordinary leaf until the next publication. A timeout
        // and a guard inside the first node do not count as a failed probe.
        if (g->path == RS_USER && g->base < 8 && !x->visits &&
            x->frame.budget >= g->minimum && b->plan.slot_misses < RS_SLOT_RETRY &&
            ++b->plan.slot_misses == RS_SLOT_RETRY) {
            b->plan.slot_hint = ((g->base + 1) << 12) | (x->frame.r[g->base] & 4095);
            b->plan.visits = RS_HOT;
        }
        return NULL;
    }
    if (g->base < 8 && b->plan.slot_misses) b->plan.slot_misses = 0;
    if (rs_region_fp(g) && x->fp_id) rs_x87_leave(x, g);
    if (g->vectors == 8) {
        if (x->vector_visit) {
            rs_simd_save(x->frame.vectors, 8);
            rs_runtime.simd_runs++;
        }
    } else if (g->vectors) {
        x->vectors += !!x->vector_visit;
        x->arithmetic += !!x->math_visit;
    }
    // A slice can begin in a rarely taken arm. Prefer a translation
    // rooted at the counted loop header so the next job can enter it
    // within one lap. This pointer is only a hint. The scheduler must
    // still validate the complete candidate against the active CPU.
    if (!rs_region_fp(g) && !g->vectors && !g->stack && rs_mp_count > 1 && g->path >= RS_FLAT && x->visits >= 16) {
        const RSBlock *next = b;
        if (g->repeat.period && b->tag != g->header) {
            const RSBlock *h = rs_slot(g->header);
            if (h->tag == g->header && h->plan.visits == RS_LINKED && h->plan.path == g->path)
                next = h;
        }
        rs_backedge[rs_mp_id] = next;
    }
    last_use[b->plan.region_slot & (SLOTS - 1)] = ++rs_runtime.region_runs;
    rs_runtime.region_blocks += x->visits;
    rs_runtime.by_path[g->path >= RS_USER ? 3 : g->path - RS_REAL] += x->visits;
    return rs_region_finish(g, x, pc, prev, flags);
}
