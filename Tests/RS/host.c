// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "host.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

// The very same Arm words run on the host and in the vCPU. Increment
// memory n times to include real loads and stores in the measured loop.
static const uint32_t loop[] = {
    0xb9400401,  // ldr w1,[x0,#4]
    0xb9400002,  // ldr w2,[x0]
    0x11000442,  // add w2,w2,#1
    0xb9000002,  // str w2,[x0]
    0x71000421,  // subs w1,w1,#1
    0x54ffff81,  // b.ne -16
    0xd65f03c0   // ret
};

static void test(RSVirtual *v, unsigned n)
{
    RSNative fn = v ? NULL : rs_host_publish(loop, sizeof(loop));
    assert(fn || v);
    unsigned reps = 2000;
    uint32_t state[] = { 5, n };
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    for (unsigned i = 0; i < reps; ++i) {
        if (fn) fn(state);
        else assert(rs_vm_run(v, loop, sizeof(loop), state, sizeof(state)));
    }
    double dt = (double)(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start) / reps;
    assert(state[0] == 5 + n * reps && state[1] == n);
    printf("%-10s %6u %10.1f ns/block  %6.3f ns/increment\n",
           !v ? "native" : rs_vm_has_tso(v) ? "HVF+TSO" : "HVF+Arm", n, dt, dt / n);
}

int main(int argc, char **argv)
{
    if (rs_host_can_compile()) {
        test(NULL, 1);
        test(NULL, 4096);
    } else puts("MAP_JIT unavailable");
    RSVirtual *v = rs_vm_create();
    if (!v) { puts("HVF unavailable"); return argc > 1 ? 1 : 0; }
    for (int i = 0; i < 2; ++i) {
        assert(rs_vm_attach(v, i));
        if (i && !rs_vm_has_tso(v)) puts("HVF TSO unavailable. Keeping Arm ordering.");
        test(v, 1);
        test(v, 4096);
        // A failed call cannot commit registers.
        uint32_t state = 42;
        const uint32_t abort[] = {0xb900001f, 0xd4000022}; // str wzr,[x0]; hvc #1
        assert(!rs_vm_run(v, abort, sizeof(abort), &state, sizeof(state)) && state == 42);
        rs_vm_detach(v);
    }
    rs_vm_destroy(v);
    return 0;
}
