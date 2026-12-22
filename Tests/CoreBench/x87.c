// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Differential binary80 arithmetic independent of the decoder and timer.
#include "np2a_x87_math.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NP2A_TEST_MPFR
#include <mpfr.h>
#endif

typedef sw_extFloat80_t F80;
enum { ADD, SUB, MUL, DIV, SQRT, PACK };
static uint64_t state = 0x9821, checked, compared;
static uint64_t next(void)
{
    state ^= state << 13;
    state ^= state >> 7;
    return state ^= state << 17;
}

// Exercise the two zero normalization paths under UBSan. A comparison
// between implementations sharing these helpers cannot detect this alone.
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

static void match(const char *name, unsigned op, F80 a, F80 b,
                  F80 x, unsigned flags, F80 ref, unsigned expected)
{
    if (x.signif == ref.signif && x.signExp == ref.signExp && flags == expected) return;
    fprintf(stderr, "%s op=%c precision=%u mode=%u %04x:%016" PRIx64 " %04x:%016" PRIx64
            " -> %04x:%016" PRIx64 " (%02x), expected %04x:%016" PRIx64 " (%02x)\n",
            name, "+-*/SP"[op], extF80_roundingPrecision, softfloat_roundingMode,
            a.signExp, a.signif, b.signExp, b.signif, x.signExp, x.signif, flags,
            ref.signExp, ref.signif, expected);
    exit(1);
}

#ifdef NP2A_TEST_MPFR
static mpfr_t lhs, rhs, dst;
static mpfr_rnd_t rnd;
static uint64_t independent;
static void set(mpfr_t v, F80 x)
{
    mpfr_set_uj_2exp(v, x.signif, (x.signExp & 0x7fff) - 0x3fff - 63, MPFR_RNDN);
    if (x.signExp & 0x8000) mpfr_neg(v, v, MPFR_RNDN);
}

// MPFR rounds directly to the requested significand length, with a
// wider exponent range. Leave special values and gradual underflow to
// the SoftFloat comparison, including sticky exception flags.
static void oracle(unsigned op, F80 a, F80 b, F80 x, unsigned flags, unsigned initial)
{
    if (!np2a_f80_normal(a) || (op == SQRT ? a.signExp >> 15 : !np2a_f80_normal(b))) return;
    int inexact;
    switch (op) {
    case ADD: inexact = mpfr_add(dst, lhs, rhs, rnd); break;
    case SUB: inexact = mpfr_sub(dst, lhs, rhs, rnd); break;
    case MUL: inexact = mpfr_mul(dst, lhs, rhs, rnd); break;
    case DIV: inexact = mpfr_div(dst, lhs, rhs, rnd); break;
    default: inexact = mpfr_sqrt(dst, lhs, rnd); break;
    }
    F80 ref = { .signExp = mpfr_signbit(dst) ? 0x8000 : 0 };
    if (!mpfr_zero_p(dst)) {
        int e = mpfr_get_exp(dst) - 1 + 0x3fff;
        if (e < 1 || e >= 0x7fff) return;
        ref.signExp |= e;
        mpfr_abs(dst, dst, MPFR_RNDN);
        if (mpfr_set_exp(dst, 64)) abort();
        ref.signif = mpfr_get_uj(dst, MPFR_RNDN);
    }
    unsigned expected = initial | (inexact ? softfloat_flag_inexact : 0);
    match("MPFR", op, a, b, x, flags, ref, expected);
    ++independent;
}
#endif

static uint64_t converted;

static uint64_t check_store(F80 a, int i, unsigned initial)
{
    const uint8_t rc = softfloat_roundingMode;
    softfloat_exceptionFlags = initial;
    uint64_t ref = i == 0 ? (uint64_t)extF80_to_i16(a, rc, true)
                 : i == 1 ? (uint64_t)extF80_to_i32(a, rc, true)
                 : i == 2 ? (uint64_t)extF80_to_i64(a, rc, true)
                 : i == 3 ? extF80_to_f32(a).v : extF80_to_f64(a).v;
    unsigned expected = softfloat_exceptionFlags;
    softfloat_exceptionFlags = initial;
    uint64_t x = i < 3 ? (uint64_t)np2a_f80_to_int(a, 2u << i) : np2a_f80_to_real(a, i == 4);
    if (ref != x || softfloat_exceptionFlags != expected) {
        fprintf(stderr, "x87 store form %d mode %u %04x:%016" PRIx64
                " -> %016" PRIx64 " (%02x), expected %016" PRIx64 " (%02x)\n",
                i, rc, a.signExp, a.signif, x, softfloat_exceptionFlags, ref, expected);
        exit(1);
    }
    return x;
}

static void conversions(F80 a, uint64_t bits)
{
    unsigned initial = converted & 1 ? softfloat_flag_infinite : 0;
    for (int i = 0; i < 4; ++i) {
        softfloat_exceptionFlags = initial;
        F80 ref = i == 0 ? i32_to_extF80((int32_t)bits)
                : i == 1 ? i64_to_extF80((int64_t)bits)
                : i == 2 ? f32_to_extF80((sw_float32_t){(uint32_t)bits})
                         : f64_to_extF80((sw_float64_t){bits});
        unsigned expected = softfloat_exceptionFlags;
        softfloat_exceptionFlags = initial;
        F80 x = i == 0 ? np2a_f80_from_int((int32_t)bits)
              : i == 1 ? np2a_f80_from_int((int64_t)bits)
              : i == 2 ? np2a_f80_from_f32((uint32_t)bits) : np2a_f80_from_f64(bits);
        if (ref.signExp != x.signExp || ref.signif != x.signif || softfloat_exceptionFlags != expected) {
            fprintf(stderr, "x87 load form %d mode %u bits %016" PRIx64 " diverged\n",
                    i, softfloat_roundingMode, bits);
            exit(1);
        }
        ++converted;
    }
    for (int i = 0; i < 5; ++i) {
        check_store(a, i, initial);
        ++converted;
    }
}

// Visit each exponent where integer, binary32 and binary64 stores
// can round in the fast path. Start with exact magnitudes, change the
// retained parity, cross half a unit and propagate a carry. The x87
// arithmetic precision setting must never round a store twice.
static uint64_t stores;
static void store_rounding(void)
{
    for (int i = 0; i < 5; ++i) {
        unsigned first = i == 4 ? 0x3c01 : i == 3 ? 0x3f81 : 0x3fff;
        unsigned count = i == 4 ? 0x7fd : i == 3 ? 0xfd : (16u << i) - 2;
        for (unsigned e = 0; e < count; ++e) {
            unsigned shift = i == 4 ? 11 : i == 3 ? 40 : 63 - e;
            uint64_t unit = UINT64_C(1) << shift;
            uint64_t high[] = { NP2A_F80_ONE, NP2A_F80_ONE | unit, -unit };
            uint64_t low[] = { 0, 1, unit / 2 - 1, unit / 2, unit / 2 + 1, unit - 1 };
            for (unsigned j = 0; j < (shift == 63 ? 1u : shift == 62 ? 2u : 3u); ++j)
            for (unsigned k = 0; k < sizeof(low) / sizeof(*low); ++k)
            for (unsigned sign = 0; sign < 2; ++sign) {
                if (k && low[k] == low[k - 1]) continue;
                F80 a = {high[j] | low[k], (first + e) | (sign << 15)};
                unsigned initial = j == 1 ? softfloat_flag_invalid : softfloat_flag_underflow;
                uint64_t bits = check_store(a, i, initial);
                if (softfloat_exceptionFlags != (initial | (low[k] ? softfloat_flag_inexact : 0))) abort();
#ifdef NP2A_TEST_MPFR
                set(lhs, a);
                if (i == 4) {
                    double d = mpfr_get_d(lhs, rnd);
                    uint64_t ref;
                    memcpy(&ref, &d, sizeof(ref));
                    if (bits != ref) abort();
                } else if (i == 3) {
                    float f = mpfr_get_flt(lhs, rnd);
                    uint32_t ref;
                    memcpy(&ref, &f, sizeof(ref));
                    if (bits != ref) abort();
                } else if (bits != (uint64_t)mpfr_get_sj(lhs, rnd)) abort();
#else
                (void)bits;
#endif
                ++stores;
            }
        }
    }
}

static void comparisons(F80 a, F80 b)
{
    for (unsigned op = 0; op < 3; ++op) {
        unsigned initial = (checked & 1) ? softfloat_flag_inexact : 0;
        softfloat_exceptionFlags = initial;
        bool ref = op == 0 ? extF80_eq(a, b) : op == 1 ? extF80_lt(a, b) : extF80_isSignalingNaN(a);
        unsigned flags = softfloat_exceptionFlags;
        softfloat_exceptionFlags = initial;
        bool x = op == 0 ? np2a_f80_eq(a, b) : op == 1 ? np2a_f80_lt(a, b) : np2a_f80_snan(a);
        if (x != ref || softfloat_exceptionFlags != flags) {
            fprintf(stderr, "x87 compare %u: %04x:%016" PRIx64 " vs %04x:%016" PRIx64
                    " -> %u (%02x), expected %u (%02x)\n",
                    op, a.signExp, a.signif, b.signExp, b.signif, x, softfloat_exceptionFlags, ref, flags);
            exit(1);
        }
    }
}

static void pair(F80 a, F80 b)
{
    comparisons(a, b);
    conversions(a, b.signif ^ ((uint64_t)(b.signExp >> 15) << 63));
#ifdef NP2A_TEST_MPFR
    set(lhs, a);
    set(rhs, b);
#endif
    if (np2a_f80_normal(a) && np2a_f80_normal(b)) {
        unsigned initial = (compared & 1) ? softfloat_flag_inexact : 0;
        softfloat_exceptionFlags = initial;
        int expected = extF80_eq(a, b) ? 0 : extF80_lt(a, b) ? -1 : 1;
        int order = np2a_f80_normal_order(a, b);
        if (order != expected || softfloat_exceptionFlags != initial) {
            fprintf(stderr, "x87 normal order: %04x:%016" PRIx64 " vs %04x:%016" PRIx64
                    " -> %d, expected %d\n", a.signExp, a.signif, b.signExp, b.signif, order, expected);
            exit(1);
        }
#ifdef NP2A_TEST_MPFR
        int exact = mpfr_cmp(lhs, rhs);
        if (order != (exact > 0) - (exact < 0)) {
            fprintf(stderr, "x87 normal order differs from MPFR\n");
            exit(1);
        }
#endif
        ++compared;
    }
    for (unsigned op = ADD; op <= SQRT; ++op) {
        unsigned initial = (checked & 1) ? softfloat_flag_infinite : 0;
        softfloat_exceptionFlags = initial;
        F80 ref = op == ADD ? extF80_add(a, b) : op == SUB ? extF80_sub(a, b)
                : op == MUL ? extF80_mul(a, b) : op == DIV ? extF80_div(a, b)
                : extF80_sqrt(a);
        unsigned expected = softfloat_exceptionFlags;
        softfloat_exceptionFlags = initial;
        F80 x = op <= SUB ? np2a_f80_add(a, b, op == SUB) : op == MUL ? np2a_f80_mul(a, b)
              : op == DIV ? np2a_f80_div(a, b) : np2a_f80_sqrt(a);
        match("SoftFloat", op, a, b, x, softfloat_exceptionFlags, ref, expected);
#ifdef NP2A_TEST_MPFR
        oracle(op, a, b, x, softfloat_exceptionFlags, initial);
#endif
        ++checked;
    }
}

// Probe guard, round and sticky bits independently. The high word is
// normalized. Check both retained parities, a carry into the exponent,
// and the two exponent boundaries where SoftFloat must still take over.
static uint64_t packed;
static void packing(void)
{
    static const int exponents[] = {0, 1, 0x3fff, 0x7ffd, 0x7ffe, 0x7fff};
    static const uint64_t tails[] = {0, 1, NP2A_F80_ONE - 1, NP2A_F80_ONE, NP2A_F80_ONE + 1, UINT64_MAX};
    unsigned precision = extF80_roundingPrecision;
    unsigned shift = precision == 80 ? 0 : precision == 64 ? 11 : 40;
    uint64_t unit = UINT64_C(1) << shift;
    uint64_t retained[] = {NP2A_F80_ONE, NP2A_F80_ONE + unit, -2 * unit, -unit};
    uint64_t low[] = {0, 1, (unit / 2) - 1, unit / 2, (unit / 2) + 1, unit - 1};
    for (unsigned sign = 0; sign < 2; ++sign)
    for (unsigned e = 0; e < sizeof(exponents)/sizeof(*exponents); ++e)
    for (unsigned i = 0; i < sizeof(retained)/sizeof(*retained); ++i)
    for (unsigned j = 0; j < (shift ? sizeof(low)/sizeof(*low) : 1); ++j)
    for (unsigned k = 0; k < sizeof(tails)/sizeof(*tails); ++k) {
        int exp = exponents[e];
        uint64_t sig = retained[i] | low[j], tail = tails[k];
        unsigned initial = (packed & 1) ? softfloat_flag_invalid : 0;
        softfloat_exceptionFlags = initial;
        F80 ref = softfloat_roundPackToExtF80(sign, exp, sig, tail, precision);
        unsigned expected = softfloat_exceptionFlags;
        softfloat_exceptionFlags = initial;
        F80 x = np2a_f80_pack(sign, exp, sig, tail);
        match("packing", PACK, (F80){sig, exp | (sign << 15)}, (F80){tail, 0},
              x, softfloat_exceptionFlags, ref, expected);
        ++packed;
    }
}

static void edges(void)
{
    static const uint16_t exps[] = { 0, 1, 2, 0x3ffe, 0x3fff, 0x4000, 0x7ffd, 0x7ffe, 0x7fff };
    static const uint64_t bits[] = {
        0, 1, NP2A_F80_ONE - 1, NP2A_F80_ONE, NP2A_F80_ONE + 1, NP2A_F80_ONE + 2,
        NP2A_F80_ONE + 1024, NP2A_F80_ONE + (UINT64_C(1) << 39),
        UINT64_C(0xc000000000000000), UINT64_MAX - 1, UINT64_MAX
    };
    for (unsigned i = 0; i < sizeof(exps)/sizeof(*exps); ++i)
        for (unsigned j = 0; j < sizeof(bits)/sizeof(*bits); ++j)
            for (unsigned k = 0; k < sizeof(bits)/sizeof(*bits); ++k) {
                F80 a = {bits[j], exps[i]}, b = {bits[k], 0x3fff};
                pair(a, b);
                pair(b, a);
                b.signExp = a.signExp | 0x8000;
                pair(a, b);
            }
    // Stores around binary32/64 exponent limits and signed integer thresholds.
    static const uint16_t limits[] = {0x3c00,0x3c01,0x3f80,0x3f81,0x400d,0x400e,
                                      0x401d,0x401e,0x403d,0x403e,0x407d,0x407e,0x43fd,0x43fe};
    for (unsigned i = 0; i < sizeof(limits)/sizeof(*limits); ++i)
        for (unsigned j = 0; j < sizeof(bits)/sizeof(*bits); ++j) {
            conversions((F80){bits[j], limits[i]}, bits[j]);
            conversions((F80){bits[j], limits[i] | 0x8000}, ~bits[j]);
        }
    // Neighbours of halfway points for all three precisions, including
    // carry out, opposite signs and cancellation across a binade.
    for (int d = 0; d <= 66; ++d)
        for (int i = -3; i <= 3; ++i)
            for (int j = -2; j <= 2; ++j) {
                F80 a = {NP2A_F80_ONE + i, 0x3fff};
                if (i < 0) { a.signif = (uint64_t)i; --a.signExp; }
                F80 b = {NP2A_F80_ONE + j, 0x3fff - d};
                if (j < 0) { b.signif = (uint64_t)j; --b.signExp; }
                pair(a, b);
                a.signExp |= 0x8000;
                pair(b, a);
            }
}

// Force the two aligned words just below, at and just above a carry.
// Also place the low word immediately around half a unit. A carry
// shifts the low bit of the upper word into the rounding position.
static uint64_t aligned;
static void carry_boundaries(void)
{
    for (unsigned shift = 1; shift <= 63; ++shift)
    for (int low = -1; low <= 1; ++low)
    for (int high = -1; high <= 1; ++high) {
        uint64_t small = NP2A_F80_ONE + (UINT64_C(1) << (shift - 1)) + low;
        uint64_t large = -(small >> shift) + high;
        if (!(large >> 63)) continue;
        for (unsigned sign = 0; sign < 2; ++sign) {
            F80 a = {large, 0x3fff | (sign << 15)};
            F80 b = {small, (0x3fff - shift) | (sign << 15)};
            pair(a, b);
            pair(b, a);
            b.signExp ^= 0x8000;
            pair(a, b);
            pair(b, a);
            aligned += 4;
        }
    }
}

// Construct radicands on either side of sqrt rounding thresholds.
// For precision 64 the exact midpoint squared is q*q + q + 1/4.
// At reduced precision the midpoint itself fits in 64 bits.
static void sqrt_boundaries(void)
{
    unsigned shift = extF80_roundingPrecision == 32 ? 40 : extF80_roundingPrecision == 64 ? 11 : 0;
    uint64_t unit = UINT64_C(1) << shift;
    for (unsigned i = 0; i < 4096; ++i) {
        uint64_t q = (next() | NP2A_F80_ONE) & ~(unit - 1);
        uint64_t mid = q + (unit >> 1);
        __uint128_t square = (__uint128_t)mid * mid + (shift ? 0 : q);
        unsigned large = square >> 127;
        F80 a = {square >> (63 + large), 0x3fff + large};
        F80 b = {q, 0x3fff};
        pair(a, b);
        if (++a.signif == 0) { a.signif = NP2A_F80_ONE; ++a.signExp; }
        pair(a, b);
    }
}

// A different host rounding mode may change the estimate, never the
// guest answer. Check preservation of sticky FPSR flags and a caller
// that enables the inexact trap (where the implementation permits it).
static void host_environment(void)
{
#if defined(__APPLE__) && defined(__aarch64__)
    uint64_t old, flags;
    __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(old), "=r"(flags) :: "memory");
    for (unsigned i = 0; i < 8; ++i) {
        uint64_t ctrl = ((uint64_t)(i & 3) << 22) | ((uint64_t)(i >> 2) << 12);
        uint64_t status = i & 1 ? 0x08000005 : 0;
        for (unsigned j = 0; j < 4096; ++j) {
            F80 a = {j < 4 ? (j & 1 ? UINT64_MAX : NP2A_F80_ONE) : next() | NP2A_F80_ONE,
                     (uint16_t)(0x3fff + ((j >> 1) & 1))};
            softfloat_exceptionFlags = 0;
            F80 ref = extF80_sqrt(a);
            unsigned expected = softfloat_exceptionFlags;
            softfloat_exceptionFlags = 0;
            uint64_t entry, before, exit, after;
            __asm__ volatile("msr fpcr, %2\nmsr fpsr, %3\nmrs %0, fpcr\nmrs %1, fpsr"
                             : "=&r"(entry), "=&r"(before) : "r"(ctrl), "r"(status) : "memory");
            F80 x = np2a_f80_sqrt(a);
            __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr\nmsr fpcr, %2\nmsr fpsr, %3"
                             : "=&r"(exit), "=&r"(after) : "r"(old), "r"(flags) : "memory");
            if (entry != exit || before != after) abort();
            match("host FPCR", SQRT, a, a, x, softfloat_exceptionFlags, ref, expected);
        }
    }
#endif
}

int main(int argc, char **argv)
{
    char *end = NULL;
    unsigned long n = argc == 2 ? strtoul(argv[1], &end, 10) : 65536;
    if (argc > 2 || !n || n > 10000000 || (end && *end)) {
        fprintf(stderr, "usage: %s [pairs per mode, 1..10000000]\n", argv[0]);
        return 2;
    }
#ifdef NP2A_TEST_MPFR
    mpfr_inits2(64, lhs, rhs, dst, (mpfr_ptr)0);
    static const mpfr_rnd_t rounding[] = {MPFR_RNDN, MPFR_RNDZ, MPFR_RNDD, MPFR_RNDU};
#endif
    host_environment();
    static const uint8_t precision[] = {80, 64, 32};
    for (unsigned p = 0; p < 3; ++p) {
        extF80_roundingPrecision = precision[p];
        for (unsigned rc = 0; rc < 4; ++rc) {
            softfloat_roundingMode = rc;
#ifdef NP2A_TEST_MPFR
            rnd = rounding[rc];
            mpfr_set_prec(dst, p == 0 ? 64 : p == 1 ? 53 : 24);
#endif
            zeros();
            packing();
            store_rounding();
            edges();
            carry_boundaries();
            sqrt_boundaries();
            for (unsigned long i = 0; i < n; ++i) {
                F80 a = {next() | NP2A_F80_ONE, next() & 0xffff};
                F80 b = {next() | NP2A_F80_ONE, next() & 0xffff};
                if (i & 1) {
                    a.signExp = (a.signExp & 0x8000) | (0x3fc0 + next() % 128);
                    b.signExp = (b.signExp & 0x8000) | (0x3fc0 + next() % 128);
                }
                if (i % 5 == 0) b.signif &= UINT64_C(0xffffffff00000000);
                if (i % 7 == 0) b.signExp = a.signExp;
                if (i % 11 == 0) b.signif = a.signif;
                pair(a, b);
            }
        }
    }
    puts("x87: signed zeros and two-word normalization OK");
    printf("x87: %" PRIu64 " rounding boundaries and flags match\n", packed);
    printf("x87: %" PRIu64 " aligned operand pairs and flags match\n", aligned);
    printf("x87: %" PRIu64 " store rounding boundaries and flags match\n", stores);
    printf("x87: %" PRIu64 " normal comparisons and flags match\n", compared);
    printf("x87: %" PRIu64 " SoftFloat conversions and flags match\n", converted);
    printf("x87: %" PRIu64 " SoftFloat results and flags match (3 precisions x 4 rounding modes)\n", checked);
#ifdef NP2A_TEST_MPFR
    printf("x87: %" PRIu64 " independent MPFR results and flags match\n", independent);
    mpfr_clears(lhs, rhs, dst, (mpfr_ptr)0);
#endif
    return 0;
}
