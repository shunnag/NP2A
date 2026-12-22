// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Binary80 arithmetic. Keep every result as a significand, exponent
// and discarded bits until the one rounding required by the guest.
#ifndef NP2A_X87_MATH_H
#define NP2A_X87_MATH_H
#include <i386c/ia32/instructions/fpu/softfloat3/softfloat.h>
#ifdef __cplusplus
extern "C" {
#endif
#include <i386c/ia32/instructions/fpu/softfloat3/internals.h>
#ifdef __cplusplus
}
#endif

#define NP2A_F80_ONE (UINT64_C(1) << 63)

// Only canonical finite normals have an explicit integer bit and a
// nonzero, non-reserved exponent. This also excludes MMX payloads.
static inline bool np2a_f80_normal(sw_extFloat80_t a)
{
    return (unsigned)((a.signExp & 0x7fff) - 1) < 0x7ffe && (a.signif >> 63);
}

// Normal encodings have one explicit integer bit and a biased
// exponent. The exponent and significand therefore sort by magnitude.
// Require np2a_f80_normal on both sides. In particular, leave both
// representations of zero and all NaNs with the original helpers.
static inline int np2a_f80_normal_order(sw_extFloat80_t a, sw_extFloat80_t b)
{
    bool negative = a.signExp >> 15;
    if (negative != (b.signExp >> 15)) return negative ? -1 : 1;
    if (a.signExp == b.signExp && a.signif == b.signif) return 0;
    bool less = a.signExp < b.signExp || (a.signExp == b.signExp && a.signif < b.signif);
    return less != negative ? -1 : 1;
}

static inline bool np2a_f80_eq(sw_extFloat80_t a, sw_extFloat80_t b)
{
    if (!np2a_f80_normal(a) || !np2a_f80_normal(b)) return extF80_eq(a, b);
    return a.signExp == b.signExp && a.signif == b.signif;
}

static inline bool np2a_f80_lt(sw_extFloat80_t a, sw_extFloat80_t b)
{
    if (!np2a_f80_normal(a) || !np2a_f80_normal(b)) return extF80_lt(a, b);
    return np2a_f80_normal_order(a, b) < 0;
}

static inline bool np2a_f80_snan(sw_extFloat80_t a)
{
    return !np2a_f80_normal(a) && extF80_isSignalingNaN(a);
}

// The high bit of tail is half a unit. Lower digits can be
// collapsed into a single sticky bit, even for directed rounding.
static inline uint64_t np2a_f80_round(uint64_t sig, uint64_t tail, bool sign, unsigned mode)
{
    if (tail) {
        softfloat_exceptionFlags |= softfloat_flag_inexact;
        if (mode == softfloat_round_near_even)
            sig += tail > NP2A_F80_ONE || (tail == NP2A_F80_ONE && (sig & 1));
        else
            sig += mode == (sign ? softfloat_round_min : softfloat_round_max);
    }
    return sig;
}

static inline sw_extFloat80_t np2a_f80_words(uint64_t sig, uint16_t sign_exp)
{
    sw_extFloat80_t value;
    value.signif = sig;
    value.signExp = sign_exp;
    return value;
}

// Widen integers and ordinary IEEE inputs by exact shifts. Retain
// SoftFloat's handling of zeros, subnormals and NaN payloads.
static inline sw_extFloat80_t np2a_f80_from_int(int64_t x)
{
    if (!x) return np2a_f80_words(0, 0);
    uint64_t mag = x < 0 ? -(uint64_t)x : (uint64_t)x;
    unsigned shift = __builtin_clzll(mag);
    return np2a_f80_words(mag << shift, (uint16_t)((x < 0 ? 0x8000 : 0) | (0x403e - shift)));
}

static inline sw_extFloat80_t np2a_f80_from_f32(uint32_t bits)
{
    unsigned exp = (bits >> 23) & 0xff;
    if (exp - 1 >= 0xfe) {
        sw_float32_t x = {bits};
        return f32_to_extF80(x);
    }
    return np2a_f80_words(NP2A_F80_ONE | ((uint64_t)bits << 40),
                          (uint16_t)(((bits >> 16) & 0x8000) | (exp + 0x3f80)));
}

static inline sw_extFloat80_t np2a_f80_from_f64(uint64_t bits)
{
    unsigned exp = (bits >> 52) & 0x7ff;
    if (exp - 1 >= 0x7fe) {
        sw_float64_t x = {bits};
        return f64_to_extF80(x);
    }
    return np2a_f80_words(NP2A_F80_ONE | (bits << 11),
                          (uint16_t)(((bits >> 48) & 0x8000) | (exp + 0x3c00)));
}

// Nonzero finite values with an integer part, a spare magnitude bit
// after rounding and one of the four x87 rounding modes. Keep overflow,
// NaNs and magnitudes below 1 with the machine conversion.
static inline int64_t np2a_f80_to_int(sw_extFloat80_t x, unsigned bytes)
{
    unsigned exp = (x.signExp & 0x7fff) - 0x3fff;
    if (exp < 8 * bytes - 2 && (x.signif >> 63) &&
        softfloat_roundingMode <= softfloat_round_max) {
        uint64_t a = np2a_f80_round(x.signif >> (63 - exp), x.signif << (1 + exp),
                                    x.signExp >> 15, softfloat_roundingMode);
        return x.signExp >> 15 ? -(int64_t)a : (int64_t)a;
    }
    if (bytes == 8) return extF80_to_i64(x, softfloat_roundingMode, true);
    if (bytes == 4) return extF80_to_i32(x, softfloat_roundingMode, true);
    return extF80_to_i16(x, softfloat_roundingMode, true);
}

// Single rounding for normal, non-overflowing results. The explicit
// integer bit is added to the exponent field, including any carry.
static inline uint64_t np2a_f80_to_real(sw_extFloat80_t x, bool wide)
{
    unsigned biased = (x.signExp & 0x7fff) - (wide ? 0x3c01 : 0x3f81);
    if (biased < (wide ? 0x7fd : 0xfd) && (x.signif >> 63) &&
        softfloat_roundingMode <= softfloat_round_max) {
        unsigned places = wide ? 52 : 23;
        uint64_t bits = np2a_f80_round(x.signif >> (63 - places), x.signif << (1 + places),
                                       x.signExp >> 15, softfloat_roundingMode);
        uint64_t sign = (uint64_t)(x.signExp >> 15) << (wide ? 63 : 31);
        return sign | (((uint64_t)biased << places) + bits);
    }
    return wide ? extF80_to_f64(x).v : extF80_to_f32(x).v;
}

// On Apple silicon, keeping the final rounding next to its producer
// avoids a call for every ordinary x87 arithmetic result.
#if defined(__clang__) && defined(__aarch64__)
__attribute__((always_inline))
#endif
static inline sw_extFloat80_t np2a_f80_pack(bool sign, int exp, uint64_t sig, uint64_t tail)
{
    // The four x87 modes occupy SoftFloat values 0 through 3. Keep
    // exponent edges and any other mode or precision with SoftFloat.
    unsigned precision = extF80_roundingPrecision, mode = softfloat_roundingMode;
    if ((unsigned)(exp - 1) >= 0x7ffd || mode > softfloat_round_max ||
        (precision != 80 && precision != 64 && precision != 32))
        return softfloat_roundPackToExtF80(sign, exp, sig, tail, precision);
    if (precision == 80) {
        sig = np2a_f80_round(sig, tail, sign, mode);
    } else {
        // Retain the extended exponent range and round directly to
        // 53 or 24 significant bits. Never round to 64 bits first.
        unsigned shift = precision == 64 ? 11 : 40;
        uint64_t discarded = (sig << (64 - shift)) | (tail != 0);
        sig = np2a_f80_round(sig >> shift, discarded, sign, mode) << shift;
    }
    // The input was normalized. A zero here means the rounding carried.
    if (!sig) { sig = NP2A_F80_ONE; ++exp; }
    return np2a_f80_words(sig, (uint16_t)(exp | (sign << 15)));
}

static inline sw_extFloat80_t np2a_f80_add(sw_extFloat80_t a, sw_extFloat80_t b, bool sub)
{
    int ea = a.signExp & 0x7fff, eb = b.signExp & 0x7fff;
    int delta = ea - eb;
    if (!np2a_f80_normal(a) || !np2a_f80_normal(b) || delta < -63 || delta > 63)
        return sub ? extF80_sub(a, b) : extF80_add(a, b);

    bool sa = a.signExp >> 15, sb = (b.signExp >> 15) ^ sub;
    if (!delta && sa == sb) {
        // The two explicit integer bits guarantee a carry.
        uint64_t sum = a.signif + b.signif;
        return np2a_f80_pack(sa, ea + 1, NP2A_F80_ONE | (sum >> 1), sum << 63);
    }
    bool swap = delta < 0 || (!delta && a.signif < b.signif);
    bool sign = swap ? sb : sa;
    int exp = swap ? eb : ea;
    uint64_t large = swap ? b.signif : a.signif, small = swap ? a.signif : b.signif;
    unsigned shift = swap ? -delta : delta;
    // At most 63 places of alignment. Even a carry to the left
    // leaves all discarded bits in the low word.
    if (sa == sb) {
        // Equal exponents returned above, so both shifts are in 1..63.
        uint64_t hi = large + (small >> shift);
        uint64_t lo = small << (64 - shift);
        if (hi < large) {
            lo = (hi << 63) | (lo >> 1);
            hi = NP2A_F80_ONE | (hi >> 1);
            ++exp;
        }
        return np2a_f80_pack(sign, exp, hi, lo);
    }
    __uint128_t x = (__uint128_t)large << 64;
    __uint128_t y = (__uint128_t)small << (64 - shift);
    __uint128_t diff = x - y;
    uint64_t high = diff >> 64;
    // Exact cancellation includes the sign of zero. Keep it and
    // cancellation beyond 63 bits with the reference implementation.
    if (!high) return sub ? extF80_sub(a, b) : extF80_add(a, b);
    unsigned zeros = __builtin_clzll(high);
    diff <<= zeros;
    return np2a_f80_pack(sign, exp - (int)zeros, diff >> 64, (uint64_t)diff);
}

static inline sw_extFloat80_t np2a_f80_mul(sw_extFloat80_t a, sw_extFloat80_t b)
{
    if (!np2a_f80_normal(a) || !np2a_f80_normal(b)) return extF80_mul(a, b);
    __uint128_t p = (__uint128_t)a.signif * b.signif;
    int carry = p >> 127;
    int exp = (a.signExp & 0x7fff) + (b.signExp & 0x7fff) - 0x3fff + carry;
    // A normalized product needs at most one shift. Keep both words
    // and move the top bit of the lower word across the boundary.
    uint64_t hi = p >> 64, lo = (uint64_t)p;
    return np2a_f80_pack((a.signExp ^ b.signExp) >> 15, exp,
                         carry ? hi : (hi << 1) | (lo >> 63), carry ? lo : lo << 1);
}

// Integer residual refinement. A reciprocal estimate gives about 31
// bits. The next two products use successively smaller residuals. The
// estimates only choose a candidate, never its rounding or exceptions.
static inline sw_extFloat80_t np2a_f80_div(sw_extFloat80_t a, sw_extFloat80_t b)
{
    if (!np2a_f80_normal(a) || !np2a_f80_normal(b)) return extF80_div(a, b);
    uint64_t d = b.signif;
    int small = a.signif < d;
    int exp = (a.signExp & 0x7fff) - (b.signExp & 0x7fff) + 0x3fff - small;
    __uint128_t num = (__uint128_t)a.signif << (63 + small);
    // Round the divisor up to form a lower estimate of 2^95 / d.
    uint64_t r = NP2A_F80_ONE / ((d >> 32) + 1);
    uint64_t q = ((__uint128_t)a.signif * r) >> (32 - small);
    __uint128_t rem = num - (__uint128_t)q * d;
    // q, then both increments, are lower bounds (round down).
    // Since r > (2^95/d) * (1 - 2^-30), rem starts below 2^99.
    // Dropping 36 low places keeps the product small and advances
    // by floor(rem * r / 2^95) to within one extra unit.
    q += ((__uint128_t)(uint64_t)(rem >> 36) * r) >> 59;
    rem = num - (__uint128_t)q * d;
    // rem is now below 2^70. The final product fits in 64 bits.
    q += ((uint64_t)(rem >> 60) * r) >> 35;
    rem = num - (__uint128_t)q * d;
    if (rem >= d) { ++q; rem -= d; }
    // Certify q*d <= num < (q+1)*d before using the result.
    if (rem >= d || !(q >> 63)) return extF80_div(a, b);
    uint64_t tail = ((rem << 1) >= d ? NP2A_F80_ONE : 0) | (rem && (rem << 1) != d);
    return np2a_f80_pack((a.signExp ^ b.signExp) >> 15, exp, q, tail);
}

static inline sw_extFloat80_t np2a_f80_sqrt(sw_extFloat80_t a)
{
    if (!np2a_f80_normal(a) || a.signExp >> 15) return extF80_sqrt(a);
#if !defined(__aarch64__) || !defined(__APPLE__)
    return extF80_sqrt(a);
#else
    unsigned odd = a.signExp & 1;
    __uint128_t num = (__uint128_t)a.signif << (64 - odd);
    // Use only a positive, normalized binary64 in [1,4) as a seed.
    // The only possible host exception is inexact. Respect an enabled
    // trap by declining the estimate, and leave both FP registers intact.
    uint64_t x = ((uint64_t)(1024 - odd) << 52) | ((a.signif << 1) >> 12);
    uint64_t control, status, seed, inv;
    __asm__ volatile("mrs %0, fpcr\ntbnz %0, #12, 1f\nmrs %1, fpsr\n"
                     "fmov d0, %4\nfsqrt d1, d0\nfrsqrte d2, d0\n"
                     "fmul d3, d0, d2\nfrsqrts d3, d3, d2\nfmul d2, d2, d3\n"
                     "msr fpsr, %1\nfmov %2, d1\nfmov %3, d2\n1:"
                     : "=&r"(control), "=&r"(status), "=&r"(seed), "=&r"(inv)
                     : "r"(x) : "v0", "v1", "v2", "v3", "memory");
    if (control & (1u << 12)) return extF80_sqrt(a);
    // Leave two binary64 ulps of headroom for the rounding of the
    // seed. The integer residual uses all 64 bits of the original input.
    uint64_t q = (seed << 11) - 4096;
    // Approximate 2^95 / q, hence the shift by 96 below for
    // (num - q*q) / (2*q). The exact test also covers inv near 1.
    uint64_t r = 0x80000000u | (uint32_t)(inv >> 21);
    __uint128_t rem = num - (__uint128_t)q * q;
    q += ((__uint128_t)(uint64_t)(rem >> 32) * r) >> 64;
    rem = num - (__uint128_t)q * q;
    if (rem > (__uint128_t)2 * q) {
        rem -= (__uint128_t)2 * q + 1;
        ++q;
    }
    // q^2 <= num < (q+1)^2. A midpoint would require a fractional
    // radicand, so the discarded part exceeds 1/2 iff rem > q.
    if (rem > (__uint128_t)2 * q || !(q >> 63)) return extF80_sqrt(a);
    uint64_t tail = (rem > q ? NP2A_F80_ONE : 0) | (rem != 0);
    return np2a_f80_pack(false, (a.signExp + 0x3fff) >> 1, q, tail);
#endif
}
#endif
