/* Appended to the temporary io/artic.c only.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#if defined(CPUCORE_IA32)
#define check_artic check_artic_ia32
#else
#define check_artic check_artic_i286
#endif
#define ARTIC_TEST(e) do { if (!(e)) { \
    fprintf(stderr, "ARTIC line %d: %s failed\n", __LINE__, #e); return 0; \
} } while (0)

__attribute__((visibility("default"))) int check_artic(void)
{
    const UINT clock = CPU_CLOCK;
    const SINT32 base = CPU_BASECLOCK, remain = CPU_REMCLOCK;
    const UINT multiple = pccore.multiple;
    const UINT8 mode = pccore.cpumode;
    const _ARTIC saved = artic;
    for (UINT board = 0; board < 2; board++) {
        pccore.cpumode = board ? CPUMODE_8MHZ : 0;
        for (UINT m = 1; m <= 2048; m *= 2) {
            pccore.multiple = m;
            unsigned div = m * (board ? 13 : 16);
            for (UINT64 start = 0; start <= 0xffffffffu; start += 0x10000000u) {
                for (unsigned sample = 0; sample < 256; sample++) {
                    UINT64 now = start + sample * 20000;
                    UINT64 before = 2 * now / div;
                    UINT64 after = 2 * (now + 20000) / div;
                    UINT32 count = 0x7fffffffu - sample;
                    UINT32 expected = (UINT32)(count + after - before);
                    CPU_CLOCK = (UINT32)now;
                    CPU_BASECLOCK = 22000;
                    CPU_REMCLOCK = 2000;
                    artic.lastclk2 = (SINT32)(UINT32)(before * div);
                    artic.counter = (SINT32)count;
                    ARTIC_TEST(artic_r16(0x5c) == (expected & 65535));
                    ARTIC_TEST(artic_r16(0x5e) == ((expected >> 8) & 65535));
                    ARTIC_TEST((UINT32)artic.lastclk2 == (UINT32)(before * div));
                    ARTIC_TEST((UINT32)artic.counter == count);
                    artic_callback();
                    ARTIC_TEST((UINT32)artic.counter == expected);
                    ARTIC_TEST((UINT32)artic.lastclk2 == (UINT32)(after * div));
                    ARTIC_TEST(artic_getcnt() == expected);
                }
            }
        }
    }
    CPU_CLOCK = 40;
    CPU_BASECLOCK = CPU_REMCLOCK = 0;
    artic.lastclk2 = 100;
    artic.counter = 7;
    artic_callback();
    ARTIC_TEST(artic_getcnt() == 7 && artic.lastclk2 == 100);
    CPU_CLOCK = clock;
    CPU_BASECLOCK = base;
    CPU_REMCLOCK = remain;
    pccore.multiple = multiple;
    pccore.cpumode = mode;
    artic = saved;
    return 1;
}
