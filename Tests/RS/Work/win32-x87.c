/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32.h"

typedef unsigned (__stdcall *thread_main)(void *);
API void *CreateThread(void *, unsigned, thread_main, void *, unsigned, unsigned *);
API unsigned WaitForSingleObject(void *, unsigned);
API int GetExitCodeThread(void *, unsigned *);
API int CloseHandle(void *);
API void *GetCurrentProcess(void);
API void *GetCurrentThread(void);
/* SYSTEM_INFO on 32-bit NT. */
typedef struct {
    unsigned architecture, page_size;
    void *user_low, *user_high;
    unsigned active, processors, cpu_type, granularity;
    unsigned short level, revision;
} system_info;
_Static_assert(sizeof(system_info) == 36, "32-bit Win32 SYSTEM_INFO");
API void GetSystemInfo(system_info *);
API int GetProcessAffinityMask(void *, unsigned *, unsigned *);
API unsigned SetThreadAffinityMask(void *, unsigned);
extern unsigned check_rounds(const unsigned char *);
extern unsigned run_pair(const unsigned *, unsigned);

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
    return run_pair(upward, 256);
}

__declspec(noreturn) static void fail(unsigned code)
{
    report("FAIL ", code, 0);
    ExitProcess(1);
}

static void show_count(const char *label, unsigned value)
{
    char digits[11];
    unsigned n = sizeof(digits) - 1;
    digits[n] = 0;
    do {
        digits[--n] = '0' + value % 10;
        value /= 10;
    } while (value);
    write_line(label);
    write_line(digits + n);
}

void mainCRTStartup(void)
{
    console = GetStdHandle((unsigned)-11);
    system_info info;
    unsigned allowed, active;
    GetSystemInfo(&info);
    if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &active) ||
        !allowed || (allowed & ~active) || !info.processors) fail(0x110);
    show_count("Windows processors=", info.processors);
    show_count(" active_mask=", active);
    show_count(" process_mask=", allowed);
    write_line("\r\n");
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
    for (unsigned pass = 0; pass < ROUNDS; pass++) {
        result = run_pair(extended, GROUPS);
        if (result) fail(0x500 + result);
    }
    report("OK ", signature, GetTickCount() - start);
    ExitProcess(0);
}
