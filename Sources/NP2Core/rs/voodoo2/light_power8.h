// Fixed-function lighting shared by CPU recovery and indexed Metal draws.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_LIGHT_POWER
#define RS8_LIGHT_POWER(...) __VA_ARGS__
#define LIGHT_BITS(x) __builtin_bit_cast(unsigned, x)
#define LIGHT_FMA fmaf
#define LIGHT_POW powf
#else
#define LIGHT_BITS(x) as_type<uint>(x)
#define LIGHT_FMA fma
#define LIGHT_POW pow
#endif

RS8_LIGHT_POWER(
// The two native power functions can land on opposite sides of a colour
// rounding boundary. Keep the residual of each square for common exponents
// 1, 2, 4, ... 128. Preserve general pow for other exponents and unbounded
// inputs, where intermediate squares could overflow.
static inline float rs8_light_power(float base, float power)
{
    if (power == 0.f) return 1.f;
    unsigned bits = LIGHT_BITS(power);
    unsigned squares = (bits >> 23) - 127u;
    if ((bits & 0x7fffffu) || squares > 7 || base > 1.f) return LIGHT_POW(base, power);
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
#undef LIGHT_FMA
#undef LIGHT_BITS
#undef RS8_LIGHT_POWER
