// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Portable SSE arithmetic. The x87 and SSE control words are independent,
// even if both paths use the same SoftFloat library on the machine thread.
#include "floating.h"
#include <i386c/ia32/instructions/fpu/softfloat3/softfloat.h>

typedef struct {
    uint64_t sign, inf, quiet, fraction;
} Format;

static const Format single = {
    0x80000000u, 0x7f800000u, 0x00400000u, 0x007fffffu
};
static const Format dbl = {
    UINT64_C(0x8000000000000000), UINT64_C(0x7ff0000000000000),
    UINT64_C(0x0008000000000000), UINT64_C(0x000fffffffffffff)
};

static inline bool subnormal(uint64_t x, Format f)
{
    return !(x & f.inf) && (x & f.fraction);
}

static inline uint64_t input(uint64_t x, Format f, uint32_t csr)
{
    return (csr & RSF_DAZ) && !(x & f.inf) ? x & f.sign : x;
}

static inline bool nan_bits(uint64_t x, Format f) { return (x & ~f.sign) > f.inf; }
static inline bool snan_bits(uint64_t x, Format f) { return nan_bits(x, f) && !(x & f.quiet); }

static inline int compare(uint64_t a, uint64_t b, Format f)
{
    if (a == b || !((a | b) & ~f.sign)) return 0;
    if ((a ^ b) & f.sign) return (a & f.sign) ? -1 : 1;
    return (a < b) != !!(a & f.sign) ? -1 : 1;
}

static inline uint64_t arithmetic(uint64_t a, uint64_t b, unsigned op, unsigned w)
{
    if (w == 4) {
        sw_float32_t x = { (uint32_t)a }, y = { (uint32_t)b };
        switch (op) {
        case RSF_ADD: return f32_add(x, y).v;
        case RSF_SUB: return f32_sub(x, y).v;
        case RSF_MUL: return f32_mul(x, y).v;
        case RSF_DIV: return f32_div(x, y).v;
        default:      return f32_sqrt(y).v;
        }
    }
    sw_float64_t x = { a }, y = { b };
    switch (op) {
    case RSF_ADD: return f64_add(x, y).v;
    case RSF_SUB: return f64_sub(x, y).v;
    case RSF_MUL: return f64_mul(x, y).v;
    case RSF_DIV: return f64_div(x, y).v;
    default:      return f64_sqrt(y).v;
    }
}

static inline uint32_t finish(uint64_t *result, Format f, uint32_t csr)
{
    unsigned raw = softfloat_exceptionFlags;
    uint32_t flags = (raw & softfloat_flag_invalid) ? RSF_IE : 0;
    if (raw & softfloat_flag_infinite) flags |= RSF_ZE;
    if (raw & softfloat_flag_inexact) flags |= RSF_PE;
    if (raw & softfloat_flag_overflow) flags |= RSF_OE;
    bool tiny = (raw & softfloat_flag_underflow) || subnormal(*result, f);
    // With UM clear even an exact tiny result faults. With UM set and
    // FTZ on, flush exact tiny results too and report loss of precision.
    if (tiny && !(csr & (RSF_UE << 7))) flags |= RSF_UE;
    else if (tiny && (csr & RSF_FTZ)) {
        *result &= f.sign;
        flags |= RSF_UE | RSF_PE;
    } else if (raw & softfloat_flag_underflow) flags |= RSF_UE;
    return flags;
}

// Exponent clamping forces SoftFloat's inexact bit even on an exact
// multiplication by a power of two. An unmasked x86 range exception
// needs the rounding bit of the significand before that clamping.
static uint64_t significand(uint64_t value, Format f)
{
    uint64_t bits = value & f.fraction;
    if (!(value & f.inf)) {
        // A range exception on MUL/DIV implies both operands are finite
        // and nonzero. Normalize a subnormal without any host FP work.
        while (bits && bits <= f.fraction) bits <<= 1;
    }
    return (bits & f.fraction) | ((f.inf >> 1) & f.inf);
}

static bool inexact_significand(uint64_t a, uint64_t b, unsigned op, unsigned w, Format f)
{
    if (op == RSF_MUL || op == RSF_DIV) {
        // Strip powers of two independently. The product or quotient
        // now lies between 0.5 and 4, with exactly the same precision.
        a = significand(a, f);
        b = significand(b, f);
    } else {
        // ADD/SUB can overflow, but cancellation can only make exact
        // subnormals. Scale both inputs down by one exponent step.
        uint64_t unit = f.fraction + 1;
        if ((a & f.inf) <= unit || (b & f.inf) <= unit) return true;
        a -= unit;
        b -= unit;
    }
    softfloat_exceptionFlags = 0;
    (void)arithmetic(a, b, op, w);
    return (softfloat_exceptionFlags & softfloat_flag_inexact) != 0;
}

static uint64_t lane(uint64_t a, uint64_t b, unsigned op, unsigned w, uint32_t csr, uint32_t *all)
{
    Format f = w == 4 ? single : dbl;
    a = op == RSF_SQRT ? 0 : input(a, f, csr);
    b = input(b, f, csr);
    bool minmax = op == RSF_MIN || op == RSF_MAX;
    if (nan_bits(a, f) || nan_bits(b, f)) {
        // The 8086 specialization used for x87 prefers a large payload.
        // SSE prefers the first NaN. MIN/MAX forward the second operand
        // unchanged, even if it is signaling or zero with a different sign.
        if (minmax || snan_bits(a, f) || snan_bits(b, f)) *all |= RSF_IE;
        return minmax ? b : ((nan_bits(a, f) ? a : b) | f.quiet);
    }
    uint32_t denorm = (subnormal(a, f) || subnormal(b, f)) ? RSF_DE : 0;
    if (minmax) {
        *all |= denorm;
        int order = compare(a, b, f);
        return (op == RSF_MIN ? order < 0 : order > 0) ? a : b;
    }
    softfloat_exceptionFlags = 0;
    uint64_t result = arithmetic(a, b, op, w);
    uint32_t flags = finish(&result, f, csr);
    if ((flags & RSF_PE) && (flags & ~(csr >> 7) & (RSF_OE | RSF_UE)) &&
        !inexact_significand(a, b, op, w, f)) flags &= ~RSF_PE;
    if (!(flags & (RSF_IE | RSF_ZE))) flags |= denorm;
    *all |= flags;
    return result;
}

static const uint8_t rounding[] = {
    softfloat_round_near_even, softfloat_round_min, softfloat_round_max, softfloat_round_minMag
};

uint32_t rs_fp_soft(RSFloat *dst, const RSFloat *src, unsigned op,
                    unsigned width, bool scalar, uint32_t csr)
{
    uint_fast8_t saved_round = softfloat_roundingMode, saved_flags = softfloat_exceptionFlags;
    softfloat_roundingMode = rounding[(csr >> 13) & 3];
    uint32_t flags = 0;
    for (unsigned i = 0; i < (scalar ? 1 : 16 / width); ++i) {
        if (width == 4) dst->d[i] = (uint32_t)lane(dst->d[i], src->d[i], op, 4, csr, &flags);
        else dst->q[i] = lane(dst->q[i], src->q[i], op, 8, csr, &flags);
    }
    softfloat_roundingMode = saved_round;
    softfloat_exceptionFlags = saved_flags;
    return rs_fp_prioritize(flags, csr);
}

// Both sources are read from the pre-instruction state, even for HADD
// with the same register twice. Keep each intermediate in the requested
// format. A fused multiply-add or a running sum seeded with +0 changes
// rounding, signed zero and the exceptions visible in MXCSR.
uint32_t rs_fp_horizontal(RSFloat *dst, const RSFloat *src, unsigned op,
                          unsigned width, unsigned mask, uint32_t csr)
{
    uint_fast8_t saved_round = softfloat_roundingMode, saved_flags = softfloat_exceptionFlags;
    softfloat_roundingMode = rounding[(csr >> 13) & 3];
    uint32_t flags = 0;
    unsigned n = 16 / width;
    uint64_t input[8], result[4];
    for (unsigned i = 0; i < n; i++) {
        input[i] = width == 4 ? dst->d[i] : dst->q[i];
        input[i+n] = width == 4 ? src->d[i] : src->q[i];
    }
    if (op == RSF_DOT) {
        // Input mask suppresses even signaling NaNs. Output selection
        // only happens after the adjacent pairs have been reduced.
        for (unsigned i = 0; i < n; i++)
            result[i] = (mask & (16u << i))
                ? lane(input[i], input[i+n], RSF_MUL, width, csr, &flags) : 0;
        for (unsigned count = n; count > 1; count /= 2)
            for (unsigned i = 0; i < count / 2; i++)
                result[i] = lane(result[2*i], result[2*i+1], RSF_ADD, width, csr, &flags);
        uint64_t sum = result[0];
        for (unsigned i = 0; i < n; i++) result[i] = (mask >> i) & 1 ? sum : 0;
    } else {
        for (unsigned i = 0; i < n; i++) {
            bool alt = op == RSF_ADDSUB;
            unsigned a = alt ? i : 2*i, b = alt ? i+n : a+1;
            bool subtract = alt ? !(i & 1) : op == RSF_HSUB;
            result[i] = lane(input[a], input[b], subtract ? RSF_SUB : RSF_ADD, width, csr, &flags);
        }
    }
    for (unsigned i = 0; i < n; i++) {
        if (width == 4) dst->d[i] = (uint32_t)result[i];
        else dst->q[i] = result[i];
    }
    softfloat_roundingMode = saved_round;
    softfloat_exceptionFlags = saved_flags;
    return rs_fp_prioritize(flags, csr);
}

uint32_t rs_fp_compare(RSFloat *dst, const RSFloat *src, unsigned width,
                       bool scalar, unsigned predicate, uint32_t csr)
{
    Format f = width == 4 ? single : dbl;
    uint32_t flags = 0;
    bool signalling = predicate < 8 ? ((0x66u >> predicate) & 1) : predicate == RSF_SIGNAL;
    for (unsigned i = 0; i < (scalar ? 1 : 16 / width); ++i) {
        uint64_t a = input(width == 4 ? dst->d[i] : dst->q[i], f, csr);
        uint64_t b = input(width == 4 ? src->d[i] : src->q[i], f, csr);
        bool unordered = nan_bits(a, f) || nan_bits(b, f);
        if (unordered) {
            if (signalling || snan_bits(a, f) || snan_bits(b, f)) flags |= RSF_IE;
        } else if (subnormal(a, f) || subnormal(b, f)) flags |= RSF_DE;
        int cmp = compare(a, b, f);
        if (predicate >= 8) {
            dst->d[0] = unordered ? 0x45 : cmp < 0 ? 1 : cmp == 0 ? 0x40 : 0;
            break;
        }
        bool result;
        switch (predicate & 3) {
        case 0: result = !unordered && cmp == 0; break;
        case 1: result = !unordered && cmp <  0; break;
        case 2: result = !unordered && cmp <= 0; break;
        default: result = unordered; break;
        }
        result ^= !!(predicate & 4);
        if (width == 4) dst->d[i] = result ? UINT32_MAX : 0;
        else dst->q[i] = result ? UINT64_MAX : 0;
    }
    return flags;
}

uint32_t rs_fp_convert(RSFloat *dst, const RSFloat *src, RSConversion op, uint32_t csr)
{
    uint_fast8_t saved_round = softfloat_roundingMode, saved_flags = softfloat_exceptionFlags;
    unsigned rc = op.rc & RSF_CURRENT ? csr >> 13 : op.rc;
    softfloat_roundingMode = rounding[rc & 3];
    uint32_t flags = 0;
    bool exact = !(op.rc & 8);
    // Capture sources once. The source and destination may alias and
    // even use different lane widths.
    RSFloat in = *src;
    if (op.lanes == 2 && op.to != RSF_F64) dst->q[1] = 0;
    for (unsigned i = 0; i < op.lanes; ++i) {
        Format f = op.from == RSF_F64 ? dbl : single;
        uint64_t bits = op.from == RSF_F64 ? in.q[i] : in.d[i];
        if (op.from != RSF_I32) bits = input(bits, f, csr);
        softfloat_exceptionFlags = 0;
        sw_float32_t x = {(uint32_t)bits};
        sw_float64_t y = {bits};
        uint64_t result;
        if (op.from == RSF_I32) {
            int32_t value = (int32_t)(uint32_t)bits;
            result = op.to == RSF_F32 ? i32_to_f32(value).v : i32_to_f64(value).v;
        } else if (op.to == RSF_I32) {
            result = op.from == RSF_F32
                ? (uint32_t)f32_to_i32(x, softfloat_roundingMode, true)
                : (uint32_t)f64_to_i32(y, softfloat_roundingMode, true);
        } else if (op.from == op.to) {
            result = op.to == RSF_F32
                ? f32_roundToInt(x, softfloat_roundingMode, exact).v
                : f64_roundToInt(y, softfloat_roundingMode, exact).v;
        } else {
            if (subnormal(bits, f)) flags |= RSF_DE;
            result = op.to == RSF_F32 ? f64_to_f32(y).v : f32_to_f64(x).v;
        }
        if (op.to == RSF_I32) {
            if (softfloat_exceptionFlags & softfloat_flag_invalid) flags |= RSF_IE;
            else if (softfloat_exceptionFlags & softfloat_flag_inexact) flags |= RSF_PE;
        } else {
            uint32_t lane_flags = finish(&result, op.to == RSF_F32 ? single : dbl, csr);
            if (op.from == RSF_F64 && op.to == RSF_F32 &&
                (lane_flags & ~(csr >> 7) & (RSF_OE | RSF_UE)) &&
                !(significand(bits, dbl) & ((1u << 29) - 1))) lane_flags &= ~RSF_PE;
            flags |= lane_flags;
        }
        if (op.to == RSF_F64) dst->q[i] = result;
        else dst->d[i] = (uint32_t)result;
    }
    softfloat_roundingMode = saved_round;
    softfloat_exceptionFlags = saved_flags;
    return rs_fp_prioritize(flags, csr);
}
