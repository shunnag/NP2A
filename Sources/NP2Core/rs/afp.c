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

// As in rs_fp_arm, the caller has verified FEAT_AFP and masked
// exceptions. No call, host FP computation or guest access that can
// fault is allowed between the two FPCR writes.
uint32_t rs_fp_arm_series(const RSFStep *work, unsigned done, uint32_t csr)
{
    if (!done) return 0;
    _Static_assert(sizeof(RSFStep) == 24 && RSF_STEP_MUL == 0 && RSF_STEP_ADD == 1 &&
                   RSF_STEP_SUB == 2 && RSF_STEP_MOVE == 3 && RSF_STEP_MIN == 4 &&
                   RSF_STEP_MAX == 5, "AFP span");
    uint64_t control, status, raised, config = rs_fp_control(csr);
    const RSFStep *head = work;
    // Keep sequential dependencies by loading operands inside the
    // loop. In particular, do not form a fused multiply-add.
    __asm__ volatile(
        "mrs %0, fpcr\nmrs %1, fpsr\nmsr fpcr, %4\nmsr fpsr, xzr\n"
        "1: ldp x9, x10, [%3]\nldr x11, [%3, #16]\n"
        "ldr q0, [x9]\nldr q1, [x10]\nadd %3, %3, #24\n"
        "cbnz x11, 2f\nfmul v0.4s, v0.4s, v1.4s\nb 5f\n"
        "2: cmp x11, #1\nb.ne 3f\nfadd v0.4s, v0.4s, v1.4s\nb 5f\n"
        "3: cmp x11, #2\nb.ne 4f\nfsub v0.4s, v0.4s, v1.4s\nb 5f\n"
        "4: cmp x11, #3\nb.ne 6f\nmov v0.16b, v1.16b\nb 5f\n"
        "6: cmp x11, #4\nb.ne 7f\nfmin v0.4s, v0.4s, v1.4s\nb 5f\n"
        "7: fmax v0.4s, v0.4s, v1.4s\n"
        "5: str q0, [x9]\ncmp %3, %5\nb.ne 1b\n"
        "mrs %2, fpsr\nmsr fpcr, %0\nmsr fpsr, %1\n"
        : "=&r"(control), "=&r"(status), "=&r"(raised), "+&r"(head)
        : "r"(config), "r"(work + done)
        : "x9", "x10", "x11", "v0", "v1", "memory", "cc");
    return rs_fp_status((uint32_t)raised);
}

#else
bool rs_fp_available(void) { return false; }

uint32_t rs_fp_arm(RSFloat *dst, const RSFloat *src, unsigned op,
                   unsigned width, bool scalar, uint32_t csr)
{
    return rs_fp_soft(dst, src, op, width, scalar, csr);
}
#endif

#if defined(__aarch64__) && !defined(RS_NO_NEON)
// Keep the host FP registers untouched. The Q32 input is the normalized
// significand divided by four, in [1/4, 1). URSQRTE starts a Q32
// reciprocal square root of the original significand, in (1/2, 1].
#include <arm_neon.h>
static uint32x4_t high32(uint32x4_t x, uint32x4_t y)
{
    uint64x2_t a = vmull_u32(vget_low_u32(x), vget_low_u32(y));
    uint64x2_t b = vmull_high_u32(x, y);
    return vuzp2q_u32(vreinterpretq_u32_u64(a), vreinterpretq_u32_u64(b));
}

static uint32x4_t refine32(uint32x4_t x, uint32x4_t estimate)
{
    // r *= (3 - 4*x*r*r)/2. Keep the factor in Q31.
    uint32x4_t square = high32(estimate, estimate);
    uint32x4_t factor = vsubq_u32(vdupq_n_u32(3u << 30), high32(square, x));
    return vshlq_n_u32(high32(factor, estimate), 1);
}

void rs_recip_arm(RSFloat *x, const RSFloat *y, bool root, bool scalar)
{
    RSFloat approx;
    if (root) {
        uint32x4_t bits = vld1q_u32(y->d);
        uint32x4_t sig = vorrq_u32(vandq_u32(bits, vdupq_n_u32(0x7fffff)), vdupq_n_u32(0x800000));
        uint32x4_t odd = vtstq_u32(bits, vdupq_n_u32(0x800000));
        uint32x4_t scaled = vbslq_u32(odd, vshlq_n_u32(sig, 7), vshlq_n_u32(sig, 8));
        uint32x4_t r = refine32(scaled, vrsqrteq_u32(scaled));
        vst1q_u32(approx.d, vshrq_n_u32(refine32(scaled, r), 8));
    }
    for (unsigned i = 0; i < (scalar ? 1u : 4u); ++i) {
        uint32_t u = y->d[i], mag = u & 0x7fffffffu, sign = u & 0x80000000u;
        uint32_t exp = mag >> 23, sig = (u & 0x7fffffu) | 0x800000u;
        uint32_t out;
        if (!exp) out = sign | 0x7f800000u;
        else if (mag > 0x7f800000u) out = u | 0x400000u;
        else if (root && sign) out = 0xffc00000u;
        else if (mag == 0x7f800000u) out = sign;
        else if (!root) {
            // A non-integral reciprocal cannot lie at a halfway point.
            uint32_t r = (uint32_t)(((UINT64_C(1) << 47) + (sig >> 1)) / sig);
            out = mag > 0x7e800000u ? sign : sign | (((253u - exp) << 23) + r - 0x800000u);
        } else {
            // For n in [2^23, 2^25), the desired significand is sqrt(2^71/n).
            // Test the half-way point with the exact high product. At n=2^23
            // the exact Q32 result is 1 and needs a 33rd bit.
            uint32_t n = sig << ((exp ^ 1u) & 1);
            uint32_t q = approx.d[i];
            uint64_t twice = (uint64_t)q * 2 + 1;
            // n * (2q + 1)^2 < 2^73. Only the high half is needed.
            q += ((__uint128_t)(twice * twice) * n >> 64) < 512;
            if (n == 0x800000u) q = 0x1000000;
            out = ((189u - ((exp + 1) >> 1)) << 23) + q;
        }
        x->d[i] = out;
    }
}
#else
void rs_recip_arm(RSFloat *x, const RSFloat *y, bool root, bool scalar)
{
    rs_recip_soft(x, y, root, scalar);
}
#endif
