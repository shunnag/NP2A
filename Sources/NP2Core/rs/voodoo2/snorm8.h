// Preserve the sign through interpolation. Both most-negative codes
// map to -1. A2W10V10U10 alone has an unsigned alpha component.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_SNORM_CODE
#define RS8_SNORM_CODE(...) __VA_ARGS__
#endif
RS8_SNORM_CODE(
static inline float rs8_signed_channel(unsigned word, unsigned sign, float scale)
{
    int value = (int)((word & (2u * sign - 1u)) ^ sign) - (int)sign;
    return value <= 1 - (int)sign ? -1.f : (float)value * scale;
}

static inline RS8Color rs8_wide_snorm(unsigned lo, unsigned hi, unsigned f)
{
    if (f == RS8_A2W10V10U10) {
        RS8Color v = {rs8_signed_channel(lo, 512, 1.f / 511), rs8_signed_channel(lo >> 10, 512, 1.f / 511),
                      rs8_signed_channel(lo >> 20, 512, 1.f / 511), (float)(lo >> 30) * (1.f / 3)};
        return v;
    }
    RS8Color v = {rs8_signed_channel(lo, 32768, 1.f / 32767), rs8_signed_channel(lo >> 16, 32768, 1.f / 32767),
                  rs8_signed_channel(hi, 32768, 1.f / 32767), rs8_signed_channel(hi >> 16, 32768, 1.f / 32767)};
    return v;
}
)
#undef RS8_SNORM_CODE
