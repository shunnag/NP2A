// Fixed-function lighting shared by CPU recovery and indexed Metal draws.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_LIGHT_POWER
#define RS8_LIGHT_POWER(...) __VA_ARGS__
#define LIGHT_BITS(x) __builtin_bit_cast(unsigned, x)
#define LIGHT_FLOAT(x) __builtin_bit_cast(float, x)
#define LIGHT_PRECISE _Pragma("clang fp contract(off)")
#define LIGHT_FMA fmaf
#define LIGHT_SQRT sqrtf
#define LIGHT_POW powf
#else
#define LIGHT_BITS(x) as_type<uint>(x)
#define LIGHT_FLOAT(x) as_type<float>(x)
#define LIGHT_PRECISE
#define LIGHT_FMA fma
#define LIGHT_SQRT precise::sqrt
#define LIGHT_POW pow
#endif

RS8_LIGHT_POWER(
// Evaluate exp(power * log(base)) for normalized light factors. Keep
// a low part through range reduction so a highlight near a byte boundary
// does not depend on which native power function executes the draw.
static inline float rs8_light_curve(float base, float power)
{
    LIGHT_PRECISE
    if (base == 0.f || base == 1.f) return base;
    if (power == .5f) return LIGHT_SQRT(base);
    if (!(base >= 0x1p-126f && base < 1.f && power > 0.f && power <= 128.f))
        return LIGHT_POW(base, power);

    if (power == .25f) {
        // Two rounded square roots can straddle a byte transition.
        // Compare sqrt(base) with the squared midpoint to the
        // adjacent float, carrying the first square root's residual.
        float t = LIGHT_SQRT(base), r = LIGHT_SQRT(t);
        float rem = LIGHT_FMA(-r, r, t);
        float next = LIGHT_FLOAT(LIGHT_BITS(r) + (rem < 0.f ? -1u : 1u));
        float step = next - r;
        float low = LIGHT_FMA(-t, t, base) / (2.f * t);
        float delta = ((rem - r * step) + low) - .25f * step * step;
        return (step > 0.f ? delta > 0.f : delta < 0.f) ? next : r;
    }

    // base = m * 2^-n, with m in [1/sqrt(2), sqrt(2)].
    unsigned bits = LIGHT_BITS(base);
    unsigned n = 127u - (bits >> 23);
    float m = LIGHT_FLOAT((bits & 0x7fffffu) | 0x3f800000u);
    if (m >= 0x1.6a09e6p0f) {
        m *= .5f;
        --n;
    }
    // log(m) = 2 * atanh(t), |t| < .172. Include the rounding
    // errors of both the denominator and the division.
    float d = m + 1.f, inv = 1.f / d;
    float t = (m - 1.f) * inv;
    float dt = (LIGHT_FMA(-t, d, m - 1.f) - t * (m - (d - 1.f))) * inv;
    float s = t * t, cube = t * s;
    float dc = LIGHT_FMA(t, s, -cube) + t * LIGHT_FMA(t, t, -s);
    float poly = LIGHT_FMA(s, 1.f/15.f, 1.f/13.f);
    poly = LIGHT_FMA(s, poly, 1.f/11.f);
    poly = LIGHT_FMA(s, poly, 1.f/9.f);
    poly = LIGHT_FMA(s, poly, 1.f/7.f);
    float q = LIGHT_FMA(s, poly, 1.f/5.f);
    float qerr = LIGHT_FMA(s, poly, 1.f/5.f - q) - 0x1.99999ap-29f;
    // Keep the rounding error of 1/3 and the first derivative
    // dt/(1-t*t) alongside the higher terms.
    float factor = LIGHT_FMA(s, q, 1.f/3.f);
    float error = LIGHT_FMA(s, qerr, LIGHT_FMA(s, q, 1.f/3.f - factor) - 0x1.555556p-27f);
    error = LIGHT_FMA(LIGHT_FMA(t, t, -s), q + s * poly, error);
    float head = LIGHT_FMA(cube, factor, t);
    float tail = LIGHT_FMA(cube, factor, t - head);
    tail += LIGHT_FMA(cube, error, dc * factor) + dt / (1.f - s);

    float scale = -(float)n * 0x1.62e4p-1f;
    float coarse = scale + 2.f * head;
    float fine = ((scale - coarse) + 2.f * head) + LIGHT_FMA(-(float)n, 0x1.7f7d1cp-20f, 2.f * tail);
    float hi = coarse + fine, lo = (coarse - hi) + fine;
    float value = hi * power;
    if (value < -87.f) return LIGHT_POW(base, power);
    float correction = LIGHT_FMA(hi, power, -value) + lo * power;
    return rs8_exp_negative(-value, correction);
}

// Keep the shorter path and residuals for common powers of two.
static inline float rs8_light_power(float base, float power)
{
    if (power == 0.f) return 1.f;
    unsigned bits = LIGHT_BITS(power);
    unsigned squares = (bits >> 23) - 127u;
    if ((bits & 0x7fffffu) || squares > 7 || base > 1.f) return rs8_light_curve(base, power);
    float error = 0.f;
    for (unsigned i = 0; i < squares; ++i) {
        float square = base * base;
        error = LIGHT_FMA(2.f * base, error, LIGHT_FMA(base, base, -square));
        base = square;
    }
    return base + error;
}
)
#undef LIGHT_POW
#undef LIGHT_SQRT
#undef LIGHT_FMA
#undef LIGHT_BITS
#undef LIGHT_FLOAT
#undef LIGHT_PRECISE
#undef RS8_LIGHT_POWER
