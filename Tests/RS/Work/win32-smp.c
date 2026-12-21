/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Check every Windows CPU in the process mask on an RS guest. */
#include "win32-threads.h"

API void *CreateEventA(void *, int, int, const char *);
API int SetEvent(void *);

/* Twelve (CW, register result, spilled result) rows, generated with
 * integer arithmetic. Each result occupies two little-endian words. */
static const unsigned answers[] = {EXPECTED};
_Static_assert(sizeof(answers) == 12 * 5 * 4, "rounding table");
static void *gate;

typedef struct {
    unsigned cpu, id;
    void *thread;
} task;

static unsigned apic_id(void)
{
    unsigned a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d) : : "memory");
    return b >> 24;
}

static unsigned __stdcall worker(void *arg)
{
    task *t = arg;
    if (!SetThreadAffinityMask(GetCurrentThread(), 1u << t->cpu)) return 1;
    if (WaitForSingleObject(gate, 0xffffffff)) return 2;
    t->id = apic_id();
    for (unsigned pass = 0; pass < 12; ++pass) {
        /* Different rounding modes on neighbouring processors. */
        unsigned mode = (pass + t->cpu) % 12;
        unsigned error = run_pair(answers + 5 * mode, GROUPS);
        if (error) return 16 + 4 * mode + error;
        if (apic_id() != t->id) return 3;
    }
    mark(7, t->cpu | (t->id << 8));
    return 0;
}

void mainCRTStartup(void)
{
    unsigned allowed = processor_masks();
    if (allowed > 255) fail(0x111);
    task work[8];
    unsigned n = 0;
    gate = CreateEventA(0, 1, 0, 0);
    if (!gate) fail(0x120);
    for (unsigned cpu = 0; cpu < 8; ++cpu) {
        if (!(allowed & (1u << cpu))) continue;
        unsigned id;
        task *t = &work[n++];
        t->cpu = cpu;
        t->thread = CreateThread(0, 0, worker, t, 0, &id);
        if (!t->thread) fail(0x130 + cpu);
    }
    write_line("Running 12 x87 PC/RC modes on each available CPU\r\n");
    unsigned start = GetTickCount();
    if (!SetEvent(gate)) fail(0x140);
    unsigned seen = 0;
    for (unsigned i = 0; i < n; i++) {
        task *t = &work[i];
        unsigned status;
        if (WaitForSingleObject(t->thread, 0xffffffff) ||
            !GetExitCodeThread(t->thread, &status) || !CloseHandle(t->thread)) fail(0x150 + i);
        if (status) fail(0x10000 + 256 * t->cpu + status);
        if (t->id >= 8 || (seen & (1u << t->id))) fail(0x160 + i);
        seen |= 1u << t->id;
        show_count("Windows CPU ", t->cpu);
        show_count("   APIC ID ", t->id);
        write_line("   register + memory OK\r\n");
    }
    if (!CloseHandle(gate)) fail(0x170);
    show_count("Distinct RS CPUs tested=", n);
    write_line("\r\n");
    mark(8, seen);
    report("OK APIC mask ", seen, GetTickCount() - start);
    ExitProcess(0);
}
