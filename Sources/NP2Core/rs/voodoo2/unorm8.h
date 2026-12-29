// Preserve all normalized component bits until sampling. The first two
// bytes in G16R16 and A16B16G16R16 are red. G16R16 supplies B = A = 1.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_UNORM_CODE
#define RS8_UNORM_CODE(...) __VA_ARGS__
#endif
RS8_UNORM_CODE(
static inline RS8Color rs8_wide_unorm(unsigned lo, unsigned hi, unsigned f)
{
    if (f == RS8_G16R16 || f == RS8_ABGR16) {
        if (f == RS8_G16R16) hi = 0xffffffffu;
        RS8Color v = {(float)(lo & 65535u), (float)(lo >> 16), (float)(hi & 65535u), (float)(hi >> 16)};
        return v * (1.f / 65535);
    }
    unsigned r = f == RS8_A2B10G10R10 ? lo : lo >> 20;
    unsigned b = f == RS8_A2B10G10R10 ? lo >> 20 : lo;
    RS8Color v = {(float)(r & 1023u), (float)((lo >> 10) & 1023u), (float)(b & 1023u),
                  (float)((lo >> 30) * 341u)};
    return v * (1.f / 1023);
}
)
#undef RS8_UNORM_CODE
