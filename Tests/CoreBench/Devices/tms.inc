/* Only included in the temporary TMS3631 device tests.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_tms check_tms_ia32
#else
#define check_tms check_tms_i286
#endif

__attribute__((visibility("default"))) int check_tms(void)
{
    TMS3631CFG saved = tms3631cfg;
    for (unsigned packed = 0; packed < 65536; ++packed) {
        UINT8 vol[6] = { 0xfa, 0x35 };
        int total = 0;
        for (unsigned j = 0; j < 4; ++j) {
            vol[2+j] = (UINT8)(packed >> (4*j));
            total += vol[2+j] & 15;
        }
        tms3631_setvol(vol);
        if (tms3631cfg.left != 320 || tms3631cfg.right != 160) return 0;
        for (unsigned mask = 0; mask < 16; ++mask) {
            int positive = 0;
            for (unsigned j = 0; j < 4; ++j)
                if (mask & (1U << j)) positive += vol[2+j] & 15;
            int level = 64 * positive - 32 * total;
            if (tms3631cfg.feet[mask] != level) {
                fprintf(stderr, "TMS3631 levels=%04x mask=%x expected %d\n", packed, mask, level);
                return 0;
            }
        }
    }
    tms3631cfg = saved;
    return 1;
}
#undef check_tms
