// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Bridge from the PC-9821 memory map to a transient, guarded Arm frame.
#include "machine.h"
#include "region.h"
#include "runtime.h"
#include "rs_mp.h"
#include "parallel.h"
#include "workers.h"
#include "simd.h"
#include "floating.h"
#include "boost.h"
#include <pccore.h>
#include <stdio.h>
#include <stdlib.h>

RSRuntime rs_runtime;
static RSVirtual *vm;
static bool attached;

void rs_frame_end(void)
{
    if (attached) {
        rs_vm_detach(vm);
        attached = false;
    }
}

void rs_select(unsigned mode)
{
    if (mode != RS_AUTO && mode != RS_TURBO) rs_workers_stop();
    rs_boost_reset();
    rs_frame_end();
    if (vm) { rs_vm_destroy(vm); vm = NULL; }
    rs_runtime.mode = mode;
    rs_runtime.afp = mode != RS_PORTABLE && rs_fp_available();
    rs_runtime.jit = mode != RS_PORTABLE && rs_host_can_compile();
    rs_runtime.vm = rs_runtime.tso = false;
    if (rs_runtime.jit && (mode == RS_VM_TSO || mode == RS_VM_ARM)) {
        vm = rs_vm_create();
        if (vm && rs_vm_attach(vm, mode == RS_VM_TSO)) {
            rs_runtime.vm = true;
            rs_runtime.tso = rs_vm_has_tso(vm);
            rs_vm_detach(vm);
        } else {
            rs_vm_destroy(vm);
            vm = NULL;
        }
    }
}

static uint64_t frame_iterations;
void rs_turbo_begin(void)
{
    if (!rs_runtime.jit || !rs_modern()) {
        rs_boost_reset();
        return;
    }
    frame_iterations = rs_runtime.iterations;
    rs_boost.sliced = rs_mp_idle_slices();
    rs_boost_begin(rs_boost_time());
}

void rs_turbo_end(uint64_t duration)
{
    bool busy = rs_boost.sliced ? rs_boost_busy(pccore.realclock, duration) :
                                 rs_runtime.iterations - frame_iterations >= 64;
    rs_boost_finish(rs_boost_time(), duration, busy);
}

void rs_start(void)
{
    const char *mode = getenv("NP2A_RS_ENGINE");
    rs_batch_start();
    rs_runtime = (RSRuntime){.diagnostics = getenv("NP2A_RS_STATS") != NULL};
    const char *group = getenv("NP2A_RS_REGIONS");
    rs_runtime.group = !group || strcmp(group, "0");
    rs_select(mode && !strcmp(mode, "portable") ? RS_PORTABLE :
              mode && !strcmp(mode, "tso") ? RS_VM_TSO :
              mode && !strcmp(mode, "turbo") ? RS_TURBO :
              mode && !strcmp(mode, "hvf") ? RS_VM_ARM : RS_AUTO);
}

void rs_stop(void)
{
    rs_workers_stop();
    rs_frame_end();
    if (vm) { rs_vm_destroy(vm); vm = NULL; }
    if (rs_runtime.diagnostics) {
        RSRuntime s = rs_runtime;
        if (s.mode == RS_TURBO)
            fprintf(stderr, "RS boost_frames=%llu boost_high=%u boost_saved=%llu boost_limited=%llu\n",
                    rs_boost.frames, rs_boost.high, rs_boost.saved, rs_boost.limited);
        if (rs_apic_active)
            fprintf(stderr, "RS MP count=%u online=%u starts=%llu slices=%llu ipis=%llu\n",
                    rs_mp_count, rs_mp_online(), rs_mp_starts, rs_mp_slices, rs_mp_ipis);
        if (s.idle_retained) fprintf(stderr, "RS idle_retained=%llu\n", s.idle_retained);
        if (s.halt_retained) fprintf(stderr, "RS halt_retained=%llu\n", s.halt_retained);
        if (s.halt_saved) fprintf(stderr, "RS halt_saved=%llu\n", s.halt_saved);
        if (s.idle_periods || s.idle_bsp || s.idle_ap)
            fprintf(stderr, "RS idle_periods=%llu idle_clocks=%llu idle_bsp=%llu idle_ap=%llu\n",
                    s.idle_periods, s.idle_clocks, s.idle_bsp, s.idle_ap);
        if (s.idle_x87[0] || s.idle_x87[1])
            fprintf(stderr, "RS idle_fp_bsp=%llu idle_fp_ap=%llu\n", s.idle_x87[0], s.idle_x87[1]);
        if (s.idle_jit[0] || s.idle_jit[1])
            fprintf(stderr, "RS idle_jit_bsp=%llu idle_jit_ap=%llu\n", s.idle_jit[0], s.idle_jit[1]);
        if (s.barriers || s.delays)
            fprintf(stderr, "RS barriers=%llu delays=%llu\n", s.barriers, s.delays);
        if (s.checked_runs || s.fp_retries)
            fprintf(stderr, "RS checked_fp=%llu fp_retries=%llu\n", s.checked_runs, s.fp_retries);
        if (s.afp_runs) fprintf(stderr, "RS afp_runs=%llu afp_jit=%llu\n", s.afp_runs, s.afp_jit);
        if (s.regions) fprintf(stderr, "RS regions=%llu region_runs=%llu region_blocks=%llu\n",
                               s.regions, s.region_runs, s.region_blocks);
        if (s.regions) fprintf(stderr, "RS real_nodes=%llu v86_nodes=%llu flat_nodes=%llu paged_nodes=%llu\n",
                               s.by_path[0], s.by_path[1], s.by_path[2], s.by_path[3]);
        if (s.kernel_iret || s.kernel_far)
            fprintf(stderr, "RS kernel_iret=%llu kernel_far=%llu\n", s.kernel_iret, s.kernel_far);
        if (s.control) fprintf(stderr, "RS control=%llu\n", s.control);
        if (s.invalidated) fprintf(stderr, "RS invalidated=%llu\n", s.invalidated);
        if (s.wrapped) fprintf(stderr, "RS wrapped=%llu\n", s.wrapped);
        if (s.polls) fprintf(stderr, "RS polls=%llu\n", s.polls);
        if (s.spins) fprintf(stderr, "RS spins=%llu\n", s.spins);
        if (s.locked) fprintf(stderr, "RS locked=%llu\n", s.locked);
        if (s.graph_jobs)
            fprintf(stderr, "RS graph_jobs=%llu graph_parallel=%llu\n", s.graph_jobs, s.graph_parallel);
        if (s.stream_jobs)
            fprintf(stderr, "RS stream_jobs=%llu user_stream=%llu user_stream_parallel=%llu\n",
                    s.stream_jobs, s.user_stream, s.user_stream_parallel);
        if (s.batches || s.parallel || s.conflicts)
            fprintf(stderr, "RS batches=%llu parallel=%llu jobs=%llu peak=%u conflicts=%llu "
                    "user_batches=%llu user_parallel=%llu\n", s.batches, s.parallel, s.jobs, s.peak,
                    s.conflicts, s.user_batches, s.user_parallel);
        fprintf(stderr, "RS mode=%u jit=%d vm=%d tso=%d decoded=%llu scalar=%llu "
                "assist=%llu boundary=%llu compiled=%llu runs=%llu iterations=%llu "
                "memory=%llu rejected=%llu vm_runs=%llu vm_ram=%llu vm_errors=%llu simd=%llu links=%llu\n",
                s.mode, s.jit, s.vm, s.tso, s.decoded, s.scalar, s.assists, s.boundary,
                s.compiled, s.runs, s.iterations, s.memory_runs, s.rejected, s.virtual_runs,
                s.virtual_memory_runs, s.virtual_errors, s.simd_runs, s.links);
    }
    rs_runtime = (RSRuntime){0};
}

// Only regular low RAM or one proven direct page. Never probe a device
// with a read or change the TLB's A/D state. The first page is excluded
// for writes (BIOS 0457h), even if the width could safely bypass it.
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
extern uint8_t * MEMCALL memp_rs_video(uint32_t, unsigned, uint8_t **, unsigned *, unsigned *);
extern void MEMCALL memp_rs_display(unsigned);
#endif
static bool direct(RSFrame *state, unsigned i, RSPlan *plan, const RSOp *o,
                   const uint8_t *code, unsigned size)
{
    RSWindow *win = state->window + i;
    if (plan->video) state->dirty[i] = 0;
    unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
    bool write = rs_stores(o);
    uint32_t offset = rs_offset(o), linear = CPU_STAT_SREGBASE(o->seg) + offset;
    uint8_t *ptr;
    uint32_t before, after;
    uint32_t last = UINT32_MAX;
    if (CPU_STAT_PM) {
        if (!rs_segment_span(o->seg, write, offset, w, &last)) return false;
    } else if (rs_modern()) {
        uint32_t limit = CPU_STAT_SREG(o->seg).u.seg.limit;
        if (limit < w - 1 || offset > limit - (w - 1)) return false;
        last = limit - (w - 1);
    }
    uint32_t first = write ? CPU_PAGE_SIZE : 0;
    uint32_t end = CPU_MEMWRITEMAX - (CPU_STAT_PM ? CPU_PAGE_SIZE : 0);
    if ((!CPU_STAT_PM || (!CPU_STAT_PAGING && (CPU_ADRSMASK & 0xfffff) == 0xfffff)) &&
        linear >= first && linear <= end - w) {
        ptr = mem + linear;
        before = linear - first;
        after = end - w - linear;
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
    } else if (!plan->bank && !CPU_STAT_PM && linear >= 0x100000 && linear <= USE_HIMEM - w &&
               (CPU_ADRSMASK & 0x1fffff) == 0x1fffff) {
        // The upper memory helper can touch dirty bits and charge waits
        // for VRAM. In this range it only checks the live HMA mapping.
        ptr = memp_live_operand(linear, w, write, false);
        if (!ptr) return false;
        before = linear & 0x7fff;
        after = 0x8000 - w - before;
    } else if (!plan->bank && !CPU_STAT_PM && linear < 0x100000 && rs_fixed_accesses(plan)) {
        unsigned bit, wait;
        uint8_t *dirty;
        ptr = memp_rs_video(linear, w, &dirty, &bit, &wait);
        if (!ptr) return false;
        if (!plan->video) {
            // Upgrade once on observation. Keep the ordinary RAM path
            // entirely free of wait-state and dirty-map instructions.
            plan->video = true;
            plan->native = NULL;
            return false;
        }
        before = linear & 0x7fff;
        after = 0x8000 - w - before;
        state->waits += wait * (write && o->kind != RS_MOV && o->kind != RS_SET && o->kind != RS_CURSOR ? 2 : 1);
        if (write) {
            state->plane_mask = 0x01010101u * bit;
            state->dirty[i] = (uintptr_t)dirty - (uintptr_t)ptr;
        }
#endif
    } else if (CPU_STAT_PM) {
        unsigned pos = linear & CPU_PAGE_MASK;
        if (pos > CPU_PAGE_SIZE - w) return false;
        ptr = rs_page(linear, write);
        if (!ptr || (write && pos == 0x457)) return false;
        before = pos;
        after = CPU_PAGE_SIZE - w - pos;
    } else return false;

    // Physical aliases of the current code matter, even with different
    // CS, segment bases or page mappings. Guard every byte of each store.
    if (write) {
        uintptr_t pc = (uintptr_t)code, address = (uintptr_t)ptr;
        if (address >= pc) {
            if (address - pc < size) return false;
            if (before > address - pc - size) before = (unsigned)(address - pc - size);
        } else {
            if (pc - address < w) return false;
            if (after > pc - address - w) after = (unsigned)(pc - address - w);
        }
    }
    // Validate the linear address even for a proven stride. Keep the
    // ordinary page, segment and code guards. Pin to a single address
    // when a later iteration could change the alignment.
    if (rs_xmm_aligned(o) && rs_modern()) {
        if (linear & 15) return false;
        if (!(plan->aligned_steps & (1u << i))) before = after = 0;
    }
    if (before > offset) before = offset;
    if (after > last - offset) after = last - offset;
    *win = rs_window((uintptr_t)ptr - offset, offset - before, before + after);
    return true;
}

static bool run_virtual(const RSBlock *b, RSFrame *s)
{
    const RSPlan *p = &b->plan;
    if (!attached) {
        attached = rs_vm_attach(vm, rs_runtime.mode == RS_VM_TSO);
        rs_runtime.tso = rs_vm_has_tso(vm);
    }
    // Pass register values and (if needed) a private copy of ordinary
    // RAM. No host addresses cross this boundary. Failure commits nothing.
    s->lhs = s->rhs = s->carry_in = s->taken = s->iterations = 0;
    const uint32_t *words = (const uint32_t *)(const void *)p->native;
    if (attached && (p->nmem ? rs_vm_memory(vm, words, p->bytes, b, s) :
                     rs_vm_run(vm, words, p->bytes, s, offsetof(RSFrame, window)))) {
        rs_runtime.virtual_runs++;
        rs_runtime.virtual_memory_runs += !!p->nmem;
        return true;
    }
    rs_runtime.virtual_errors++;
    rs_frame_end();
    rs_vm_destroy(vm);
    vm = NULL;
    rs_runtime.vm = rs_runtime.tso = false;
    return false;
}

// Keep both translation buffers off the stack on a cache hit. With
// full LTO, inlining this slow path can add a 24 KiB stack probe to
// every dispatch, even when the fragment immediately joins a chain.
static __attribute__((noinline)) bool compile(RSBlock *b)
{
    RSCode code;
    RSPath path = rs_path();
    if (path == RS_USER && rs_modern()) {
        if (b->op[0].kind == RS_X87) return rs_x87_compile(b);
        if (b->op[0].kind == RS_MOV && b->count > 1 && b->op[1].kind == RS_X87 &&
            rs_x87_compile(b)) return true;
    }
    RSChainLevel level = path != RS_USER || !rs_modern() ? RS_CHAIN_SCALAR :
                         rs_runtime.afp ? RS_CHAIN_AFP : RS_CHAIN_XMM;
    if (!rs_lower_target(b, &code, b->plan.video, rs_runtime.afp && rs_modern(), false) ||
        (b->plan.count < 4 && !b->plan.loop)) {
        if (!rs_lower_chain_target(b, &code, path, level)) return false;
    } else if (path && !b->plan.loop && !b->plan.conditional && !b->plan.video &&
               (!b->plan.bank || level != RS_CHAIN_SCALAR) &&
               (path >= RS_FLAT ||
               (b->plan.nmem && b->op[b->plan.count - 1].kind >= RS_JMP))) {
        // Keep short subroutines linkable. A SIMD trace is often part
        // of a longer caller too, but never shorten it just to link it.
        // The alternative emitter sets plan on success, so keep a copy
        // in case the original trace covers more instructions.
        RSCode alternative;
        RSPlan trace = b->plan;
        if (rs_lower_chain_target(b, &alternative, path, level) &&
            (!trace.bank || b->plan.count >= trace.count)) {
            code.bytes = alternative.bytes;
            memcpy(code.words, alternative.words, code.bytes);
        } else b->plan = trace;
    }
    RSPlan *p = &b->plan;
    if (p->path && (!rs_runtime.group || !rs_region_node(b)))
        p->visits = RS_DECLINED;
    p->native = rs_host_publish(code.words, code.bytes);
    if (!p->native) return false;
    p->bytes = code.bytes;
    p->generation = rs_host_generation();
    rs_runtime.compiled++;
    return true;
}

// NP2kai's original packed SSE handlers do ordinary C float arithmetic.
// They ignore MXCSR and never set its sticky bits. Reuse only disposable,
// checked read-only loops on a host with the default FP environment.
// Replay arithmetic involving denormals or NaNs in the original handlers.
static bool legacy_float(const RSBlock *b)
{
#if defined(__aarch64__)
    const RSPlan *p = &b->plan;
    if (!p->checked || !p->loop) return false;
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    if (fpcr) return false;
    for (unsigned i = 0; i < p->count; ++i) {
        const RSOp *o = b->op + i;
        if (rs_stores(o)) return false;
        if (o->kind != RS_PACK) continue;
        if (o->rep || o->extra) return false;
        switch (o->cc) {
        case RSV_ALIGNED: case RSV_UNALIGNED:
        case RSF_ADD: case RSF_SUB: case RSF_MUL: case RSF_DIV:
            break;
        default:
            return false;
        }
    }
    return true;
#else
    return false;
#endif
}

// Compiled entries have no Clang type metadata at PC-8.
#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
static __attribute__((noinline)) bool run_trace(RSBlock *b, const uint8_t *code, uint32_t pc)
{
    RSPlan *p = &b->plan;
    // A memory exchange is a lock even without F0. Keep both forms
    // on this thread, outside device execution and cooperative jobs.
    if (p->locked && (!CPU_STAT_PM || CPU_STAT_VM86 || CPU_STAT_BP ||
        CPU_STAT_BP_EVENT || CPU_TRAP)) return false;
    if (p->transfer && (!rs_runtime.jit || !rs_xmm_context())) return false;
    bool legacy = p->xmm && !rs_modern();
    if (legacy && !legacy_float(b)) return false;
    if (p->floating && ((!p->checked && !rs_runtime.afp) ||
                        (SSE_MXCSR & RSF_MASKS) != RSF_MASKS)) return false;
    if (p->bank && (!rs_simd_ready(p->bank) || !rs_extensions(p->extensions))) return false;
    const RSOp *last = &b->op[p->count - 1];
    uint32_t next = (pc + p->size) & rs_sequential_mask(b->mode);
    uint32_t target = (next + last->imm) & rs_ip_mask(b->mode);
    if (last->kind >= RS_JMP && (target > CPU_STAT_CS_LIMIT ||
        (p->loop && target != pc))) return false;
    uint32_t escape = 0;
    if (p->escape) {
        const RSOp *branch = &b->op[p->escape];
        escape = (pc + p->escape_pc + branch->len + branch->imm) & rs_ip_mask(b->mode);
        if (escape > CPU_STAT_CS_LIMIT) return false;
    }
    if (pc > CPU_STAT_CS_LIMIT || CPU_STAT_CS_LIMIT - pc < p->size - 1u) return false;
    RSFrame state;
    state.waits = state.plane_mask = 0;
    state.direction = CPU_FLAG & D_FLAG ? -1 : 1;
    for (unsigned i = 0; i < p->nmem; ++i) {
        if (!direct(&state, i, p, &b->op[p->memory[i]], code, b->size)) {
            rs_runtime.rejected++;
            return false;
        }
    }
    if ((unsigned)CPU_REMCLOCK < p->minimum + state.waits) return false;
    memcpy(state.r, CPU_STATSAVE.cpu_regs.reg, sizeof(state.r));
    // Keep board waits and display timing in their original units.
    bool scalable = !p->video && !p->locked &&
                    rs_boost_scalable(CPU_STAT_PAGING, CPU_STAT_USER_MODE && !CPU_STAT_VM86);
    bool boost = rs_boost.shift && scalable;
    int32_t budget = boost ? rs_boost_budget(rs_mp_id, CPU_REMCLOCK) : CPU_REMCLOCK;
    state.budget = budget;
    if (p->bank) rs_simd_load(state.vectors, p->bank);
    if (p->floating) {
        state.guest_fpcr = rs_fp_jit_control(legacy ? RSF_MASKS : SSE_MXCSR, p->checked);
        state.guest_fpsr = 0;
    }
    RSFlags f = {CPU_FLAGL, CPU_OV};
    state.carry = f.low & RS_CF;
    state.zero_value = !(f.low & RS_ZF);
    // The HV transition is much more expensive than a function call.
    // Amortize it on long backedges. Video always runs on the host.
    if (!vm || p->video || p->bank || p->locked || !p->loop ||
        state.budget < 256 || !run_virtual(b, &state))
        p->native(&state);
    if (!state.iterations) {
        if (p->checked && (state.guest_fpsr & RSF_RETRY)) {
            // A rare late exceptional value should not cause a replay
            // of the entire remaining loop for every scalar iteration.
            b->heat = UINT8_MAX;
            rs_runtime.fp_retries++;
        }
        rs_runtime.rejected++;
        return false;
    }
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
    if (p->video && state.plane_mask) memp_rs_display(state.plane_mask & 255);
#endif
    if (p->bank) rs_simd_save(state.vectors, p->bank);
    if (p->floating) {
        if (!legacy) SSE_MXCSR |= rs_fp_status(state.guest_fpsr);
        if (p->checked) rs_runtime.checked_runs++;
        else { rs_runtime.afp_runs++; rs_runtime.afp_jit++; }
    }
    f = rs_trace_flags(b, &state, f);
    memcpy(CPU_STATSAVE.cpu_regs.reg, state.r, sizeof(state.r));
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    if (rs_boost.sliced && scalable) rs_boost.eligible += budget - state.budget;
    if (boost) {
        CPU_REMCLOCK -= rs_boost_debit(rs_mp_id, budget - state.budget);
        rs_boost_check();
    } else CPU_REMCLOCK = state.budget;
    if (p->escape && state.taken == RS_ESCAPE) {
        CPU_PREV_EIP = pc + p->escape_pc;
        CPU_EIP = escape;
        last = &b->op[p->escape];
    } else {
        CPU_PREV_EIP = pc + (p->size - last->len);
        CPU_EIP = state.taken ? target : next;
    }
    rs_set_context(last, last->kind != RS_CURSOR || last->src == RS_MEM);
    if (rs_mp_count > 1 && p->loop && !p->locked && state.taken == RS_TAKEN) rs_backedge[rs_mp_id] = b;
    rs_runtime.runs++;
    if (p->locked) rs_runtime.locked += state.iterations;
    rs_runtime.memory_runs += !!p->nmem;
    rs_runtime.simd_runs += !!p->bank;
    rs_runtime.iterations += state.iterations;
    return true;
}

// The chain owns its own frame. Select it before entering run_trace,
// which reserves a different frame and checks ordinary trace operands.
bool rs_native(RSBlock *b, const uint8_t *code, uint32_t pc)
{
    RSPlan *p = &b->plan;
    if (!p->native || p->generation != rs_host_generation()) {
        if (!compile(b)) { b->heat = UINT8_MAX; return false; }
    }
    if (CPU_REMCLOCK < p->minimum) return false;
    if (p->path) return rs_chain_execute(b, pc, code);
    return run_trace(b, code, pc);
}
