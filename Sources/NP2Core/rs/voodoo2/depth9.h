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

// Native exponentials can disagree by a float step at an 8-bit
// fog transition. Use the same arithmetic for vertex and pixel fog.
static inline float rs8_fog_exp(float t)
{
    DS_PRECISE
    if (!(t >= 0.f) || t > 87.f) return DS_EXP(-t);
    // exp(-t) = 2^-n * exp(r), |r| <= ln(2)/2. Split ln(2)
    // so that the high product is exact for all n through 126.
    unsigned n = (unsigned)(t * 0x1.715476p0f + .5f);
    float hi = (float)n * 0x1.62e4p-1f - t;
    float r = DS_FMA((float)n, 0x1.7f7d1cp-20f, hi);
    float rest = DS_FMA((float)n, 0x1.7f7d1cp-20f, hi - r);
    // Ninth-degree Taylor expansion. Carry the rounding error of
    // 1/6 and the last three steps to the final sum. The residual
    // of r contributes rest * exp(r) to first order.
    float p = DS_FMA(r, 1.f/362880.f, 1.f/40320.f);
    p = DS_FMA(r, p, 1.f/5040.f);
    p = DS_FMA(r, p, 1.f/720.f);
    p = DS_FMA(r, p, 1.f/120.f);
    p = DS_FMA(r, p, 1.f/24.f);
    float x = DS_FMA(r, p, 1.f/6.f);
    float tail = DS_FMA(r, p, 1.f/6.f - x) - 0x1.555556p-28f;
    float y = DS_FMA(r, x, .5f);
    float error = DS_FMA(r, tail, DS_FMA(r, x, .5f - y));
    float z = DS_FMA(r, y, 1.f);
    error = DS_FMA(r, error, DS_FMA(r, y, 1.f - z));
    float value = DS_FMA(r, z, 1.f);
    error = DS_FMA(r, error, DS_FMA(r, z, 1.f - value));
    float result = value + DS_FMA(rest, value, error);
    return result * DS_FLOAT((127u - n) << 23);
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

static inline unsigned rs8_z(float z)
{
    if (!(z > 0.f)) return 0;
    if (z >= 1.f) return 65535;
    // Round z*65535 once. Multiplication by 65535 can move a value
    // just below a half code onto the tie. Split z*65536 instead.
    float scaled = z * 65536.f;
    unsigned whole = (unsigned)scaled;
    float fraction = scaled - (float)whole;
    // Compare fraction - z with +/-0.5 without rounding a small z
    // away. The lower threshold matters only when z is above 0.5.
    return whole + (fraction - .5f >= z) - (fraction + .5f < z);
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

// A distant surface can straddle a D16 boundary even when rounding
// 1 - distance to float puts both samples on the same side. Below
// 0.5 no binary float is an exact half code for the odd scale 65535.
// At and above 0.5 the subtraction is exact in the unit interval.
static inline unsigned rs8_plane_depth(float value, float bias, unsigned far_plane, unsigned packed)
{
    DS_PRECISE
    if (packed) return rs8_z24((far_plane ? 1.f - value : value) + bias);
    if (!far_plane) return rs8_z(value + bias);
    float distance = value - bias;
    return distance < .5f ? 65535u - rs8_z(distance) : rs8_z(1.f - distance);
}

static inline unsigned rs8_stencil_op(unsigned op, unsigned old, unsigned ref)
{
    switch (op) {
    case 2: return 0;
    case 3: return ref;
    case 4: return old < 255 ? old + 1 : 255;
    case 5: return old ? old - 1 : 0;
    case 6: return old ^ 255u;
    case 7: return (old + 1) & 255u;
    case 8: return (old - 1) & 255u;
    default: return old;
    }
}

typedef struct { unsigned value, passed; } RS8DepthResult;

static inline RS8Depth9 rs8_stencil_side(RS8Depth9 s, unsigned back)
{
    if (back && s.d24s8 > 1) {
        s.func = (s.d24s8 >> 4) & 15;
        s.fail = (s.d24s8 >> 8) & 15;
        s.zfail = (s.d24s8 >> 12) & 15;
        s.pass = s.d24s8 >> 16;
    }
    if (s.d24s8) s.d24s8 = 1;
    return s;
}

// Alpha test and shader discard precede every stencil update, including
// the FAIL and ZFAIL operations. The reference is the left operand.
// A zero Z comparison denotes a disabled depth buffer.
// Compare-to-bias uses a constant reference and writes the interpolant.
static inline RS8DepthResult rs8_test_ds_ref(RS8Depth9 s, unsigned old, unsigned z, unsigned ref_z,
                                             unsigned compare_z, unsigned write_z)
{
    unsigned mask = old & 255u;
    unsigned st = !s.func || DS_COMPARE(s.func, s.reference & s.read_mask, mask & s.read_mask);
    unsigned pass = st && (!compare_z || DS_COMPARE(compare_z, ref_z, old >> 8));
    if (s.func) {
        unsigned op = !st ? s.fail : !pass ? s.zfail : s.pass;
        unsigned next = rs8_stencil_op(op, mask, s.reference);
        mask ^= (mask ^ next) & s.write_mask;
    }
    unsigned depth = pass && compare_z && write_z ? z : old >> 8;
    RS8DepthResult result = {(depth << 8) | mask, pass};
    return result;
}

static inline RS8DepthResult rs8_test_ds(RS8Depth9 s, unsigned old, unsigned z,
                                         unsigned compare_z, unsigned write_z)
{
    return rs8_test_ds_ref(s, old, z, z, compare_z, write_z);
}
)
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
