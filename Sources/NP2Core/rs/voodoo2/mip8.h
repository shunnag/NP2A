// Keep the original filter in mip[1:0] and carry the complete float
// through the integer-only DP2 path. U[15] flags the extension, U[14:11]
// limits the finest level, U[10:9] holds the displaced two mantissa bits.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_MIP_CODE
#define RS8_MIP_CODE(...) __VA_ARGS__
#define RS8_MIP_FLOAT(v) __builtin_bit_cast(float, v)
#else
#define RS8_MIP_FLOAT(v) as_type<float>(v)
#endif
RS8_MIP_CODE(
// MIN retains point=1 and linear=2. Values 3..10 request an
// anisotropic minifier with a separately negotiated limit of 1..8.
enum { RS8_MAX_ANISOTROPY = 8, RS8_MIN_LIMIT = 2 + RS8_MAX_ANISOTROPY };
enum { RS8_MIP_EXT = 0x8000, RS8_MIP_BITS = 0xfe00 };
// Only the projected Glide adapter sets these V bits. Ordinary D3D
// point filtering rounds to nearest. The TMU drops fractional bits
// after its optional 4x4 ordered perturbation.
enum { RS8_MIP_FLOOR = 0x200, RS8_MIP_DITHER = 0x400, RS8_GLIDE_MIP_BITS = 0x600 };

static inline unsigned rs8_phase(unsigned x, unsigned y)
{
    return (x & 3u) | ((y & 3u) << 2);
}

static inline float rs8_mip_lod(unsigned v, float lod, unsigned phase)
{
    if (!(v & RS8_MIP_DITHER)) return lod;
    // Four nibbles per row, matching the 4x4 Voodoo dither matrix.
    unsigned rows = phase & 8 ? 0x5d7f91b3u : 0x6e4ca280u;
    return lod + (float)((rows >> ((phase & 7) * 4)) & 15) * (1.f/16.f);
}

static inline unsigned rs8_bias_word(unsigned u, unsigned mip)
{
    return (mip & ~3u) | ((u >> 9) & 3u);
}

static inline unsigned rs8_max_mip(unsigned u)
{
    return (u >> 11) & 15u;
}

typedef struct {
    unsigned level, linear;
    float fraction;
} RS8Mip;

// Bias the signed footprint (including TEXLDB) before any clamp. With
// MIPFILTER disabled MAXMIPLEVEL is ignored, even on a full chain.
static inline RS8Mip rs8_choose_mip(unsigned u, unsigned v, unsigned mip, unsigned min_filter, unsigned mag,
                                   unsigned last, float lod)
{
    unsigned first = 0, mode = mip & 3u;
    if (u & RS8_MIP_EXT) {
        unsigned bits = rs8_bias_word(u, mip);
        lod += RS8_MIP_FLOAT(bits);
        if (mode > 1) first = rs8_max_mip(u);
        if (first > last) first = last;
    }
    RS8Mip result = {first, (lod > (float)first ? min_filter : mag) >= 2, 0.f};
    if (!(lod > (float)first) || !last || mode <= 1) return result;
    if (lod >= (float)last) result.level = last;
    else if (mode == 2) result.level = (unsigned)(lod + (v & RS8_GLIDE_MIP_BITS ? 0.f : .5f));
    else {
        result.level = (unsigned)lod;
        result.fraction = lod - (float)result.level;
    }
    return result;
}
)
#undef RS8_MIP_FLOAT
#undef RS8_MIP_CODE
