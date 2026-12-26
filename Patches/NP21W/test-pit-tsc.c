/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Model one PC-9821 dispatch, without a guest image or Windows host APIs. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define USE_TSC 1
typedef unsigned UINT, NEVENTID, NEVENTCB, NEVENTPOSITION;
typedef uint64_t UINT64;
typedef uint32_t UINT32;
typedef int64_t SINT64;
typedef int32_t SINT32;
typedef struct { SINT32 clock; NEVENTCB proc; UINT flag; } Event, *NEVENTITEM;
static struct { Event item[2]; UINT level[2], readyevents; } g_nevent;
static struct { UINT maxmultiple, multiple; } pccore;
static struct { int consttsc; } np2cfg;
static UINT64 CPU_MSR_TSC;
static UINT32 CPU_EDX, CPU_EAX;
static SINT32 CPU_BASECLOCK, CPU_REMCLOCK;
static void CPU_SHUT(void) { CPU_MSR_TSC = 0; }
static void nevent_reset(NEVENTID id) { assert(id == 1 && g_nevent.readyevents == 1); }
#include "dispatch.inc"

static UINT64 sample(void) {
    RDTSC();
    return ((UINT64)CPU_EDX << 32) | CPU_EAX;
}

static void shorten(SINT32 duration, SINT32 elapsed, SINT32 next) {
    CPU_BASECLOCK = CPU_REMCLOCK = duration;
    g_nevent.readyevents = 1;
    g_nevent.level[0] = 0;
    g_nevent.item[0].clock = duration;
    enter();
    CPU_REMCLOCK -= elapsed;
    nevent_set(1, next, 0, 1);
    assert(CPU_BASECLOCK == elapsed + next && CPU_REMCLOCK == next);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    np2cfg.consttsc = atoi(argv[1]);
    pccore.multiple = pccore.maxmultiple = 1;
    shorten(4096, 96, 16);
    UINT64 a = sample();
    CPU_REMCLOCK = 0;
    leave();
    CPU_BASECLOCK = CPU_REMCLOCK = 128;
    enter();
    CPU_REMCLOCK -= 16;
    UINT64 b = sample();
    CPU_REMCLOCK = 0;
    leave();
    assert(a == (FIXED ? 96 : 4080) && b == 128);
    printf("%s CONSTTSC=%d deadline %llu -> %llu", FIXED ? "after" : "before",
           np2cfg.consttsc, (unsigned long long)a, (unsigned long long)b);
    CPU_BASECLOCK = CPU_REMCLOCK = 64;
    enter();
    reset();
    CPU_REMCLOCK = 0;
    leave();
    assert(CPU_MSR_TSC == (FIXED ? 64 : 0));
    printf(", reset %llu", (unsigned long long)CPU_MSR_TSC);
    if (FIXED) {
        /* The latches and both RDTSC modes must agree with elapsed guest
         * time even when a 32-bit pre-division product would overflow. */
        assert(sample() == 64);
        UINT64 expected = 64;
        for (UINT i = 1; i <= 8192; ++i) {
            SINT32 first = (SINT32)(i * 137 % 100000);
            SINT32 delay = 1 + (SINT32)(i % 8191);
            pccore.multiple = 1 + i % 1000;
            UINT ratio = 1 + i % 4;
            pccore.maxmultiple = ratio * pccore.multiple;
            UINT rate = np2cfg.consttsc ? ratio : 1;
            shorten(16000000, first, delay);
            assert(sample() == expected + first * rate);
            CPU_REMCLOCK = 0;
            expected += (first + delay) * rate;
            assert(sample() == expected);
            leave();
            assert(sample() == expected);
            CPU_REMCLOCK = -1;
            assert(sample() == expected);
        }
        printf(", 8192 shortened dispatches OK");
        /* A nonintegral target ratio rounds each deadline separately.
         * Check every tick up to the shortened deadline. */
        UINT64 last_raw = CPU_MSR_TSC;
        for (UINT i = 1; i <= 4096; ++i) {
            const UINT m = i % 599 + 2, max = m + m / 2 + (i & 1);
            const UINT first = i * 109 % 5000, delay = 3 + i % 55;
            pccore.multiple = m;
            pccore.maxmultiple = max;
            shorten(12000000, first, delay);
            UINT64 end = last_raw + (UINT64)(first + delay) * max / m;
            for (UINT rem = delay; ; --rem) {
                CPU_REMCLOCK = (SINT32)rem;
                UINT64 now = end - (UINT64)rem * max / m;
                expected += np2cfg.consttsc ? now - last_raw : (now - last_raw) * m / max;
                assert(sample() == expected);
                last_raw = now;
                if (!rem) break;
            }
            leave();
            assert(CPU_MSR_TSC == end);
        }
        printf(", 4096 fractional dispatches OK");
    }
    puts("");
    return 0;
}
