/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-threads.h"

extern unsigned check_rounds(const unsigned char *);

static const unsigned char table[] = {EXPECTED};
/* CW, low/high halves of register and spilled results after 400 steps.
 * For each step round x*(1025/1024), then add 1 and round. For the
 * spilled version, also round to binary64 before the next iteration. */
static const unsigned extended[] = {0x037f, 0x096f5f76, 0x407e915e, 0x096f5f75, 0x407e915e};
static const unsigned upward[]   = {0x087f, 0xa0000000, 0x407e916f, 0xa0000000, 0x407e916f};

static unsigned __stdcall worker(void *arg)
{
    const unsigned affinity = *(const unsigned *)arg;
    if (affinity && !SetThreadAffinityMask(GetCurrentThread(), affinity)) return 0x80;
    mark(2, affinity);
    return run_pair(upward, 256);
}

void mainCRTStartup(void)
{
    unsigned allowed = processor_masks();
    unsigned signature = check_rounds(table);
    if (signature != 0x52539821) fail(signature);
    write_line("12 x87 PC/RC modes OK\r\n");

    /* Exercise two different control words. Do not include scheduling
       or worker setup in the reported single-thread interval. */
    unsigned id, status;
    unsigned first = allowed & -allowed;
    unsigned rest = allowed ^ first, second = rest & -rest;
    void *t = CreateThread(0, 0, worker, &second, 0, &id);
    if (!t) fail(0x100);
    unsigned saved = second ? SetThreadAffinityMask(GetCurrentThread(), first) : 0;
    if (second && !saved) fail(0x120);
    mark(3, first);
    unsigned result = run_pair(extended, 256);
    if (second && !SetThreadAffinityMask(GetCurrentThread(), saved)) fail(0x121);
    if (WaitForSingleObject(t, 0xffffffff) || !GetExitCodeThread(t, &status) ||
        !CloseHandle(t)) fail(0x200);
    if (result) fail(0x300 + result);
    if (status) fail(0x400 + status);
    write_line(second ? "2 threads on separate CPUs with distinct x87 modes OK\r\n"
                      : "2 threads on one CPU with distinct x87 modes OK\r\n");

    write_line("BEGIN x87 " STR(GROUPS) " x 400 x 2 x " STR(ROUNDS) "\r\n");
    unsigned start = GetTickCount();
    mark(4, GROUPS);
    for (unsigned pass = 0; pass < ROUNDS; pass++) {
        result = run_pair(extended, GROUPS);
        if (result) fail(0x500 + result);
    }
    mark(5, signature);
    report("OK ", signature, GetTickCount() - start);
    ExitProcess(0);
}
