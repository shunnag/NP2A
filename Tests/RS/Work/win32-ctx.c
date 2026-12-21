/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Force Windows to switch two live numeric contexts on the SAME CPU.
 * This is a correctness test. Waiting for a time slice isn't a benchmark. */
#include "win32-threads.h"

API int IsProcessorFeaturePresent(unsigned);
extern unsigned check_context(unsigned *, unsigned, unsigned, const unsigned *);

/* Control/status, extended real (10 bytes plus padding), MXCSR, XMM0, XMM7.
 * Vary stack depth, precision, rounding, sign and low significand bits. */
static const unsigned state[2][13] = {
    {0x3000037f, 0x00000001, 0x80000000, 0x3fff, 0x1f80,
     0x00112233, 0x44556677, 0x8899aabb, 0xccddeeff,
     0x12345678, 0x23456789, 0x3456789a, 0x456789ab},
    {0x2800087f, 0xfffffffd, 0xbfffffff, 0xc000, 0x5f80,
     0xffeeddcc, 0xbbaa9988, 0x77665544, 0x33221100,
     0x89abcdef, 0x9abcdef0, 0xabcdef01, 0xbcdef012}
};

typedef struct {
    unsigned affinity, lane, sse, *turn;
    void *gate;
} task;

static unsigned __stdcall worker(void *arg)
{
    task *t = arg;
    if (!SetThreadAffinityMask(GetCurrentThread(), t->affinity)) return 7;
    if (WaitForSingleObject(t->gate, 0xffffffff)) return 8;
    unsigned result = check_context(t->turn, t->lane, t->sse, state[t->lane]);
    if (!result) mark(11, (t->lane << 8) | t->affinity);
    return result;
}

void mainCRTStartup(void)
{
    unsigned allowed = processor_masks();
    unsigned sse = IsProcessorFeaturePresent(6) != 0; /* PF_XMMI_INSTRUCTIONS_AVAILABLE */
    write_line(sse ? "Checking x87 + MXCSR + XMM0/7\r\n" : "Checking x87 only (Windows reports no SSE)\r\n");
    unsigned start = GetTickCount();
    for (unsigned cpu = 0; cpu < 32; ++cpu) {
        unsigned affinity = 1u << cpu;
        if (!(allowed & affinity)) continue;
        task pair[2];
        void *threads[2], *gate = CreateEventA(0, 1, 0, 0);
        if (!gate) fail(0x120);
        unsigned turn = 0;
        for (unsigned i = 0; i < 2; ++i) {
            unsigned id;
            pair[i] = (task){affinity, i, sse, &turn, gate};
            threads[i] = CreateThread(0, 0, worker, &pair[i], 0, &id);
            if (!threads[i]) fail(0x130 + i);
        }
        if (!SetEvent(gate)) fail(0x140);
        unsigned status[2];
        for (unsigned i = 0; i < 2; ++i) {
            if (WaitForSingleObject(threads[i], 0xffffffff) ||
                !GetExitCodeThread(threads[i], status + i) || !CloseHandle(threads[i])) fail(0x150 + i);
        }
        if (!CloseHandle(gate)) fail(0x160);
        if (status[0] || status[1] || turn != 18)
            fail(0x10000 + (cpu << 8) + (status[1] << 4) + status[0]);
        show_count("Windows CPU ", cpu);
        write_line("   2 threads, 8 returns each OK\r\n");
    }
    mark(12, sse);
    report("OK CPU mask ", allowed, GetTickCount() - start);
    ExitProcess(0);
}
