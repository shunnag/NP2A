/* Appended to the test copy of sound/beepg.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_beep check_beep_ia32
#else
#define check_beep check_beep_i286
#endif

__attribute__((visibility("default"))) int check_beep(void)
{
    const unsigned old_volume = beepcfg.vol;
    const UINT8 old_master = np2cfg.vol_master;
    static const unsigned rates[] = {0, 1, 0x1000, 0x3fff, 0x4000, 0x7fff, 0x8000, 0xffff};
    static const unsigned masters[] = {0, 37, 100, 127};
    int ok = 1;
    _BEEP bp = {0};
    bp.mode = 1;
    for (unsigned vol = 0; vol < 4; ++vol)
    for (unsigned enabled = 0; enabled < 2; ++enabled)
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; ++r)
    for (unsigned m = 0; m < sizeof masters / sizeof masters[0]; ++m)
    for (unsigned start = 0; start <= 65535; start += 257) {
        beepcfg.vol = vol;
        np2cfg.vol_master = (UINT8)masters[m];
        bp.lastenable = enabled;
        bp.hz = (UINT16)rates[r];
        bp.cnt = (UINT16)start;
        SINT32 stereo[] = {19,-37,19,-37,19,-37};
        beep_getpcm(&bp, stereo, 3);
        unsigned phase = start;
        for (int sample = 0; sample < 3; ++sample) {
            int sum = 0;
            if (vol && enabled) {
                for (int k = 0; k < 4; ++k) {
                    sum += phase >= 32768 ? 1 : -1;
                    phase = (phase + rates[r]) % 65536;
                }
            }
            int delta = (sum * 256 * (int)vol * (int)masters[m]) / 100;
            if (stereo[2*sample] != 19 + delta || stereo[2*sample+1] != -37 + delta)
                ok = 0;
        }
        if (bp.cnt != phase) ok = 0;
        if (!ok) {
            fprintf(stderr, "BEEP start=%u hz=%u vol=%u master=%u on=%u\n",
                    start, rates[r], vol, masters[m], enabled);
            goto done;
        }
    }
done:
    beepcfg.vol = old_volume;
    np2cfg.vol_master = old_master;
    return ok;
}
