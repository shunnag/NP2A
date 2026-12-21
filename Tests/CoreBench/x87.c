// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Exercise the two zero normalization paths under UBSan. A comparison
// between implementations sharing these helpers cannot detect this alone.
#include <i386c/ia32/instructions/fpu/softfloat3/softfloat.h>
#include <i386c/ia32/instructions/fpu/softfloat3/internals.h>
#include <stdio.h>
#include <stdlib.h>

typedef sw_extFloat80_t F80;

static void zeros(void)
{
    softfloat_exceptionFlags = softfloat_flag_invalid;
    struct exp32_sig64 z = softfloat_normSubnormalExtF80Sig(0);
    if (z.sig || z.exp != -64) abort();
    for (unsigned i = 0; i < 2; ++i) {
        F80 a = { .signExp = i << 15 }, b = { .signExp = (1 - i) << 15 };
        F80 sum = extF80_add(a, a), diff = extF80_sub(a, b);
        F80 packed = softfloat_normRoundPackToExtF80(i, 128, 0, 0, extF80_roundingPrecision);
        if (sum.signif || diff.signif || packed.signif || sum.signExp != a.signExp ||
            diff.signExp != a.signExp || packed.signExp != a.signExp ||
            softfloat_exceptionFlags != softfloat_flag_invalid) abort();
    }
}

int main(void)
{
    static const uint8_t precision[] = {80, 64, 32};
    for (unsigned p = 0; p < 3; ++p) {
        extF80_roundingPrecision = precision[p];
        for (unsigned rc = 0; rc < 4; ++rc) {
            softfloat_roundingMode = rc;
            zeros();
        }
    }
    puts("x87: signed zeros and two-word normalization OK (3 precisions x 4 rounding modes)");
    return 0;
}
