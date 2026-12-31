// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "host.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

// Use the same Arm words on the host and in the vCPU. This one-thread
// recurrence measures overhead, not inter-thread ordering (see ordering.S).
static const uint32_t loop[][9] = {
    // ldr w1,[x0,#4]; ldr w2,[x0]; add w2,w2,#1; str w2,[x0];
    // subs w1,w1,#1; b.ne -16; ret
    {0xb9400401,0xb9400002,0x11000442,0xb9000002,0x71000421,0x54ffff81,0xd65f03c0},
    // Use LDAR and STLR instead of LDR and STR.
    {0xb9400401,0x88dffc02,0x11000442,0x889ffc02,0x71000421,0x54ffff81,0xd65f03c0},
    // Insert DMB ISH after each access; b.ne -24.
    {0xb9400401,0xb9400002,0xd5033bbf,0x11000442,0xb9000002,0xd5033bbf,
     0x71000421,0x54ffff41,0xd65f03c0}
};

static int compare(const void *lhs, const void *rhs)
{
    double x = *(const double *)lhs, y = *(const double *)rhs;
    return (x > y) - (x < y);
}

static void test(RSVirtual *v, unsigned n, unsigned kind)
{
    const char *names[] = {"plain", "LDAR/STLR", "DMB ISH"};
    size_t size = (kind == 2 ? 9 : 7) * sizeof(uint32_t);
    RSNative fn = v ? NULL : rs_host_publish(loop[kind], size);
    assert(fn || v);
    enum { samples = 7 };
    unsigned reps = n == 1 && !v ? 500000 : 2000;
    double dt[samples];
    for (unsigned k = 0; k < samples; ++k) {
        uint32_t state[] = {5, n};
        uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
        for (unsigned i = 0; i < reps; ++i) {
            if (fn) fn(state);
            else assert(rs_vm_run(v, loop[kind], size, state, sizeof(state)));
        }
        dt[k] = (double)(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start) / reps;
        assert(state[0] == 5 + n * reps && state[1] == n);
    }
    qsort(dt, samples, sizeof(double), compare);
    double ns = dt[samples / 2];
    printf("%-8s %-10s %6u %10.1f ns/block  %7.3f ns/increment\n",
           !v ? "native" : rs_vm_has_tso(v) ? "HVF+TSO" : "HVF+Arm", names[kind], n, ns, ns / n);
}

// Exercise the final instruction slot and final word of the frame.
// Use TBZ, the shortest branch displacement used by the JIT. Verify
// the limit before permitting the host or the VM to copy any bytes.
static void full_size(RSVirtual *v)
{
    enum { capacity = RS_HOST_MAX_CODE / 4, last = RS_HOST_MAX_FRAME / 4 - 1 };
    _Static_assert(RS_VM_MAX_CODE <= RS_HOST_MAX_CODE && capacity <= 8192 && last < 4096,
                   "text, TBZ and STR immediate ranges");
    uint32_t text[capacity + 1] = {0}, state[last + 1] = {0};
    unsigned limit = v ? RS_VM_MAX_CODE : RS_HOST_MAX_CODE;
    unsigned count = limit / 4;
    text[0] = 0x52800541;                       // mov w1,#42
    text[1] = 0x36000001 | ((count - 3) << 5);  // tbz w1,#0,store
    text[count - 2] = 0xb9000001 | (last << 10);
    text[count - 1] = 0xd65f03c0;
    if (v) {
        assert(!rs_vm_run(v, text, limit + 4, state, sizeof(state)));
        assert(rs_vm_run(v, text, limit, state, sizeof(state)));
    } else {
        assert(!rs_host_publish(text, limit + 4));
        RSNative fn = rs_host_publish(text, limit);
        assert(fn);
        fn(state);
    }
    for (unsigned i = 0; i < last; ++i) assert(!state[i]);
    assert(state[last] == 42);
}

static void suite(RSVirtual *v)
{
    full_size(v);
    test(v, 1, 0);
    for (unsigned k = 0; k < 3; ++k) test(v, 4096, k);
}

int main(int argc, char **argv)
{
    bool require_vm = false, require_tso = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--require-vm")) require_vm = true;
        else if (!strcmp(argv[i], "--require-tso")) require_vm = require_tso = true;
        else { fprintf(stderr, "usage: %s [--require-vm|--require-tso]\n", argv[0]); return 2; }
    }
    if (rs_host_can_compile()) suite(NULL);
    else puts("MAP_JIT unavailable");
    RSVirtual *v = rs_vm_create();
    if (!v) { puts("HVF unavailable"); return require_vm ? 1 : 0; }
    bool tso = false;
    for (int i = 0; i < 2; ++i) {
        if (!rs_vm_attach(v, i)) {
            puts("vCPU unavailable");
            rs_vm_destroy(v);
            return require_vm ? 1 : 0;
        }
        tso = rs_vm_has_tso(v);
        if (!i) assert(!tso);
#ifdef NP2A_RS_NO_TSO
        assert(!tso);
#endif
        if (i && !tso) puts("HVF TSO unavailable. Keeping Arm ordering.");
        suite(v);
        uint32_t state = 42;
        const uint32_t abort[] = {0xb900001f, 0xd4000022}; // str wzr,[x0]; hvc #1
        assert(!rs_vm_run(v, abort, sizeof(abort), &state, sizeof(state)) && state == 42);
        assert(!rs_vm_run(v, loop[0], 5, &state, sizeof(state)) && state == 42);
        assert(!rs_vm_run(v, loop[0], sizeof(loop[0]), &state, RS_HOST_MAX_FRAME + 1));
        rs_vm_detach(v);
    }
    rs_vm_destroy(v);
    return require_tso && !tso ? 1 : 0;
}
