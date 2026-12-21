/* A console-only fixed-work test for the PC-98 edition of Windows NT.
 * No timing service is assumed to track the speed of the host emulator.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include "win32.h"

extern void run_x86(unsigned *, unsigned);
extern unsigned has_cmov(void);
static const unsigned gold[9] = {EXPECTED};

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
    report("OK ", signature, GetTickCount() - start);
    ExitProcess(0);
}
