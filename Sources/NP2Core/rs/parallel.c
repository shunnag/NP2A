// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Coalesce only quanta in which the CPUs cannot observe each other.
// Workers have a private register file. Invariant accesses need at
// most eight ordinary operands (128 bytes). A varying address needs
// a private copy of its entire page and bounds for every access.
// No worker may reenter the emulator, touch the code cache, access
// the guest bus, take an exception or call into Hypervisor.framework.
#if defined(__APPLE__) && defined(__aarch64__)
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#endif
#include "parallel.h"
#include "idle.h"
#include "rs_mp.h"
#include "simd.h"
#include "workers.h"
#include "cache.h"
#include "runtime.h"
#include "trace.h"
#include "region_edge.h"
#include "boost.h"
#include <stdlib.h>

_Static_assert((int)RS_CPUS <= RS_BOOST_CPUS, "increase fractional counter storage");

const RSBlock *rs_backedge[RS_CPUS];
enum { SCHED_AUTO, SCHED_SERIAL, SCHED_BATCH, SCHED_POOL, SCHED_PARALLEL };
enum { TAILS = 256 };
_Static_assert(RS_MAX_MEMORY * 16 <= CPU_PAGE_SIZE, "worker slots must fit");
enum { PRIVATE_SIZE = RS_MAX_MEMORY * CPU_PAGE_SIZE };
_Static_assert(PRIVATE_SIZE - 1 <= UINT16_MAX, "worker offsets must fit");
static _Alignas(128) uint8_t scratch[RS_CPUS][PRIVATE_SIZE];
static _Alignas(128) RSEdgePage private_pages[RS_CPUS][RS_TLB_COUNT];
static RSUserPage private_map[RS_CPUS][RS_USER_PAGES];
static unsigned prior_page[RS_CPUS][RS_MAX_MEMORY], prior_pages[RS_CPUS];
static unsigned policy;
static RSBlock tails[TAILS];
// On the emulation queue only. An address predicts which private job
// to try first, never the validity, length or outcome of a transaction.
static uint64_t short_runs[128];

void rs_clear_suffixes(void)
{
    memset(tails, 0, sizeof(tails));
    memset(rs_backedge, 0, sizeof(rs_backedge));
}

static uint64_t *short_slot(const RSBlock *block)
{
    return short_runs + ((block->tag ^ (block->tag >> 8)) & 127);
}

void rs_batch_start(void)
{
    const char *s = getenv("NP2A_RS_SMP");
    policy = s && !strcmp(s, "serial") ? SCHED_SERIAL :
             s && !strcmp(s, "batch") ? SCHED_BATCH :
             s && !strcmp(s, "pool") ? SCHED_POOL :
             s && !strcmp(s, "parallel") ? SCHED_PARALLEL : SCHED_AUTO;
    memset(rs_backedge, 0, sizeof(rs_backedge));
    memset(short_runs, 0, sizeof(short_runs));
}

typedef struct {
    uint8_t *host;
    uint32_t linear;
    uint16_t offset;
    uint8_t width;
    bool store;
} Access;

typedef struct {
    _Alignas(128) RSChain chain;
    Access data[RS_MAX_MEMORY];
    const RSBlock *block;
    const RSRegion *graph;
    const uint8_t *code;
    unsigned cpu, code_size, nmem;
    RSNative run;
    RSEdge edge;
    bool measure, stream, repair;
    uint64_t begin_time, end_time;
} Job;

// The preceding clock boundary may have split a loop in the middle.
// Finish exactly that suffix on the same private copy, using our ordinary
// lowerer. If it cannot lower the suffix or the branch exits, give up.
static const RSBlock *suffix(const RSBlock *b, unsigned offset)
{
    unsigned start = 0;
    for (unsigned i = 0; start < offset && i < b->plan.count; ++i) start += b->op[i].len;
    if (start != offset) return NULL;
    unsigned size = b->plan.size - offset;
    const uint8_t *bytes = b->original + offset;
    RSBlock *t = tails + ((b->tag + offset) & (TAILS - 1));
    RSPlan *p = &t->plan;
    if (p->native && p->generation == rs_host_generation() && p->size == size &&
        (!p->floating || p->checked == b->plan.checked) &&
        t->size == size && rs_same(t, bytes)) return t;
    rs_decode_profile(t, bytes, size, b->mode, rs_issue);
    RSCode code;
    if (t->size != size || !rs_lower_target(t, &code, false, !b->plan.checked, true) ||
        p->size != size ||
        p->loop || p->escape || p->path || p->video || p->locked || p->cursor) return NULL;
    p->native = rs_host_publish(code.words, code.bytes);
    if (!p->native) return NULL;
    p->generation = rs_host_generation();
    rs_runtime.compiled++;
    return t;
}

extern uint8_t * MEMCALL cpu_rs_mp_page(unsigned, uint32_t, int, int);

// All translations are resolved before dispatch. A miss must run in
// the serial engine to observe page faults, A/D changes and device I/O.
// Each individual access fits in one warm page, with no TLB
// replacement or dependency on another CPU's address space.
static uint8_t *borrow(const Job *j, const CPU_STAT *c, uint32_t a, unsigned w, int access)
{
    if ((a & CPU_PAGE_MASK) > CPU_PAGE_SIZE - w || a > UINT32_MAX - w) return NULL;
    if (c->paging) {
        if (CPU_ADRSMASK != UINT32_MAX) return NULL;
        return cpu_rs_mp_page(j->cpu, a, access | c->user_mode, c->page_wp);
    }
    if (a < CPU_PAGE_SIZE || a > CPU_MEMWRITEMAX - CPU_PAGE_SIZE - w) return NULL;
    return mem + a;
}

static bool overlaps(const uint8_t *p, unsigned n, const uint8_t *q, unsigned m)
{
    // Host addresses, including aliases through different CR3s.
    return (uintptr_t)p - (uintptr_t)q < m || (uintptr_t)q - (uintptr_t)p < n;
}

static void local_windows(Job *j, unsigned first)
{
    for (unsigned i = first; i < j->block->plan.nmem; ++i) {
        const Access *a = j->data + i;
        uintptr_t ptr = (uintptr_t)(scratch[j->cpu] + a->offset);
        unsigned span = j->stream ? CPU_PAGE_SIZE - a->width : 0;
        j->chain.frame.window[i - first] = rs_window(ptr - a->linear, a->linear, span);
    }
}

// Multiple linear pages may name the same physical RAM, including
// read-only and writable views of one page. Borrow each mapping with
// its own permission first, then share exactly one private image and
// charge at most one write-back. Never let the JIT see a guest pointer.
static bool stream_window(Job *j, unsigned i, const CPU_STAT *c,
                          uint32_t a, unsigned w, bool store)
{
    if ((a & CPU_PAGE_MASK) > CPU_PAGE_SIZE - w) return false;
    uint32_t page = a & ~CPU_PAGE_MASK;
    uint8_t *host = borrow(j, c, page, CPU_PAGE_SIZE,
                           store ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA);
    if (!host) return false;
    unsigned offset = i * CPU_PAGE_SIZE;
    for (unsigned k = 0; k < i; k++) {
        Access *prior = &j->data[k];
        if (prior->host == host) {
            offset = prior->offset;
            prior->store |= store;
            store = false;
            break;
        }
        if (overlaps(host, CPU_PAGE_SIZE, prior->host, CPU_PAGE_SIZE)) return false;
    }
    if (offset == i * CPU_PAGE_SIZE) memcpy(scratch[j->cpu] + offset, host, CPU_PAGE_SIZE);
    j->data[i] = (Access){host, page, offset, w, store};
    return true;
}

static bool windows(Job *j, const I386STAT *s)
{
    const RSBlock *b = j->block;
    const RSPlan *p = &b->plan;
    j->stream = p->nmem && !p->stationary;
    if (!p->nmem) return true;
    RSFrame *f = &j->chain.frame;
    for (unsigned i = 0; i < p->nmem; ++i) {
        const RSOp *o = b->op + p->memory[i];
        if (!(o->mode & RS_AS32) || o->seg >= CPU_SEGREG_NUM) return false;
        const descriptor_t *d = &s->cpu_stat.sreg[o->seg];
        bool store = rs_stores(o);
        unsigned flags = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE |
                         (store ? CPU_DESC_FLAG_WRITABLE : 0);
        if (!SEG_IS_VALID(d) || (d->flag & flags) != flags || d->u.seg.segbase) return false;
        uint32_t a = rs_frame_offset(f, o);
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        if (!w || w > 16 || (rs_xmm_aligned(o) && (a & 15))) return false;
        if (j->stream) {
            // A page guard alone cannot prove alignment on the next lap.
            if (rs_xmm_aligned(o) && !(p->aligned_steps & (1u << i))) return false;
            if (!stream_window(j, i, &s->cpu_stat, a, w, store)) return false;
            continue;
        }
        uint8_t *ptr = borrow(j, &s->cpu_stat, a, w, store ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA);
        if (!ptr) return false;

        unsigned offset = i * 16;
        if (p->promoted) {
            // The preloaded-word JIT checks the same displacements on
            // its host pointers. Preserve holes but never read them.
            if (i && (a ^ j->data[0].linear) >= CPU_PAGE_SIZE) return false;
            offset = a & CPU_PAGE_MASK;
        } else {
            // Independent addresses may use different pages. Preserve
            // exact aliases within the job. A partially overlapping
            // store needs the serial implementation's byte ordering.
            for (unsigned k = 0; k < i; ++k) {
                const Access *other = j->data + k;
                if (other->host == ptr && other->width == w) offset = other->offset;
                else if ((store || other->store) && overlaps(ptr, w, other->host, other->width))
                    return false;
            }
        }
        j->data[i] = (Access){ptr, a, offset, w, store};
        memcpy(scratch[j->cpu] + offset, ptr, w);
    }
    local_windows(j, 0);
    return true;
}

// A suffix contains exactly the trailing memory operands. Confirm the
// mapping against the *full* loop before reusing its private slots.
// Callee-visible inputs, actual addresses and the JIT's equality guards
// must also hold when the suffix returns to the start of the loop.
static bool suffix_windows(Job *j, const RSBlock *tail)
{
    const RSBlock *b = j->block;
    const RSPlan *p = &tail->plan;
    if (!p->nmem) return true;
    if (p->nmem > b->plan.nmem) return false;
    unsigned first = b->plan.nmem - p->nmem;
    for (unsigned i = 0; i < p->nmem; ++i) {
        const RSOp *o = tail->op + p->memory[i];
        const RSOp *original = b->op + b->plan.memory[first + i];
        if (memcmp(o, original, sizeof(*o))) return false;
    }
    local_windows(j, first);
    return true;
}

// Shared reads cannot observe a partial update. A store must be
// disjoint from all code (including its own) and every other CPU's
// actual operands, regardless of linear address and active CR3.
// A changing address reserves the full physical page even when the
// loop ultimately touches just one word. An invariant job can still
// use a disjoint word of an invariant neighbour's page.
static bool independent(const Job *jobs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        const Job *j = jobs + i;
        for (unsigned t = 0; t < j->nmem; ++t) {
            const Access *a = j->data + t;
            if (!a->store) continue;
            unsigned width = j->stream ? CPU_PAGE_SIZE : a->width;
            for (unsigned k = 0; k < count; ++k) {
                const Job *other = jobs + k;
                if (overlaps(a->host, width, other->code, other->code_size)) return false;
                if (i == k) continue;
                for (unsigned m = 0; m < other->nmem; ++m) {
                    const Access *d = other->data + m;
                    if (overlaps(a->host, width, d->host, other->stream ? CPU_PAGE_SIZE : d->width)) return false;
                }
            }
        }
    }
    return true;
}

// A region entry is a scheduling hint, not a pointer to a live
// address space. Require its original execution mode and revalidate
// every reachable instruction, including untaken branches.
static const RSRegionCode *candidate(const RSBlock *b, uint32_t pc)
{
    if (b->plan.path < RS_FLAT || b->plan.visits != RS_LINKED) return NULL;
    const RSRegionCode *e = rs_region_cached(b);
    if (!e || e->graph.padding || e->graph.vectors || e->graph.stack || rs_region_fp(&e->graph) ||
        (e->graph.ram && e->graph.path == RS_FLAT) ||
        pc - e->graph.low >= e->graph.span)
        return NULL;
    return e;
}

// Predict a bounded set of pages from the initial register file. A
// bad prediction can only shorten the run. Both generated code and
// the partial edges check a private tag, permission and width on each
// access. No tag grants write permission until a complete writable
// page is reserved, including aliases through a different CR3.
static bool graph_pages(Job *j, const CPU_STAT *c)
{
    const RSRegion *g = j->graph;
    if (g->path < RS_USER || (rs_flat_blocked(c) & g->ram)) return false;
    RSEdgePage *pages = private_pages[j->cpu];
    RSUserPage *bank = private_map[j->cpu];
    if (g->path == RS_USER) {
        for (unsigned i = 0; i < prior_pages[j->cpu]; ++i)
            bank[prior_page[j->cpu][i]] = (RSUserPage){0};
        prior_pages[j->cpu] = 0;
    } else memset(pages, 0, sizeof(private_pages[0]));
    unsigned read = 1u << rs_direct_bit(rs_page_key(g->path, false));
    unsigned write = 1u << rs_direct_bit(rs_page_key(g->path, true));
    uint32_t address[RS_MAX_MEMORY];
    unsigned count = 0, stores = 0;
    for (unsigned i = 1; i <= g->count; i++) {
        const RSOp *o = g->op + i;
        if (!rs_memory(o)) continue;
        uint32_t page = rs_frame_offset(&j->chain.frame, o) & ~CPU_PAGE_MASK;
        unsigned t = 0;
        while (t < count && address[t] != page) t++;
        if (t == RS_MAX_MEMORY) continue;
        if (t == count) address[count++] = page;
        if (rs_stores(o)) stores |= 1u << t;
    }
    for (unsigned i = 0; i < count; i++) {
        uint32_t page = address[i];
        // A read-modify-write must be both readable and writable
        // through the very same direct backing.
        const uint8_t *host = borrow(j, c, page, CPU_PAGE_SIZE, CPU_PAGE_READ_DATA);
        if (!host) continue;
        bool store = (stores & (1u << i)) &&
                     host == borrow(j, c, page, CPU_PAGE_SIZE, CPU_PAGE_WRITE_DATA);
        if (!stream_window(j, j->nmem, c, page, 1, store)) return false;
        Access *a = &j->data[j->nmem++];
        if (a->host != host) return false;
        if (g->path == RS_USER) {
            prior_page[j->cpu][prior_pages[j->cpu]++] = page >> 12;
            rs_user_grant(bank, page | 1 | read | (store ? write : 0), scratch[j->cpu] + a->offset);
            continue;
        }
        RSEdgePage *p = pages + ((page >> 12) & RS_TLB_MASK);
        p->tag = page | 1 | read | (store ? write : 0);
        p->host = scratch[j->cpu] + a->offset;
    }
    j->chain.ram = g->path == RS_USER ? (const void *)bank : (const void *)pages;
    j->stream = true;
    return j->nmem != 0;
}

static bool graph_input(Job *j, const CPU_STAT *c)
{
    const RSRegionCode *e = candidate(j->block, j->edge.pc);
    RSPath path = !c->paging ? RS_FLAT : c->user_mode ? RS_USER :
                  c->page_wp ? RS_SUPER_WP : RS_SUPER;
    const descriptor_t *cs = &c->sreg[CPU_CS_INDEX];
    if (!e || rs_boost.shift || e->graph.path != path || cs->u.seg.limit != UINT32_MAX ||
        c->user_mode != (cs->rpl == 3 ? CPU_PAGE_USER_MODE : 0)) return false;
    const RSRegion *g = &e->graph;
    j->code = borrow(j, c, g->low, g->span, CPU_PAGE_READ_CODE);
    if (!j->code || memcmp(j->code, e->bytes, g->span)) return false;
    j->code_size = g->span;
    j->graph = g;
    j->run = e->run;
    j->chain.ram = NULL;
    j->chain.code = NULL;
    j->stream = false;
    j->nmem = 0;
    return !g->ram || graph_pages(j, c);
}

static void inputs(Job *j)
{
    j->chain.frame.carry = j->edge.flags.low & RS_CF;
    j->chain.frame.zero_value = !(j->edge.flags.low & RS_ZF);
}

#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
static bool prepare(Job *j, unsigned cpu, const I386STAT *s, const RSBlock *b, int32_t budget,
                    bool exact)
{
    const CPU_STAT *c = &s->cpu_stat;
    if (cpu >= RS_CPUS || !b || b->padding || budget < RS_QUANTUM || !c->protected_mode || c->vm86 ||
        c->resetreq || c->hlt || c->bp || c->bp_ev || c->trap || c->nerror ||
        (s->cpu_regs.eflags.d & T_FLAG) ||
        !s->cpu_inst_default.op_32 || !s->cpu_inst_default.as_32) return false;
    const RSPlan *p = &b->plan;
    const descriptor_t *cs = &c->sreg[CPU_CS_INDEX];
    uint32_t pc = s->cpu_regs.eip.d, off = pc - b->tag;
    if (b->mode != (RS_OP32 | RS_AS32) || !p->native || p->generation != rs_host_generation() ||
        !SEG_IS_VALID(cs) || cs->u.seg.segbase || !b->size) return false;
    j->cpu = cpu;
    j->block = b;
    j->edge = (RSEdge){.pc = pc, .flags = {s->cpu_regs.eflags.b.l, c->ovflag}};
    RSFrame *f = &j->chain.frame;
    f->budget = budget;
    f->waits = 0;
    memcpy(f->r, s->cpu_regs.reg, sizeof(f->r));
    if (p->path) return graph_input(j, c);
    if (!p->loop || p->cursor || p->escape || p->video || p->locked ||
        (p->bank && p->bank != 16) || off >= p->size ||
        cs->u.seg.limit < b->tag + b->size - 1) return false;
    j->graph = NULL;
    j->code = borrow(j, c, b->tag, b->size, CPU_PAGE_READ_CODE);
    if (!j->code || !rs_same(b, j->code)) return false;
    j->code_size = b->size;
    j->nmem = p->nmem;
    j->run = p->native;
    if (p->bank) {
        uint32_t need = CPU_FEATURE_MMX | CPU_FEATURE_SSE | CPU_FEATURE_SSE2;
        if (!rs_extensions(p->extensions) || (i386cpuid.cpu_feature & need) != need ||
            !(s->cpu_sysregs.cr4 & CPU_CR4_OSFXSR) ||
            (s->cpu_sysregs.cr0 & (CPU_CR0_TS | CPU_CR0_EM))) return false;
        if (p->xmm && !rs_modern()) return false;
        if (p->transfer && (!rs_runtime.jit || !c->paging)) return false;
        if (p->floating) {
            uint32_t csr = s->cpu_sysregs.mxcsr;
            if ((!p->checked && !rs_runtime.afp) || (csr & RSF_MASKS) != RSF_MASKS) return false;
            // The suffix and the full loop accumulate into one private
            // FPSR. A rejected attempt has no architectural side effects.
            f->guest_fpcr = rs_fp_jit_control(csr, p->checked);
            f->guest_fpsr = 0;
        }
        memcpy(f->vectors, s->fpu_stat.xmm_reg, sizeof(f->vectors));
    }
    if (!windows(j, s)) return false;
    j->repair = (exact || p->conditional) && !p->bank && !rs_boost.shift;
    if (off && j->repair) {
        if (!rs_trace_edge(b, &j->chain, &j->edge, true) || f->budget < p->minimum) return false;
        j->edge.last = NULL;
    } else if (off) {
        const RSBlock *t = suffix(b, off);
        if (!t || !suffix_windows(j, t) || f->budget < t->plan.minimum) return false;
        inputs(j);
        t->plan.native(f);
        if (f->taken != RS_TAKEN || f->iterations != 1 || f->budget < p->minimum) return false;
        j->edge.flags = rs_trace_flags(t, f, j->edge.flags);
        if (t->plan.nmem) local_windows(j, 0);
        // An interrupt can split two pointer updates. The full stride
        // proves alignment only between complete iterations. Check it
        // again after executing the suffix on the worker's private copy.
        if (p->aligned_steps) {
            for (unsigned i = 0; i < p->nmem; ++i) {
                const RSOp *o = b->op + p->memory[i];
                if (rs_xmm_aligned(o) && (rs_frame_offset(f, o) & 15)) return false;
            }
        }
    }
    inputs(j);
    return true;
}

#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
static void run_job(void *context, size_t i)
{
    Job *j = (Job *)context + i;
#if defined(__APPLE__) && defined(__aarch64__)
    if (j->measure) j->begin_time = mach_absolute_time();
#endif
    if (j->graph) {
        RSChain *x = &j->chain;
        RSEdge *e = &j->edge;
        if (rs_walk_edge(j->graph, x, e, true)) {
            inputs(j);
            x->overflow = e->flags.ov;
            j->run(x);
            e->last = rs_region_finish(j->graph, x, &e->pc, &e->prev, &e->flags);
            if (e->last && (x->frame.budget >= RS_QUANTUM ||
                !rs_walk_edge(j->graph, x, e, false))) e->last = NULL;
        } else e->last = NULL;
    } else {
        RSFrame *f = &j->chain.frame;
        j->run(f);
        const RSBlock *b = j->block;
        if (j->repair && f->iterations && f->taken == RS_TAKEN &&
            f->budget > b->plan.prefix && f->budget < b->plan.minimum) {
            j->edge.flags = rs_trace_flags(b, f, j->edge.flags);
            if (!rs_trace_edge(b, &j->chain, &j->edge, false)) f->taken = RS_ESCAPE;
        }
    }
#if defined(__APPLE__) && defined(__aarch64__)
    if (j->measure) j->end_time = mach_absolute_time();
#endif
}

static bool run_jobs(Job *jobs, unsigned n, int32_t window)
{
#if defined(__APPLE__) && defined(__aarch64__)
    // A short, isolated job is cheaper to run locally. Consecutive
    // groups can reuse awake helpers without paying that wake-up cost.
    bool share = policy == SCHED_AUTO && (window >= 32 * RS_QUANTUM ||
                 (window >= 4 * RS_QUANTUM && rs_workers_ready(n)));
    if (policy == SCHED_PARALLEL || policy == SCHED_POOL || share) {
        bool measure = rs_runtime.diagnostics && rs_runtime.parallel < 64 && rs_runtime.peak < n;
        for (unsigned i = 0; i < n; ++i) jobs[i].measure = measure;
        if (policy == SCHED_PARALLEL || !rs_workers(n, jobs, run_job))
            dispatch_apply_f(n, DISPATCH_APPLY_AUTO, jobs, run_job);
        rs_runtime.parallel++;
        if (measure) {
            for (unsigned i = 0; i < n; ++i) {
                unsigned active = 0;
                for (unsigned k = 0; k < n; ++k)
                    active += jobs[k].begin_time <= jobs[i].begin_time && jobs[k].end_time > jobs[i].begin_time;
                if (active > rs_runtime.peak) rs_runtime.peak = active;
            }
        }
        return true;
    }
#endif
    for (unsigned i = 0; i < n; ++i) {
        jobs[i].measure = false;
        run_job(jobs, i);
    }
    return false;
}

static void commit(const Job *j, I386STAT *s, bool parallel)
{
    const RSBlock *b = j->block;
    const RSPlan *p = &b->plan;
    const RSOp *last = j->edge.last ? j->edge.last : &b->op[p->count - 1];
    const RSFrame *f = &j->chain.frame;
    RSFlags flags = j->edge.last ? j->edge.flags : rs_trace_flags(b, f, j->edge.flags);
    memcpy(s->cpu_regs.reg, f->r, sizeof(f->r));
    s->cpu_regs.eflags.b.l = (uint8_t)flags.low;
    s->cpu_stat.ovflag = flags.ov;
    s->cpu_regs.eip.d = j->edge.last ? j->edge.pc : b->tag;
    s->cpu_regs.prev_eip.d = j->edge.last ? j->edge.prev : b->tag + p->size - last->len;
    s->cpu_inst.op_32 = !!(last->mode & RS_OP32);
    s->cpu_inst.as_32 = !!(last->mode & RS_AS32);
    s->cpu_inst.rep_used = last->rep;
    s->cpu_inst.seg_used = !!(last->mode & RS_OVERRIDE);
    s->cpu_inst.seg_base = last->seg != RS_NO_SEG ? last->seg : s->cpu_inst_default.seg_base;
    if (p->bank) memcpy(s->fpu_stat.xmm_reg, f->vectors, sizeof(f->vectors));
    if (p->floating) {
        s->cpu_sysregs.mxcsr |= rs_fp_status(f->guest_fpsr);
        if (p->checked) rs_runtime.checked_runs++;
        else { rs_runtime.afp_runs++; rs_runtime.afp_jit++; }
    }
    for (unsigned i = 0; i < j->nmem; ++i) {
        const Access *a = j->data + i;
        if (a->store) memcpy(a->host, scratch[j->cpu] + a->offset,
                             j->stream ? CPU_PAGE_SIZE : a->width);
    }
    rs_runtime.stream_jobs += j->stream;
    if (j->graph) {
        unsigned blocks = j->chain.visits;
        rs_runtime.region_runs++;
        rs_runtime.region_blocks += blocks;
        rs_runtime.by_path[j->graph->path >= RS_USER ? 3 : 2] += blocks;
        rs_runtime.graph_jobs++;
        rs_runtime.graph_parallel += parallel;
        if (j->graph->path == RS_USER && j->nmem) {
            rs_runtime.user_graph++;
            rs_runtime.user_graph_parallel += parallel;
        }
        rs_runtime.memory_runs += !!j->nmem;
        rs_runtime.runs += blocks;
        rs_runtime.iterations += blocks;
        rs_runtime.links += blocks - 1;
        return;
    }
    rs_runtime.runs++;
    rs_runtime.iterations += f->iterations;
    rs_runtime.memory_runs += !!p->nmem;
    rs_runtime.simd_runs += !!p->bank;
}

// A loop may straddle the idle peer's interrupt boundaries. A single
// instruction must never overrun an entire period, otherwise an AP
// dispatch could disappear. Conditional laps can have different costs.
// Only the actual execution on private registers and RAM is binding.
unsigned rs_idle_job(unsigned id, unsigned ticks, unsigned room, int32_t *spent)
{
    const RSBlock *b = rs_backedge[id];
    const RSPlan *p = &b->plan;
    if (p->path || p->cursor || p->escape || p->video || p->locked ||
        (p->nmem && !p->stationary) || !p->count || p->count > b->count) return 0;
    // The scalar tail interpreter cannot execute a vector instruction.
    // Start at a full loop header. Keep MMX tags and FP exceptions on
    // the ordinary path, and require exactly one cycle cost per lap.
    if (p->bank && (p->bank != 16 || p->floating || p->conditional || CPU_EIP != b->tag))
        return 0;
    const RSOp *end = b->op + p->count - 1;
    RSRepeat hint = rs_repeat(end, p->count, p->prefix + rs_branch_cost(end));
    if (!hint.period) return 0;
    uint32_t reg = CPU_STATSAVE.cpu_regs.reg[hint.reg].d;
    uint32_t left = hint.down ? reg : hint.limit - reg;
    if (left < 4) return 0;
    uint64_t cap = (uint64_t)(left - 1) * hint.period;
    unsigned first = (unsigned)CPU_REMCLOCK;
    if (cap <= first) return 0;
    if (cap - first < room) room = (unsigned)(cap - first);
    unsigned periods = room / ticks;
    unsigned laps = 0;
    if (p->bank) {
        // End on the taken branch. The remaining charge, if any, is
        // the branch's normal debt, smaller than a single idle period.
        RSIdleSpan span = rs_idle_span(first, ticks, room, hint.period, rs_branch_cost(end), left - 1);
        periods = span.periods;
        laps = span.runs;
    }
    if (periods < 3) return 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const RSOp *o = b->op + i;
        if (o->cycles > ticks || (o->kind >= RS_JMP && rs_branch_cost(o) > ticks)) return 0;
    }

    int32_t budget = (int32_t)(first + periods * ticks);
    Job j;
    if (!prepare(&j, id, &CPU_STATSAVE, b, budget, true) || !independent(&j, 1)) return 0;
    for (unsigned i = 0; i < j.nmem; ++i) {
        const Access *a = j.data + i;
        if (a->store && ((a->linear & CPU_PAGE_MASK) == 0x457 ||
                         !rs_mp_idle_disjoint(1 - id, a->host, a->width))) return 0;
    }
    j.measure = false;
    run_job(&j, 0);
    const RSFrame *f = &j.chain.frame;
    if (!f->iterations || f->taken != RS_TAKEN) return 0;
    if (p->bank && (f->budget > 0 || f->iterations != laps ||
                    (int64_t)budget - f->budget != (int64_t)laps * hint.period)) return 0;
    // Unlike a two-worker batch there is no serial tail. Retire every
    // remaining instruction up to the deadline on the same private data.
    if (f->budget > 0) {
        if (j.edge.last || f->budget >= p->minimum) return 0;
        j.edge.flags = rs_trace_flags(b, f, j.edge.flags);
        if (!rs_trace_edge(b, &j.chain, &j.edge, false)) return 0;
    }
    if (f->budget > 0 || f->budget <= -(int32_t)ticks) return 0;
    *spent = budget - f->budget;
    commit(&j, &CPU_STATSAVE, false);
    return periods;
}

// Several processes may run the same short loop at different
// positions. Estimate its last complete iteration before making any
// copies. This is a scheduling hint only. No count, address, branch,
// clock or register value is accepted from it. Shortening to any whole
// quantum is legal and all proofs and the retry path still apply.
static int32_t horizon(const RSParticipant *active, unsigned n, int32_t window)
{
    for (unsigned i = 0; i < n; ++i) {
        const RSParticipant *a = active + i;
        const RSBlock *b = rs_backedge[a->id];
        // Avoid copying another CPU's entire working set when this
        // one has already left its loop, e.g. on an interrupt.
        RSRepeat h;
        if (b && b->plan.path) {
            const RSRegionCode *e = candidate(b, a->cpu->cpu_regs.eip.d);
            if (!e) return 0;
            h = e->graph.repeat;
        } else {
            if (!b || !b->plan.loop || !b->plan.count ||
                a->cpu->cpu_regs.eip.d - b->tag >= b->plan.size) return 0;
            const RSOp *end = &b->op[b->plan.count - 1];
            h = rs_repeat(end, b->plan.count, b->plan.prefix + rs_branch_cost(end));
        }
        if (!h.period) continue;
        uint32_t value = a->cpu->cpu_regs.reg[h.reg].d;
        uint32_t steps = h.down ? value : h.limit - value;
        if (!steps) continue; // wrapped counter or a pending fallthrough
        uint64_t span = (uint64_t)(steps - 1) * h.period;
        if (span < (unsigned)window) window = (int32_t)span & ~(RS_QUANTUM - 1);
        if (window < 4 * RS_QUANTUM) return 0;
    }
    return window;
}

// Each CPU finishes its fractional lap on the serial engine, *after*
// all workers' writes have been published. It must not be able to see
// an unreserved address or leave the loop in that time. In particular,
// a guard failure in the last quantum can hide a read of another CPU's
// data on the next page. Retry before that quantum instead.
static bool safe_tail(const Job *j)
{
    const RSFrame *f = &j->chain.frame;
    if (f->budget <= 0) return true;
    const RSBlock *b = j->block;
    if (f->budget > b->plan.prefix) return false;
    if (!j->stream) return true;
    for (unsigned i = 0; i < b->plan.nmem; ++i) {
        const RSOp *o = b->op + b->plan.memory[i];
        uint32_t a = rs_frame_offset(f, o);
        if (a - f->window[i].first > f->window[i].span) return false;
    }
    return true;
}

static inline bool eligible(unsigned n, int32_t window)
{
    return policy != SCHED_SERIAL && rs_runtime.jit && !rs_runtime.vm &&
           n >= 2 && n <= RS_CPUS && window >= 4 * RS_QUANTUM &&
           (CPU_ADRSMASK & 0xfffff) == 0xfffff;
}

// Reserve the per-CPU frames only after the cheap tests and the
// initial horizon check. A shortened retry rechecks eligibility.
static __attribute__((noinline)) int32_t attempt(RSParticipant *active, unsigned n,
                                                int32_t window, bool retry)
{
    Job jobs[RS_CPUS];
    uint32_t generation = rs_host_generation();
    unsigned shift = rs_boost.shift;
    int32_t work[RS_CPUS];
    for (unsigned i = 0; i < n; ++i) {
        const RSParticipant *p = active + i;
        if (p->ahead < 0 || p->ahead >= window) return 0;
        // All participants must use the same scale up to commit.
        const CPU_STAT *s = &p->cpu->cpu_stat;
        if (shift && !rs_boost_scalable(s->paging, s->user_mode && !s->vm86)) return 0;
        int32_t ticks = window - p->ahead;
        work[i] = shift ? (int32_t)rs_boost_work(p->id, ticks) : ticks;
        if (!prepare(&jobs[i], p->id, p->cpu, rs_backedge[p->id], work[i], false) ||
            generation != rs_host_generation()) return 0;
    }
    if (!independent(jobs, n)) {
        rs_runtime.conflicts++;
        return 0;
    }
    // A pair can repeatedly exit almost immediately (e.g. while the
    // kernel polls). Try the previously short job locally before waking
    // a worker. A stale prediction costs at most one parallel attempt.
    bool predict = n == 2 && policy == SCHED_AUTO;
    unsigned first = 0;
    bool local = false;
    if (predict) {
        for (unsigned i = 0; i < 2; ++i) {
            if (*short_slot(jobs[i].block) == (uint64_t)jobs[i].block->tag + 1) {
                first = i;
                local = true;
                break;
            }
        }
    }
    bool parallel = !local && run_jobs(jobs, n, window << shift);
    int32_t first_exit = window + 1;
    for (unsigned k = 0; k < n; ++k) {
        unsigned i = k ^ first;  // first can only be 1 for a pair.
        if (local) {
            jobs[i].measure = false;
            run_job(jobs, i);
        }
        const RSFrame *f = &jobs[i].chain.frame;
        bool complete;
        if (jobs[i].graph) complete = jobs[i].edge.last != NULL;
        else {
            if (!f->iterations) {
                if (predict) *short_slot(jobs[i].block) = (uint64_t)jobs[i].block->tag + 1;
                return 0;
            }
            int32_t tail = shift ? (int32_t)rs_boost_work(active[i].id, RS_QUANTUM) : RS_QUANTUM;
            complete = f->taken == RS_TAKEN && f->budget < tail && safe_tail(&jobs[i]);
        }
        if (predict && local && !k) *short_slot(jobs[i].block) = 0;
        if (!complete) {
            int32_t spent = shift ? active[i].ahead +
                rs_boost_ticks(active[i].id, work[i] - f->budget) : window - f->budget;
            // The retry would round down to fewer than four quanta.
            // Neither job can commit, even if the other one completes.
            if (predict && spent <= 4 * RS_QUANTUM) {
                *short_slot(jobs[i].block) = (uint64_t)jobs[i].block->tag + 1;
                return 0;
            }
            if (spent > window) spent = window;
            if (spent < first_exit) first_exit = spent;
        }
    }
    if (first_exit <= window) {
        // A job finished before the deadline. Retry once, with a common
        // boundary preceding the exit, to avoid quadratic replay of its tail.
        int32_t shorter = (first_exit - 1) & ~(RS_QUANTUM - 1);
        return retry && eligible(n, shorter) ? attempt(active, n, shorter, false) : 0;
    }
    // The last fraction of a quantum runs on the original scheduler.
    bool user = true, stream = false;
    for (unsigned i = 0; i < n; ++i) {
        I386STAT *cpu = active[i].cpu;
        if (!cpu->cpu_stat.user_mode || !cpu->cpu_stat.paging) user = false;
        stream |= jobs[i].stream;
        commit(&jobs[i], cpu, parallel);
        int32_t left = jobs[i].chain.frame.budget;
        if (rs_boost.sliced && rs_boost_scalable(cpu->cpu_stat.paging,
                cpu->cpu_stat.user_mode && !cpu->cpu_stat.vm86))
            rs_boost.eligible += work[i] - left;
        active[i].ahead = shift ? active[i].ahead + rs_boost_debit(active[i].id, work[i] - left)
                                : window - left;
    }
    // Never change the ratio between commits of the same transaction.
    if (shift) rs_boost_check();
    rs_runtime.user_batches += user;
    rs_runtime.user_parallel += user && parallel;
    rs_runtime.user_stream += user && stream;
    rs_runtime.user_stream_parallel += user && stream && parallel;
    rs_runtime.batches++;
    rs_runtime.jobs += n;
    return window;
}

int32_t rs_batch(RSParticipant *active, unsigned n, int32_t window)
{
    if (rs_boost.shift) {
        int32_t limit = (4 * RS_QUANTUM << RS_BOOST_SHIFT) >> rs_boost.shift;
        if (window > limit) window = limit;
    }
    if (!eligible(n, window)) return 0;
    if (!rs_boost.shift) {
        window = horizon(active, n, window);
        if (!window) return 0;
    }
    return attempt(active, n, window, true);
}
