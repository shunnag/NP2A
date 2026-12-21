/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32.h"

typedef unsigned (__stdcall *thread_main)(void *);
API void *CreateThread(void *, unsigned, thread_main, void *, unsigned, unsigned *);
API unsigned WaitForSingleObject(void *, unsigned);
API int GetExitCodeThread(void *, unsigned *);
API int CloseHandle(void *);
extern unsigned check_rounds(const unsigned char *);
extern unsigned run_pair(const unsigned *, unsigned);

static const unsigned char table[] = {EXPECTED};
/* CW, low/high halves of register and spilled results after 400 steps.
 * For each step round x*(1025/1024), then add 1 and round. For the
 * spilled version, also round to binary64 before the next iteration. */
static const unsigned extended[] = {0x037f, 0x096f5f76, 0x407e915e, 0x096f5f75, 0x407e915e};
static const unsigned upward[]   = {0x087f, 0xa0000000, 0x407e916f, 0xa0000000, 0x407e916f};

static unsigned __stdcall worker(void *unused)
{
    (void)unused;
    return run_pair(upward, 256);
}

__declspec(noreturn) static void fail(unsigned code)
{
    report("FAIL ", code, 0);
    ExitProcess(1);
}

void mainCRTStartup(void)
{
    console = GetStdHandle((unsigned)-11);
    unsigned signature = check_rounds(table);
    if (signature != 0x52539821) fail(signature);
    write_line("12 x87 PC/RC modes OK\r\n");

    /* Exercise two different control words. Do not include scheduling
       or worker setup in the reported single-thread interval. */
    unsigned id, status;
    void *t = CreateThread(0, 0, worker, 0, 0, &id);
    if (!t) fail(0x100);
    unsigned result = run_pair(extended, 256);
    if (WaitForSingleObject(t, 0xffffffff) || !GetExitCodeThread(t, &status) ||
        !CloseHandle(t)) fail(0x200);
    if (result) fail(0x300 + result);
    if (status) fail(0x400 + status);
    write_line("2 threads with distinct x87 modes OK\r\n");

    write_line("BEGIN x87 " STR(GROUPS) " x 400 x 2 x " STR(ROUNDS) "\r\n");
    unsigned start = GetTickCount();
    for (unsigned pass = 0; pass < ROUNDS; pass++) {
        result = run_pair(extended, GROUPS);
        if (result) fail(0x500 + result);
    }
    report("OK ", signature, GetTickCount() - start);
    ExitProcess(0);
}
