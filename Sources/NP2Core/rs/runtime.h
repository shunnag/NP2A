// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_RUNTIME_H
#define NP2A_RS_RUNTIME_H
#include <stdbool.h>
#include <stdint.h>

enum { RS_AUTO, RS_PORTABLE, RS_VM_TSO, RS_VM_ARM, RS_TURBO };
typedef struct {
    unsigned mode, peak;
    uint64_t spins, barriers, delays, locked, polls;
    uint64_t idle_periods, idle_clocks, idle_bsp, idle_ap, idle_retained, halt_saved, halt_retained;
    uint64_t idle_x87[2], idle_jit[2];
    uint64_t batches, parallel, jobs, conflicts, user_batches, user_parallel, stream_jobs;
    uint64_t user_stream, user_stream_parallel, graph_jobs, graph_parallel;
    uint64_t user_graph, user_graph_parallel;
    bool jit, vm, tso, diagnostics, afp, group, deterministic;
    uint64_t regions, region_runs, region_blocks, by_path[4];
    uint64_t afp_runs, afp_jit, checked_runs, fp_retries;
    uint64_t kernel_iret, kernel_far;
    uint64_t decoded, scalar, wrapped, invalidated, control, assists, boundary, compiled, runs, iterations;
    uint64_t links, simd_runs, memory_runs, rejected, virtual_runs, virtual_errors, virtual_memory_runs;
} RSRuntime;

// Like the CPU itself, this state belongs to the serial emulation queue.
// A vCPU, unlike its VM, may never outlive the call on its owner thread.
extern RSRuntime rs_runtime;
// The cost profile belongs to all decoded blocks, including cached
// suffixes and regions. Only change it at a stopped CPU boundary.
extern bool rs_issue;
void rs_issue_select(bool enable);
void rs_clear_suffixes(void);
void rs_clear_regions(void);
void rs_start(bool deterministic);
void rs_select(unsigned mode);
void rs_frame_end(void);
void rs_turbo_begin(void);
void rs_turbo_end(uint64_t duration);
void rs_stop(void);
#endif
