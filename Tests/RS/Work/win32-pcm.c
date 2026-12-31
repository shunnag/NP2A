/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Fixed work for Windows 2000: 16 independent signed 16-bit PCM blocks.
 * Use the same Python oracle as Linux/98. No audio device is opened. */
#include "win32-threads.h"

enum { JOBS = 16, LENGTH = 2048, TOTAL = JOBS * LENGTH * PCM_PASSES };
_Static_assert(TOTAL == 2097152 && sizeof(expected_pcm) / sizeof(*expected_pcm) == JOBS,
               "Update the Windows and host probes when changing the input");
static short pcm[8][2][LENGTH] __attribute__((aligned(4096)));
static void *gate;

typedef struct {
    void *thread, *ready;
    unsigned cpu, lane, stride, apic;
} task;

static unsigned processor_id(void)
{
    unsigned a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d) : : "memory");
    return b >> 24;
}

static int filter(short (*block)[LENGTH], unsigned job)
{
    unsigned seed = 0x9821 + job;
    for (unsigned i = 0; i < LENGTH; ++i) {
        seed = 1664525u * seed + 1013904223u;
        block[0][i] = (int)(seed >> 16) - 32768;
    }
    for (unsigned pass = 0; pass < PCM_PASSES; ++pass) {
        short *src = block[pass & 1], *dst = block[(pass + 1) & 1];
        int a = 0, b = 0;
        /* Three taps, with the x86 arithmetic shift matching Python //. */
        for (unsigned i = 0; i < LENGTH; ++i) {
            int sample = src[i];
            dst[i] = (short)((a + 2 * b + sample) >> 2);
            a = b;
            b = sample;
        }
    }
    unsigned sum = 0x9801;
    for (unsigned i = 0; i < LENGTH; ++i)
        sum = sum * 33 + (unsigned short)block[PCM_PASSES & 1][i];
    return sum == expected_pcm[job];
}

static unsigned __stdcall worker(void *arg)
{
    task *t = arg;
    if (!SetThreadAffinityMask(GetCurrentThread(), 1u << t->cpu)) fail(0x220 + t->cpu);
    t->apic = processor_id();
    if (!SetEvent(t->ready) || WaitForSingleObject(gate, 0xffffffff)) fail(0x230 + t->cpu);
    for (unsigned job = t->lane; job < JOBS; job += t->stride) {
        if (!filter(pcm[t->lane], job)) return 1 + job;
        if (processor_id() != t->apic) return 32;
    }
    mark(28, t->cpu | (t->apic << 8));
    return 0;
}

void mainCRTStartup(void)
{
    unsigned allowed = processor_masks(), n = 0;
    if (allowed > 255) fail(0x201);
    task work[8];
    for (unsigned cpu = 0; cpu < 8; ++cpu)
        if (allowed & (1u << cpu)) work[n++].cpu = cpu;
    if (!n || JOBS % n) fail(0x202);
    gate = CreateEventA(0, 1, 0, 0);
    if (!gate) fail(0x203);
    for (unsigned i = 0; i < n; ++i) {
        unsigned id;
        task *t = work + i;
        t->lane = i;
        t->stride = n;
        t->ready = CreateEventA(0, 1, 0, 0);
        if (!t->ready) fail(0x210 + i);
        t->thread = CreateThread(0, 0, worker, t, 0, &id);
        if (!t->thread || WaitForSingleObject(t->ready, 0xffffffff)) fail(0x218 + i);
    }
    write_line("FIR 16 blocks x 2048 signed samples x 64 passes\r\n");
    unsigned start = GetTickCount();
    mark(27, TOTAL);
    if (!SetEvent(gate)) fail(0x240);
    unsigned mask = 0;
    for (unsigned i = 0; i < n; ++i) {
        task *t = work + i;
        unsigned status;
        if (WaitForSingleObject(t->thread, 0xffffffff) || !GetExitCodeThread(t->thread, &status))
            fail(0x250 + i);
        if (status) fail(0x20000 + 256 * i + status);
        if (t->apic >= 8 || (mask & (1u << t->apic))) fail(0x260 + i);
        mask |= 1u << t->apic;
    }
    unsigned elapsed = GetTickCount() - start;
    mark(29, elapsed);
    for (unsigned i = 0; i < n; ++i) {
        CloseHandle(work[i].ready);
        CloseHandle(work[i].thread);
    }
    CloseHandle(gate);
    show_count("OK 16/16  APIC mask=", mask);
    show_count("  Windows ms=", elapsed);
    write_line("\r\n");
    ExitProcess(0);
}
