/* A console-only fixed-work test for the PC-98 edition of Windows NT.
 * No timing service is assumed to track the speed of the host emulator.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#define API __declspec(dllimport) __stdcall
__declspec(noreturn) API void ExitProcess(unsigned);
API void *GetStdHandle(unsigned);
API int WriteFile(void *, const void *, unsigned, unsigned *, void *);
API unsigned GetTickCount(void);

extern void run_x86(unsigned *, unsigned);
extern unsigned has_cmov(void);
static const unsigned gold[9] = {EXPECTED};
static void *console;

static void write_line(const char *s)
{
    unsigned n = 0, sent;
    while (s[n]) n++;
    if (!WriteFile(console, s, n, &sent, 0) || sent != n) ExitProcess(2);
}

static void report(unsigned sum, unsigned elapsed)
{
    char line[48];
    unsigned i = 0;
    const char *s = "OK ";
    while (*s) line[i++] = *s++;
    for (unsigned n = 0; n < 8; n++)
        line[i++] = "0123456789ABCDEF"[sum >> (28 - n * 4) & 15];
    s = " guest_ms=";
    while (*s) line[i++] = *s++;
    char digits[10];
    unsigned n = 0;
    do {
        digits[n++] = '0' + elapsed % 10;
        elapsed /= 10;
    } while (elapsed);
    while (n) line[i++] = digits[--n];
    line[i++] = '\r';
    line[i++] = '\n';
    line[i] = 0;
    write_line(line);
}

#define STR_(s) #s
#define STR(s) STR_(s)
void mainCRTStartup(void)
{
    console = GetStdHandle((unsigned)-11);
#if defined(BRANCH)
    if (!has_cmov()) {
        write_line("SKIP branch needs CMOV\r\n");
        ExitProcess(3);
    }
#endif
    static unsigned warm[8] = {0x139ac574, 0x9bb80395, 0x681dbb27, 0x52685201,
                              0x139ac574, 0x9bb80395, 0x681dbb27, 0x52685201};
    run_x86(warm, 1);
    write_line("BEGIN " STR(NAME) " " STR(GROUPS) " x 65536 x " STR(ROUNDS) "\r\n");
    unsigned start = GetTickCount();
    unsigned signature = 0;
    for (unsigned pass = 0; pass < ROUNDS; pass++) {
        unsigned state[8];
        for (unsigned i = 0; i < 8; i++) state[i] = warm[i];
        run_x86(state, GROUPS);
        signature = 0x98210198;
        unsigned diff = 0;
        for (unsigned i = 0; i < 8; i++) {
            signature = (signature << 5 | signature >> 27) ^ state[i];
            diff |= state[i] ^ gold[i + 1];
        }
        if (signature != gold[0] || diff) {
            write_line("FAIL\r\n");
            ExitProcess(1);
        }
    }
    report(signature, GetTickCount() - start);
    ExitProcess(0);
}
