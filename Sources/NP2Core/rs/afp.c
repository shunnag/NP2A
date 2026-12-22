// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The entire FP environment change is one leaf asm statement. Host traps
// stay masked; restore both registers before calling any other function.
#include "floating.h"
#include <stdlib.h>
#if defined(__APPLE__) && defined(__aarch64__)
#include <sys/sysctl.h>

bool rs_fp_available(void)
{
    const char *use = getenv("NP2A_RS_AFP");
    if (use && *use == '0') return false;
    int present = 0;
    size_t size = sizeof(present);
    if (sysctlbyname("hw.optional.arm.FEAT_AFP", &present, &size, NULL, 0) ||
        size != sizeof(present) || !present) return false;
    uint64_t original, check, ah = 3;
    __asm__ volatile("mrs %0, fpcr\nmsr fpcr, %2\nmrs %1, fpcr\nmsr fpcr, %0"
                     : "=&r"(original), "=&r"(check) : "r"(ah) : "memory");
    return (check & ah) == ah;
}

uint32_t rs_fp_arm(RSFloat *dst, const RSFloat *src, unsigned op,
                   unsigned width, bool scalar, uint32_t csr)
{
    uint64_t ctrl, status, after, config = rs_fp_control(csr);
    // Scalar arithmetic must leave high elements untouched and never
    // raise exceptions for them. SQRT has only one input.
#define APPLY(inst, part) \
    __asm__ volatile("ldr q0, [%4]\nldr q1, [%5]\n" \
                     "mrs %0, fpcr\nmrs %1, fpsr\n" \
                     "msr fpcr, %3\nmsr fpsr, xzr\n" inst "\n" \
                     "mrs %2, fpsr\nmsr fpcr, %0\nmsr fpsr, %1\n" \
                     "str " part "0, [%4]" \
                     : "=&r"(ctrl), "=&r"(status), "=&r"(after) \
                     : "r"(config), "r"(dst), "r"(src) : "v0", "v1", "memory")
#define BINARY(inst,x,y) inst " " x ", " x ", " y
#define UNARY(inst,x,y) inst " " x ", " y
#define COMPUTE(shape, inst) do { \
    if (scalar) { \
        if (width == 4) APPLY(shape(inst,"s0","s1"), "s"); \
        else APPLY(shape(inst,"d0","d1"), "d"); \
    } else { \
        if (width == 4) APPLY(shape(inst,"v0.4s","v1.4s"), "q"); \
        else APPLY(shape(inst,"v0.2d","v1.2d"), "q"); \
    } \
} while (0)
    switch (op) {
    case RSF_ADD: COMPUTE(BINARY, "fadd"); break;
    case RSF_SUB: COMPUTE(BINARY, "fsub"); break;
    case RSF_MUL: COMPUTE(BINARY, "fmul"); break;
    case RSF_DIV: COMPUTE(BINARY, "fdiv"); break;
    case RSF_MIN: COMPUTE(BINARY, "fmin"); break;
    case RSF_MAX: COMPUTE(BINARY, "fmax"); break;
    default:      COMPUTE(UNARY, "fsqrt"); break;
    }
#undef COMPUTE
#undef UNARY
#undef BINARY
#undef APPLY
    return rs_fp_status((uint32_t)after);
}
#else
bool rs_fp_available(void) { return false; }

uint32_t rs_fp_arm(RSFloat *dst, const RSFloat *src, unsigned op,
                   unsigned width, bool scalar, uint32_t csr)
{
    return rs_fp_soft(dst, src, op, width, scalar, csr);
}
#endif
