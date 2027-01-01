// D3D8/9 packed depth and stencil. Shared by CPU and Metal.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_DEPTH_CODE
#define RS8_DEPTH_CODE(...) __VA_ARGS__
#define DS_COMPARE rs8_compare
#define DS_PRECISE _Pragma("clang fp contract(off)")
static inline unsigned rs8_depth_bits(float value)
{
    unsigned bits;
    __builtin_memcpy(&bits, &value, sizeof(bits));
    return bits;
}
#define DS_BITS(x) rs8_depth_bits(x)
#define DS_TABLE const unsigned char *table
#define DS_TEMPLATE
#define DS_KNOT(i) table[i]
#define DS_FMA fmaf
#define DS_EXP expf
static inline float rs8_fog_float(unsigned bits)
{
    float value;
    __builtin_memcpy(&value, &bits, sizeof value);
    return value;
}
#define DS_FLOAT(x) rs8_fog_float(x)
#else
#define DS_PRECISE
#define DS_BITS(x) as_type<uint>(x)
#define DS_TABLE T &table
#define DS_TEMPLATE template<class T>
#define DS_KNOT(i) ((table[(i) >> 2] >> (8 * ((i) & 3))) & 255)
#define DS_FMA fma
#define DS_EXP exp
#define DS_FLOAT(x) as_type<float>(x)
#endif
RS8_DEPTH_CODE(
// Rounded edge weights need not sum to one. Interpolate differences
// from the smallest vertex Z to keep constant planes exact and avoid
// subtracting large, nearly equal numbers close to the near plane.
static inline float rs8_depth_plane(float a, float b, float c, float u, float v, float w)
{
    DS_PRECISE
    if (a <= b && a <= c) return a + ((b-a)*v + (c-a)*w);
    if (b <= c) return b + ((a-b)*u + (c-b)*w);
    return c + ((a-c)*u + (b-c)*v);
}

// The Glide DLL passes a linear FBI interpolant scaled by 2^-16.
// Convert 1/W only after interpolation, independently of TMU0 and TMU1.
static inline unsigned rs8_glide_w(float q)
{
    if (q >= 1.f || q < 0.f) return 0;
    if (!(q >= 1.f / 65536.f)) return 65535;
    unsigned bits = DS_BITS(q);
    unsigned code = (127u - (bits >> 23)) * 4096u - ((bits >> 11) & 4095u);
    return code > 65535 ? 65535 : code;
}

// Use the same logarithmic W as D16. Bits 15..10 select one of
// 64 knots and bits 9..2 blend to the next. Interpolate the actual
// API bytes so steep or decreasing user tables do not wrap.
DS_TEMPLATE
static inline unsigned rs8_glide_density(unsigned fog, float plane, DS_TABLE)
{
    if ((fog & 3) == 2) {
        unsigned w = rs8_glide_w(plane), i = w >> 10, k = (w >> 2) & 255;
        if (i == 63) return DS_KNOT(63);
        return (DS_KNOT(i) * (256 - k) + DS_KNOT(i+1) * k) >> 8;
    }
    if ((fog & 3) == 3) plane *= 1.f / 256.f;
    return !(plane > 0.f) ? 0u : plane >= 255.f ? 255u : (unsigned)plane;
}

// The FBI adds one to the eight-bit factor, then drops the fractional
// bits of the result. ADD2 suppresses fog colour, MULT2 suppresses input.
static inline float rs8_glide_fog_channel(unsigned fog, unsigned density, float src, unsigned color)
{
    unsigned input = (fog & 0x100) || !(src > 0.f) ? 0 :
                     src >= 1.f ? 255 : (unsigned)(src * 255.f + .5f);
    unsigned tint = (fog & 0x200) ? 0 : (color & 255);
    unsigned value = (input * (255 - density) + tint * (density + 1)) >> 8;
    return (float)value * (1.f / 255.f);
}

// exp(-t + correction) for 0 <= t <= 87. The correction is a
// low part of the exponent, small enough for a first-order adjustment.
static inline float rs8_exp_negative(float t, float correction)
{
    DS_PRECISE
    // exp(-t) = 2^-n * exp(r), |r| <= ln(2)/2. Split ln(2)
    // so that the high product is exact for all n through 126.
    unsigned n = (unsigned)(t * 0x1.715476p0f + .5f);
    float hi = (float)n * 0x1.62e4p-1f - t;
    float r = DS_FMA((float)n, 0x1.7f7d1cp-20f, hi);
    float rest = DS_FMA((float)n, 0x1.7f7d1cp-20f, hi - r);
    // Eleventh-degree Taylor expansion. Keep the rounding error
    // of the final coefficients and operations. The residual
    // of r contributes rest * exp(r) to first order.
    float p = DS_FMA(r, 1.f/39916800.f, 1.f/3628800.f);
    p = DS_FMA(r, p, 1.f/362880.f);
    p = DS_FMA(r, p, 1.f/40320.f);
    p = DS_FMA(r, p, 1.f/5040.f);
    p = DS_FMA(r, p, 1.f/720.f);
    p = DS_FMA(r, p, 1.f/120.f);
    float q = DS_FMA(r, p, 1.f/24.f);
    float qerr = DS_FMA(r, p, 1.f/24.f - q) - 0x1.555556p-30f;
    float x = DS_FMA(r, q, 1.f/6.f);
    float tail = DS_FMA(r, qerr, DS_FMA(r, q, 1.f/6.f - x) - 0x1.555556p-28f);
    float y = DS_FMA(r, x, .5f);
    float error = DS_FMA(r, tail, DS_FMA(r, x, .5f - y));
    float z = DS_FMA(r, y, 1.f);
    error = DS_FMA(r, error, DS_FMA(r, y, 1.f - z));
    float value = DS_FMA(r, z, 1.f);
    error = DS_FMA(r, error, DS_FMA(r, z, 1.f - value));
    float result = value + DS_FMA(rest + correction, value, error);
    return result * DS_FLOAT((127u - n) << 23);
}

// Native exponentials can disagree by a float step at an 8-bit
// fog transition. Use the same arithmetic for vertex and pixel fog.
static inline float rs8_fog_exp(float t)
{
    if (!(t >= 0.f) || t > 87.f) return DS_EXP(-t);
    return rs8_exp_negative(t, 0.f);
}

// Pixel fog takes the viewport Z before bias or shader depth writes,
// or eye-space W reconstructed from interpolated RHW. It does not
// depend on the depth test, the active samplers or the vertex colour.
static inline float rs8_pixel_fog(unsigned mode, unsigned first, unsigned last, unsigned density,
                                  float z, float rhw)
{
    DS_PRECISE
    float d = (mode & 4) ? (rhw > 1.e-18f ? 1.f / rhw : 1.e18f) : z;
    if ((mode & 3) == 3) {
        float end = DS_FLOAT(last), span = end - DS_FLOAT(first);
        if (span == 0.f) return d < end ? 1.f : 0.f;
        float t = (end - d) / span;
        return !(t > 0.f) ? 0.f : t >= 1.f ? 1.f : t;
    }
    float t = d * DS_FLOAT(density);
    if ((mode & 3) == 2) t *= t;
    return !(t > 0.f) ? 1.f : rs8_fog_exp(t);
}

static inline unsigned rs8_glide_depth(float plane, unsigned mode, unsigned level)
{
    float value = plane * 65536.f;
    unsigned depth = !(mode & 1) ? rs8_glide_w(value) :
                     !(value > 0.f) ? 0 : value >= 65535.f ? 65535 : (unsigned)value;
    if ((mode & 7) >= 3) return depth;
    int biased = (int)depth + (int)(level ^ 32768u) - 32768;
    return biased < 0 ? 0u : biased > 65535 ? 65535u : (unsigned)biased;
}

// H5 full-colour Z is in 24-bit window units. For W, model a
// four-bit exponent with twenty fraction bits. This precision is
// provisional and never changes the D16 or fog-table path.
static inline unsigned rs8_glide_w24(float q)
{
    if (q >= 1.f || q < 0.f) return 0;
    if (!(q >= 1.f / 65536.f)) return 0xffffff;
    unsigned bits = DS_BITS(q);
    unsigned code = (127u - (bits >> 23)) * 0x100000u - ((bits >> 3) & 0xfffffu);
    return code > 0xffffff ? 0xffffff : code;
}

static inline unsigned rs8_glide_depth24(float plane, unsigned mode, unsigned level)
{
    float value = plane * 16777216.f;
    unsigned depth = !(mode & 1) ? rs8_glide_w24(value) :
                     !(value > 0.f) ? 0 : value >= 16777215.f ? 0xffffff : (unsigned)value;
    if ((mode & 7) >= 3) return depth;
    int biased = (int)depth + (int)(level ^ 0x800000u) - 0x800000;
    return biased < 0 ? 0u : biased > 0xffffff ? 0xffffffu : (unsigned)biased;
}

static inline unsigned rs8_depth_ref(unsigned depth, unsigned mode, unsigned level)
{
    return (mode & 7) >= 3 ? level : depth;
}

static inline unsigned rs8_z_unorm16(float z, unsigned levels)
{
    if (!(z > 0.f)) return 0;
    if (z >= 1.f) return levels - 1;
    // Round z*(2^n - 1) once. A float multiply can move a value
    // just below a half code onto the tie. Split z*2^n instead.
    float scaled = z * (float)levels;
    unsigned whole = (unsigned)scaled;
    float fraction = scaled - (float)whole;
    // Compare fraction - z with +/-0.5 without rounding a small z
    // away. The lower threshold matters only when z is above 0.5.
    return whole + (fraction - .5f >= z) - (fraction + .5f < z);
}

static inline unsigned rs8_z(float z) { return rs8_z_unorm16(z, 65536u); }
static inline unsigned rs8_z15(float z) { return rs8_z_unorm16(z, 32768u); }

static inline unsigned rs8_z32f(float z)
{
    unsigned bits = DS_BITS(z);
    if (bits > 0x7f800000u) return 0; // Negative (including -0) or NaN.
    return bits > 0x3f800000u ? 0x3f800000u : bits;
}

static inline unsigned rs8_plane32f(float value, float bias, unsigned far_plane)
{
    DS_PRECISE
    return rs8_z32f(far_plane ? 1.f - (value - bias) : value + bias);
}

// D24FS8 stores the clamped depth as unsigned 20e4 in the high
// 24 bits. Use bias 15 (1.0 = 0xf00000) and round to nearest even
// once, including subnormals down to 2^-34. The input is a finite,
// nonnegative IEEE word from rs8_z32f or rs8_plane32f.
static inline unsigned rs8_pack20e4(unsigned bits)
{
    if (bits <= 0x2e000000u) return 0; // halfway to the first subnormal
    unsigned exponent = bits >> 23;
    unsigned shift = exponent < 113 ? 116 - exponent : 3;
    unsigned value = exponent < 113 ? 0x800000u | (bits & 0x7fffffu) : bits - (112u << 23);
    return (value + (1u << (shift - 1)) - 1 + ((value >> shift) & 1u)) >> shift;
}

static inline unsigned rs8_z24(float z)
{
    if (!(z > 0.f)) return 0;
    if (z >= 1.f) return 0xffffff;
    // Round z*(2^24-1) once. A float multiply followed by +0.5
    // skips odd codes in the upper half and can overflow at 1.0.
    float scaled = z * 16777216.f;
    unsigned whole = (unsigned)scaled;
    float delta = (scaled - (float)whole) - z;
    return whole + (delta >= .5f) - (delta < -.5f);
}

// TwoSum recovers the part lost when adding two floats, even when
// the two contributions to a slope have opposite signs.
static inline float rs8_depth_error(float x, float y, float sum)
{
    DS_PRECISE
    float part = sum - x;
    return (x - (sum - part)) + (y - part);
}

// Round z*(2^32-1) once, with ties towards the larger Z. The
// predecessor of 1 scales to 0xffffff00, so the cast cannot wrap.
static inline unsigned rs8_z32u(float z)
{
    DS_PRECISE
    if (!(z > 0.f)) return 0;
    if (z >= 1.f) return ~0u;
    float scaled = z * 0x1p32f;
    unsigned base = (unsigned)scaled;
    float fraction = scaled - (float)base;
    return base + (fraction - .5f >= z) - (fraction + .5f < z);
}

// Keep the low part of a depth bias. Near 1, adding a one-code
// offset to the binary32 plane directly would lose it entirely.
static inline unsigned rs8_plane32u(float value, float bias, unsigned far_plane)
{
    DS_PRECISE
    float b = far_plane ? -bias : bias;
    float high = value + b;
    if (!(high > 0.f)) return far_plane ? ~0u : 0u;
    if (high > 1.f) return far_plane ? 0u : ~0u;
    float low = rs8_depth_error(value, b, high);
    if (low == 0.f) {
        unsigned z = rs8_z32u(high);
        // 0.5 is the only binary fraction exactly halfway between
        // two codes. A tie rounds down in distance from the far plane.
        return far_plane && high != .5f ? ~z : z;
    }
    if (high == 1.f) {
        unsigned distance = rs8_z32u(-low);
        return far_plane ? distance : ~distance;
    }
    // Split both products by 2^32 into integer and fractional parts
    // before subtracting the exact depth. The low product fits in +/-128.
    float a = high * 0x1p32f, c = low * 0x1p32f;
    unsigned base = (unsigned)a;
    int extra = (int)c;
    float f = a - (float)base, g = c - (float)extra;
    float sum = f + g, d = sum - high;
    float error = rs8_depth_error(f, g, sum) + rs8_depth_error(sum, -high, d) - low;
    int delta = (int)d;
    float rest = d - (float)delta;
    float up = (rest - .5f) + error, down = (rest + .5f) + error;
    delta += far_plane ? (up > 0.f) - (down <= 0.f) : (up >= 0.f) - (down < 0.f);
    unsigned code = base + (unsigned)(extra + delta);
    return far_plane ? ~code : code;
}

// Compare (d + error) * (2^24 - 1) to whole +/- 0.5. A tie
// belongs to the larger Z, i.e. to the smaller distance.
static inline unsigned rs8_far24(float distance, float error, float bias)
{
    DS_PRECISE
    float d = distance - bias;
    if (!(d < 1.f)) return 0;
    if (d <= 0.f) return 0xffffffu;
    error += rs8_depth_error(distance, -bias, d);
    float scaled = d * 16777216.f;
    unsigned whole = (unsigned)scaled;
    float fraction = scaled - (float)whole;
    return 0xffffffu - whole - (DS_FMA(error, 16777215.f, (fraction - .5f) - d) > 0.f)
                             + (DS_FMA(error, 16777215.f, (fraction + .5f) - d) <= 0.f);
}

// Keep the multiplication and addition errors until conversion to
// D24. Rounding the distance first can move a sample by one code.
static inline unsigned rs8_far24_edges(float start, float a, float b, float u, float v, float bias)
{
    DS_PRECISE
    float x = a*u, y = b*v;
    float delta = x + y, distance = start + delta;
    float error = DS_FMA(a, u, -x) + DS_FMA(b, v, -y);
    error += rs8_depth_error(x, y, delta);
    error += rs8_depth_error(start, delta, distance);
    return rs8_far24(distance, error, bias);
}

// Anchor at the largest weight so that only the two smaller,
// rounded weights enter the sum. Break ties by distance to make
// this independent of the order of vertices.
static inline unsigned rs8_far24_plane(float a, float b, float c, float u, float v, float w, float bias)
{
    DS_PRECISE
    if ((u > v || (u == v && a <= b)) && (u > w || (u == w && a <= c)))
        return rs8_far24_edges(a, b-a, c-a, v, w, bias);
    if (v > w || (v == w && b <= c)) return rs8_far24_edges(b, a-b, c-b, u, w, bias);
    return rs8_far24_edges(c, a-c, b-c, u, v, bias);
}

// In D15 and D16 a binary float below 0.5 cannot land exactly on a half
// code. At and above 0.5 the subtraction is exact in [0,1] and
// preserves the upward tie. D24 also needs the low bits of bias.
static inline unsigned rs8_plane15(float value, float bias, unsigned far_plane)
{
    DS_PRECISE
    if (!far_plane) return rs8_z15(value + bias);
    float distance = value - bias;
    return distance < .5f ? 32767u - rs8_z15(distance) : rs8_z15(1.f - distance);
}

static inline unsigned rs8_plane_depth(float value, float bias, unsigned far_plane, unsigned packed)
{
    DS_PRECISE
    if (!far_plane) return packed ? rs8_z24(value + bias) : rs8_z(value + bias);
    if (packed) return rs8_far24(value, 0.f, bias);
    float distance = value - bias;
    return distance < .5f ? 65535u - rs8_z(distance) : rs8_z(1.f - distance);
}
)
#include "stencil9.h"
#undef DS_COMPARE
#undef DS_BITS
#undef DS_TEMPLATE
#undef DS_TABLE
#undef DS_KNOT
#undef DS_EXP
#undef DS_FMA
#undef DS_FLOAT
#undef DS_PRECISE
#undef RS8_DEPTH_CODE
