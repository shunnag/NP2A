/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Host timing at two observed CPUIDs. No I/O, logging or guest writes
 * inside the measured interval. Only built in the disposable test core. */
#include <compiler.h>
#if defined(CPUCORE_IA32)
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <cpucore.h>
#include <pccore.h>
#include <rs_mp.h>

static unsigned phase, count, active_mask, process_mask, main_cpu, second_cpu, problem, groups;
static unsigned assigned, observed, apic[8];
static uint64_t start, stop;
static uint32_t first, last;

void rs_test_win32_mark(unsigned n, unsigned value)
{
    switch (n) {
    case 1:
        if (phase != 0) break;
        assigned = observed = 0;
        count = value & 255;
        active_mask = (value >> 8) & 255;
        process_mask = value >> 16;
        phase = 1;
        return;
    case 2:
        if ((phase != 1 && phase != 5) ||
            (count > 1 ? value != 2 || rs_mp_id != apic[1] : value != 0 || rs_mp_id != apic[0])) break;
        second_cpu = rs_mp_id;
        phase |= 2;
        return;
    case 3:
        if ((phase != 1 && phase != 3) || value != 1 || rs_mp_id != apic[0]) break;
        main_cpu = rs_mp_id;
        phase |= 4;
        return;
    case 4:
        if (phase != 7) break;
        groups = value;
        phase = 15;
        first = (uint32_t)CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK;
        start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
        return;
    case 5:
        stop = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
        last = (uint32_t)CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK;
        if (phase != 15 || value != 0x52539821) break;
        phase = 31;
        return;
    case 7: {  /* One completed x87 worker pinned to each Windows CPU. */
        unsigned cpu = value & 255, id = value >> 8;
        if (phase != 1 || cpu >= 8 || id >= 8 || id != rs_mp_id ||
            (assigned & (1u << cpu)) || (observed & (1u << id))) break;
        assigned |= 1u << cpu;
        observed |= 1u << id;
        apic[cpu] = id;
        return;
    }
    case 8:
        if (phase != 1 || value != observed || observed != active_mask || assigned != process_mask) break;
        phase = 63;
        return;
    case 6:
        problem = value ? value : ~0u;
        return;
    }
    problem = 0xff000000 | n;
}

#define API __attribute__((visibility("default")))
API int rs_test_win32_done(void)
{
    return problem || phase == 31 || phase == 63;
}

API int rs_test_win32_report(unsigned expected, bool all)
{
    if (problem || phase != (all ? 63 : 31) || count != expected ||
        (!all && (!groups || stop <= start)) ||
        active_mask != (1u << expected) - 1 || process_mask != active_mask) {
        fprintf(stderr, "x87 probe stopped at phase %u, Windows CPUs %u, error %08x\n",
                phase, count, problem);
        return 1;
    }
    if (all) {
        printf("SMP x87 OK processors=%u active=%x assigned=%x APIC=%x\n", count, active_mask, assigned, observed);
        phase = 0;
        return 0;
    }
    printf("OK 52539821 processors=%u active=%x process=%x threads=%u,%u groups=%u clocks32=%u host_ns=%llu\n",
           count, active_mask, process_mask, main_cpu, second_cpu, groups, (unsigned)(last - first),
           (unsigned long long)(stop - start));
    phase = 0;
    return 0;
}
#endif
