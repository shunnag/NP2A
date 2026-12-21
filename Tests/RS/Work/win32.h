/* A console-only fixed-work test for the PC-98 edition of Windows NT.
 * No timing service is assumed to track the speed of the host emulator.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#define API __declspec(dllimport) __stdcall
__declspec(noreturn) API void ExitProcess(unsigned);
API void *GetStdHandle(unsigned);
API int WriteFile(void *, const void *, unsigned, unsigned *, void *);
API unsigned GetTickCount(void);

static void *console;

static void write_line(const char *s)
{
    unsigned n = 0, sent;
    while (s[n]) n++;
    if (!WriteFile(console, s, n, &sent, 0) || sent != n) ExitProcess(2);
}

static void report(const char *s, unsigned sum, unsigned elapsed)
{
    char line[48];
    unsigned i = 0;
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
