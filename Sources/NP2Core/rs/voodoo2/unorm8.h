// Preserve all normalized component bits until sampling. The first two
// bytes in G16R16 and A16B16G16R16 are red. G16R16 supplies B = A = 1.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_UNORM_CODE
#define RS8_UNORM_CODE(...) __VA_ARGS__
#endif
RS8_UNORM_CODE(
// RGBG/GRGB pixel shader lookups keep unscaled RGB, including the
// border. Alpha is normalized as usual. The fixed pipeline uses rgba.
static inline RS8Color rs8_byte_rgb(unsigned c)
{
    RS8Color v = {(float)((c >> 16) & 255u), (float)((c >> 8) & 255u),
                  (float)(c & 255u), (float)(c >> 24) * (1.f / 255)};
    return v;
}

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
// Quantize only at the final write. The write mask is in RGBA order
// even for A2R10G10B10. Leave masked lanes bit exact.
static inline unsigned rs8_unorm_word(unsigned old, unsigned f, unsigned blend, RS8Color v, unsigned word)
{
    unsigned first = word * 2;
    unsigned end = first + rs8_unorm_word_channels(f);
    for (unsigned i = first; i < end; ++i) {
        if (blend & (8u << i)) continue;
        unsigned shift = rs8_unorm_shift(f, i) & 31u, limit = rs8_unorm_limit(f, i);
        float x = v[i], scaled = x * limit;
        unsigned bits = !(x > 0.f) ? 0u : x >= 1.f ? limit : (unsigned)(scaled + .5f);
        old = (old & ~(limit << shift)) | (bits << shift);
    }
    return old;
}

)
#undef RS8_UNORM_CODE
