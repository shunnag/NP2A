/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32.h"

/* Only the disposable RS timing build observes these leaf-zero CPUID
 * instructions. The exported Win32 programs do not depend on them. */
#ifdef RS_TEST_TIMING
static void mark(unsigned phase, unsigned value)
{
    unsigned a = 0, b = 0x52535838u, c = 0x37323000u | phase;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(value) : : "memory");
}
#else
#define mark(phase, value) ((void)0)
#endif

typedef unsigned (__stdcall *thread_main)(void *);
API void *CreateThread(void *, unsigned, thread_main, void *, unsigned, unsigned *);
API void *CreateEventA(void *, int, int, const char *);
API int SetEvent(void *);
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
extern unsigned run_pair(const unsigned *, unsigned);

__declspec(noreturn) static void fail(unsigned code)
{
    mark(6, code);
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

static unsigned processor_masks(void)
{
    console = GetStdHandle((unsigned)-11);
    system_info info;
    unsigned allowed, active;
    GetSystemInfo(&info);
    if (!GetProcessAffinityMask(GetCurrentProcess(), &allowed, &active) ||
        !allowed || (allowed & ~active) || !info.processors) fail(0x110);
#ifdef RS_TEST_TIMING
    /* Observe an unrestricted RS guest with consecutive processor IDs.
       Do not silently benchmark a restricted process on a different set. */
    if (info.processors > 8 || active != (1u << info.processors) - 1 ||
        active != allowed || info.active != active) fail(0x111);
    mark(1, info.processors | (active << 8) | (allowed << 16));
#endif
    show_count("Windows processors=", info.processors);
    show_count(" active_mask=", active);
    show_count(" process_mask=", allowed);
    write_line("\r\n");
    return allowed;
}
