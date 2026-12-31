/* Verify the caller's x87 environment independently of texture state.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
API(void, grHints, unsigned, unsigned);

static char precision_error[128];
static BOOL check_precision(void)
{
    WORD saved;
    __asm__ volatile ("fnstcw %0" : "=m"(saved) : : "memory");
    const float one = 1.f, increment = 0x1p-25f;
    for (unsigned rc = 0; rc < 4; ++rc) {
        // Start in extended precision with denormals unmasked.
        // All operands and nonzero results in this test are normal.
        WORD start = (saved & ~0x0f3fu) | 0x033d | (rc << 10);
        __asm__ volatile ("fnclex\n\tfldcw %0" : : "m"(start) : "memory");
        for (unsigned i = 0; i < 2; ++i) {
            grHints(2, i ? 1u << rc : 0);
            WORD control, status;
            float residual;
            __asm__ volatile ("fnstcw %0\n\tfnstsw %1\n\tfld1\n\tfadds %3\n\tfsubs %4\n\tfstps %2"
                              : "=m"(control), "=m"(status), "=m"(residual)
                              : "m"(increment), "m"(one) : "memory", "st");
            unsigned expected = (rc << 10) | (i ? 0x023f : 0x003d);
            if ((control & 0x0f3f) != expected || (status & 0x80ff) ||
                residual != (i ? increment : rc == 2 ? 0x1p-23f : 0.f)) {
                __asm__ volatile ("fnclex\n\tfldcw %0" : : "m"(saved) : "memory");
                wsprintfA(precision_error, "FAIL  x87 %s, rounding %u\r\nCW %04x expected %04x, SW %04x",
                          i ? "double" : "single", rc, control & 0x0f3f, expected, status);
                return FALSE;
            }
        }
    }
    __asm__ volatile ("fnclex\n\tfldcw %0" : : "m"(saved) : "memory");
    return TRUE;
}
