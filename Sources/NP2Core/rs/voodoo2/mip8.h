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
// MIN retains point=1 and linear=2. Values 3..18 request an
// anisotropic minifier with a separately negotiated limit of 1..8 or 1..16.
enum { RS8_MAX_ANISOTROPY = 16, RS8_MIN_LIMIT = 2 + RS8_MAX_ANISOTROPY };
enum { RS8_MIP_EXT = 0x8000, RS8_MIP_BITS = 0xfe00 };
// Only the projected Glide adapter sets these V bits. Ordinary D3D
// point filtering rounds to nearest. The TMU drops fractional bits
// after its optional 4x4 ordered perturbation.
enum { RS8_MIP_FLOOR = 0x200, RS8_MIP_DITHER = 0x400, RS8_GLIDE_MIP_BITS = 0x600 };

static inline int rs8_lod_varies(unsigned levels, unsigned mip, unsigned min_filter, unsigned mag)
{
    return levels && ((levels > 1 && (mip & 3u) > 1) || min_filter != mag);
}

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

// Bias the signed footprint (including TEXLDB) before any clamp.
static inline float rs8_biased_lod(unsigned u, unsigned mip, float lod)
{
    if (!(u & RS8_MIP_EXT)) return lod;
    unsigned bits = rs8_bias_word(u, mip);
    return lod + RS8_MIP_FLOAT(bits);
}

// With MIPFILTER disabled MAXMIPLEVEL is ignored, even on a full chain.
static inline RS8Mip rs8_select_mip(unsigned u, unsigned v, unsigned mip, unsigned min_filter, unsigned mag,
                                   unsigned last, float lod)
{
    unsigned mode = mip & 3u;
    unsigned first = (u & RS8_MIP_EXT) && mode > 1 ? rs8_max_mip(u) : 0;
    if (first > last) first = last;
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

static inline RS8Mip rs8_choose_mip(unsigned u, unsigned v, unsigned mip, unsigned min_filter, unsigned mag,
                                   unsigned last, float lod)
{
    return rs8_select_mip(u, v, mip, min_filter, mag, last, rs8_biased_lod(u, mip, lod));
}

// The fixed colour op is idle during a programmable ps_1_4 draw.
// Only the negotiated Glide draw fills it with a TMU descriptor.
// Bits 0..16 mirror tDetail. Bits 17..20 give the absolute top LOD,
// 21..22 the resident parity and 23 enables alternating LOD weights.
enum { RS8_TMU_TAG = 0x54000000u, RS8_TMU_BLEND = 1u << 23 };

static inline unsigned rs8_tmu_word(unsigned detail, unsigned top, unsigned mask, int blend)
{
    return RS8_TMU_TAG | (detail & 0x1ffffu) | (top << 17) | (mask << 21) |
           (blend ? RS8_TMU_BLEND : 0);
}

static inline int rs8_tmu_active(unsigned word)
{
    return (word >> 24) == (RS8_TMU_TAG >> 24);
}

static inline int rs8_tmu_valid(unsigned word)
{
    return rs8_tmu_active(word) && ((word >> 21) & 3u) && ((word >> 17) & 15u) <= 8;
}

// tbig is implicit in the longest edge. Only the three new top
// levels select this layout. A 256 or smaller top retains its old
// absolute LOD and its old limit on the number of levels.
static inline int rs8_tmu_layout(unsigned word, unsigned edge, unsigned levels)
{
    unsigned top = (word >> 17) & 15u;
    if (!levels || !rs8_tmu_valid(word)) return 0;
    if (edge > 256) return top <= 2 && edge == (2048u >> top) && levels <= 12 - top;
    return edge == (256u >> top) && levels <= 9 - top;
}

typedef struct {
    RS8Mip mip;
    float detail, fraction;
} RS8TmuSample;

static inline RS8TmuSample rs8_tmu_sample(unsigned word, unsigned u, unsigned v, unsigned mip,
                                           unsigned min_filter, unsigned mag, unsigned last,
                                           float raw, unsigned phase)
{
    unsigned top = (word >> 17) & 15u, mask = (word >> 21) & 3u;
    // Detail uses the absolute hardware LOD (origin 256 or 2048)
    // before sampler bias, perturbation or LOD clamps.
    int bias = (int)(((word >> 8) & 63u) ^ 32u) - 32;
    unsigned scale = 1u << ((word >> 14) & 7u), cap = word & 255u;
    float d = (float)(bias - (int)top) - raw;
    // Constant texture coordinates can give -FLT_MAX. Bound d before
    // multiplying or converting it to an integer on either renderer.
    unsigned detail = !(d > 0.f) ? 0 : d >= 255.f ? 255u : (unsigned)(d * (float)scale);
    if (detail > cap) detail = cap;
    float lod = rs8_biased_lod(u, mip, rs8_mip_lod(v, raw, phase));
    RS8Mip p = rs8_select_mip(u, v, mip, min_filter, mag, last, lod);
    if ((mip & 3u) <= 1 || !(lod > 0.f)) lod = 0.f;
    if (lod > (float)last) lod = (float)last;
    unsigned fixed = (unsigned)(lod * 256.f);
    unsigned level = fixed >> 8, fraction = fixed & 255u;
    if ((word & RS8_TMU_BLEND) && ((top + level) & 1u)) fraction ^= 255u;
    if (mask != 3) {
        // Split chains must sample the original resident image, even
        // when the nearest D3D level is a synthesized placeholder.
        if (!(mask & (1u << ((top + level) & 1u)))) {
            if (level < last) ++level;
            else if (level) --level;
        }
        p.level = level;
        p.fraction = 0.f;
    }
    RS8TmuSample t = {p, (float)detail * (1.f/255.f), (float)fraction * (1.f/255.f)};
    return t;
}
)
#undef RS8_MIP_FLOAT
#undef RS8_MIP_CODE
