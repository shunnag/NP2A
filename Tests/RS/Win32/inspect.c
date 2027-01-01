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
#include <runtime.h>

static unsigned phase, count, active_mask, process_mask, main_cpu, second_cpu, problem, groups;
static unsigned assigned, observed, version, apic[8], resumed[2], xmm, signature;
uint64_t rs_test_win32_batched;
static uint64_t start, stop, process_start, process_stop, slices, batched, ipis;
static uint64_t user_batches, user_parallel;
static uint32_t clocks;
static int observe_halt, recording;
static uint64_t halts[RS_CPUS];
static unsigned width, height, depth, pcm, midi, guest_ms;
static unsigned pcm_close_ms;
static struct {
    uint64_t host, process;
    uint32_t clocks;
} desktop[3];
static unsigned data_unit;
static uint64_t data_bytes[2];

__attribute__((visibility("default"))) void rs_test_win32_disk(unsigned unit)
{
    data_unit = unit;
}

/* Only included in the disposable dual-disk timing build. Count successful
 * operations on the selected device, not background writes to the system. */
void rs_test_win32_io(unsigned unit, unsigned write, unsigned size)
{
    if (unit == data_unit && phase == (write ? 22 : 24)) data_bytes[write] += size;
}

/* The HLT handler is instrumented only in the optional observation build.
 * Keep interrupts and the guest clock unchanged, including during idle. */
void rs_test_win32_halt(void)
{
    if (recording) ++halts[rs_mp_id];
}

static void report_halts(const char *label, unsigned frames)
{
    printf("HLT %s", label);
    if (frames) printf(" frames=%u", frames);
    for (unsigned i = 0; i < rs_mp_count; ++i)
        printf("%s%llu", i ? "," : " counts=", (unsigned long long)halts[i]);
    putchar('\n');
}

/* Sample the board only outside the timed interval. rs_mp_slices counts
 * additional CPU dispatches, not guest thread switches or host threads. */
static void begin_interval(void)
{
    clocks = (uint32_t)CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK;
    slices = rs_mp_slices;
    batched = rs_test_win32_batched;
    ipis = rs_mp_ipis;
    if (observe_halt) {
        for (unsigned i = 0; i < RS_CPUS; ++i) halts[i] = 0;
        recording = 1;
    }
    /* Bracket the wall timer so that reading process usage cannot
     * extend the original wall interval. Include all worker threads. */
    process_start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
}

static void end_interval(void)
{
    stop = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    process_stop = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    recording = 0;
    clocks = (uint32_t)CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK - clocks;
    slices = rs_mp_slices - slices;
    batched = rs_test_win32_batched - batched;
    ipis = rs_mp_ipis - ipis;
}

void rs_test_win32_mark(unsigned n, unsigned value)
{
    switch (n) {
    case 1:
        if (phase != 0) break;
        assigned = observed = version = groups = 0;
        resumed[0] = resumed[1] = 0;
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
        begin_interval();
        return;
    case 5:
        end_interval();
        if (phase != 15 || value != 0x52539821) break;
        phase = 31;
        return;
    case 10: /* Release the worker gate, with no console output until all threads finish. */
        if (phase != 1 || !version) break;
        groups = value;
        phase = 9;
        begin_interval();
        return;
    case 7: case 28: {  /* One completed x87 or FIR worker per Windows CPU. */
        unsigned cpu = value & 255, id = value >> 8;
        if (phase != (n == 7 ? 9 : 27) || cpu >= 8 || id >= 8 || id != rs_mp_id ||
            (assigned & (1u << cpu)) || (observed & (1u << id))) break;
        assigned |= 1u << cpu;
        observed |= 1u << id;
        apic[cpu] = id;
        return;
    }
    case 8:
        end_interval();
        if (phase != 9 || value != observed || observed != active_mask || assigned != process_mask) break;
        phase = 63;
        return;
    case 9:
        if (phase != 1 || version || (value & 0xffff) != 2195) break;
        version = value;
        return;
    case 11: { /* Each lane returned eight times on the chosen processor. */
        unsigned bit = value & 255, lane = value >> 8;
        if ((phase != 1 && phase != 17) || lane > 1 || !(bit & active_mask) ||
            (bit & (bit - 1)) || (resumed[lane] & bit) || rs_mp_id != apic[__builtin_ctz(bit)]) break;
        resumed[lane] |= bit;
        phase = 17;
        return;
    }
    case 12:
        if (phase != 17 || value > 1 || resumed[0] != active_mask || resumed[1] != active_mask) break;
        xmm = value;
        phase = 127;
        return;
    case 16:
        if (phase != 1) break;
        width = value & 0xffff;
        height = value >> 16;
        phase = 116;
        return;
    case 17:
        if (phase != 116) break;
        depth = value & 255;
        pcm = (value >> 8) & 255;
        midi = value >> 16;
        phase = 117;
        return;
    case 19:
        if (phase != 117 || !pcm) break;
        pcm_close_ms = value;
        phase = 118;
        return;
    case 18:
        if (phase != (pcm ? 118u : 117u) || value) break;
        phase = 18;
        return;
    case 20: case 22: case 24:
        if (phase != (n == 20 ? 1 : n - 1) || value != (n == 20 ? 256 : 64)) break;
        phase = n;
        begin_interval();
        return;
    case 21: case 23: case 25: {
        if (phase != n - 1 || value != (n == 21 ? 256 : 64)) break;
        end_interval();
        unsigned i = (n - 21) / 2;
        desktop[i].host = stop - start;
        desktop[i].process = process_stop - process_start;
        desktop[i].clocks = clocks;
        phase = n;
        return;
    }
    case 26:
        if (phase != 25 || value) break;
        phase = 26;
        return;
    case 27:
        if (phase != 1 || value != 2097152) break;
        phase = 27;
        user_batches = rs_runtime.user_batches;
        user_parallel = rs_runtime.user_parallel;
        begin_interval();
        return;
    case 29:
        if (phase != 27 || observed != active_mask || assigned != process_mask) break;
        end_interval();
        user_batches = rs_runtime.user_batches - user_batches;
        user_parallel = rs_runtime.user_parallel - user_parallel;
        guest_ms = value;
        phase = 29;
        return;
    case 30:
        if (phase != 1 || value != 512) break;
        groups = value;
        phase = 30;
        begin_interval();
        return;
    case 32:
        if (phase != 30) break;
        end_interval();
        signature = value;
        phase = 32;
        return;
    case 33:
        if (phase != 1 || value != depth || (depth != 16 && depth != 24 && depth != 32)) break;
        phase = 33;
        return;
    case 34:
        if (phase != 33 || value != groups + 1 || value > 9) break;
        groups = value;
        return;
    case 35:
        if (phase != 33 || groups != 9 || value != 237 * 143 * groups) break;
        phase = 35;
        return;
    case 36: case 41: case 46: case 51:
        if (phase != 1 || value != depth ||
            (depth != 32 && (n != 36 || (depth != 16 && depth != 24)))) break;
        phase = n;
        return;
    case 37: case 42: case 47: case 52:
        if (phase != n - 1 || value != groups + 1 || value > (n == 37 ? 6u : 7u)) break;
        groups = value;
        return;
    case 38: case 43: case 48: case 53:
        if (phase != n - 2 || groups != (n == 38 ? 6u : 7u) || value != (n == 38 ? 512u : 128u)) break;
        phase = n;
        begin_interval();
        return;
    case 39: case 44: case 49: case 54:
        if (phase != n - 1 || value != (n == 39 ? 512u : 128u)) break;
        end_interval();
        phase = n;
        return;
    case 40: case 45: case 50: case 55:
        if (phase != n - 1) break;
        phase = n;
        signature = value;
        return;
    case 6:
        problem = value ? value : ~0u;
        return;
    }
    problem = 0xff000000 | n;
}

#define API __attribute__((visibility("default")))
API void rs_test_win32_idle(unsigned frames)
{
    if (!frames) {
        observe_halt = 1;
        begin_interval();
    } else {
        end_interval();
        report_halts("idle", frames);
        printf("Idle frames=%u host_ns=%llu process_ns=%llu\n", frames,
               (unsigned long long)(stop - start), (unsigned long long)(process_stop - process_start));
    }
}

static int graphics_done(void)
{
    return phase == 40 || phase == 45 || phase == 50 || phase == 55;
}

API int rs_test_win32_done(void)
{
    return problem || phase == 31 || phase == 63 || phase == 127 ||
           phase == 18 || phase == 26 || phase == 29 || phase == 32 ||
           phase == 35 || graphics_done();
}

API int rs_test_win32_display(unsigned expected, unsigned w, unsigned h, unsigned peak)
{
    if (problem || phase != 18 || count != expected || active_mask != (1u << expected) - 1 ||
        active_mask != process_mask || !depth || !width || !height || width != w || height != h) {
        fprintf(stderr, "RSINFO phase=%u error=%x Windows=%ux%u Mac=%ux%u\n",
                phase, problem, width, height, w, h);
        return 1;
    }
    printf("RSINFO OK processors=%u active=%x display=%ux%ux%u pcm=%u midi=%u peak=%u\n",
           count, active_mask, width, height, depth, pcm, midi, peak);
    if (pcm) printf("RSINFO waveOut unprepare and close guest_ms=%u\n", pcm_close_ms);
    phase = 0;
    return 0;
}

API int rs_test_win32_report(unsigned expected, unsigned probe)
{
    static const unsigned complete[] = {31, 63, 127, 18, 26, 29, 32, 32, 32, 35, 40, 45, 50, 55};
    static const unsigned sums[] = {0xa88e1fe1, 0xc3727fe0, 0x6a701b08};
    static const char *const loops[] = {"RSINT", "RSRAM", "RSJUMP"};
    if (problem || probe >= sizeof(complete) / sizeof(*complete) || probe == 3 ||
        phase != complete[probe] || count != expected ||
        ((phase == 31 || phase == 63) && groups != 512) ||
        (phase == 32 && signature != sums[probe - 6]) ||
        ((phase == 31 || phase == 63 || phase == 29 || phase == 32 || graphics_done()) &&
                         (!start || stop <= start ||
                          !process_start || process_stop <= process_start)) ||
        active_mask != (1u << expected) - 1 || process_mask != active_mask) {
        fprintf(stderr, "Win32 probe stopped at phase %u, Windows CPUs %u, error %08x\n",
                phase, count, problem);
        return 1;
    }
    if (graphics_done()) {
        printf("%s depth=%u pixels=%u checksum=%08x clocks32=%u host_ns=%llu process_ns=%llu\n",
               phase == 40 ? "RSTEXT OK lines=512" : phase == 45 ? "RSFX OK calls=128" :
               phase == 50 ? "RSSCALE OK calls=128" : "RSCOPY OK calls=128",
               depth, 237 * 143 * (groups + 1), signature, clocks,
               (unsigned long long)(stop - start), (unsigned long long)(process_stop - process_start));
        phase = 0;
        return 0;
    }
    if (phase == 35) {
        printf("RSGDI OK depth=%u stages=%u pixels=%u\n", depth, groups, 237 * 143 * groups);
        phase = 0;
        return 0;
    }
    if (phase == 26) {
        if (data_unit) {
            if (data_bytes[0] < 2097152 || data_bytes[1] < 2097152) {
                fprintf(stderr, "Insufficient I/O on unit %x. Check --data-drive and guest driver.\n", data_unit);
                return 1;
            }
            printf("Data OK unit=%x written=%llu read=%llu\n", data_unit,
                   (unsigned long long)data_bytes[1], (unsigned long long)data_bytes[0]);
            data_bytes[0] = data_bytes[1] = 0;
        }
        static const char *const names[] = {"GDI", "Write", "Read"};
        for (unsigned i = 0; i < 3; ++i) {
            printf("%s OK units=%u clocks32=%u host_ns=%llu process_ns=%llu\n",
                   names[i], i ? 64 : 256, desktop[i].clocks,
                   (unsigned long long)desktop[i].host, (unsigned long long)desktop[i].process);
        }
        phase = 0;
        return 0;
    }
    if (phase == 127) {
        printf("Context OK processors=%u threads=2 returns=8 masks=%x,%x x87=1 SSE=%u\n",
               count, resumed[0], resumed[1], xmm);
        phase = 0;
        return 0;
    }
    const char *name = phase == 29 ? "RSPCM" : phase == 63 ? "RSSMP" : "RSX87";
    if (phase == 32) {
        name = loops[probe - 6];
        printf("%s OK %08x processors=%u active=%x groups=%u ", name, signature, count, active_mask, groups);
    } else if (phase == 29) {
        printf("FIR scheduling user_batches=%llu user_parallel=%llu\n",
               (unsigned long long)user_batches, (unsigned long long)user_parallel);
        printf("FIR OK processors=%u active=%x assigned=%x APIC=%x samples=2097152 guest_ms=%u ",
               count, active_mask, assigned, observed, guest_ms);
    } else if (phase == 63) {
        printf("Windows 2000 build %u SP%u\n", version & 0xffff, version >> 16);
        printf("SMP x87 OK processors=%u active=%x assigned=%x APIC=%x groups=%u ",
               count, active_mask, assigned, observed, groups);
    } else {
        printf("OK 52539821 processors=%u active=%x process=%x threads=%u,%u groups=%u ",
               count, active_mask, process_mask, main_cpu, second_cpu, groups);
    }
    printf("clocks32=%u ap_slices=%llu ap_batched=%llu ipis=%llu "
           "host_ns=%llu process_ns=%llu\n", (unsigned)clocks,
           (unsigned long long)slices, (unsigned long long)batched,
           (unsigned long long)ipis, (unsigned long long)(stop - start),
           (unsigned long long)(process_stop - process_start));
    if (observe_halt) report_halts(name, 0);
    phase = 0;
    return 0;
}
#endif
