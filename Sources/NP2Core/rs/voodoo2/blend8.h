// D3D8/9 render-target math for the CPU and both Metal paths. Mask
// *encoded* pixels: decoding a protected RGB565 channel and dithering
// a second time can change it even with an exact source blend.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_BLEND_CODE
#include "../dither565.h"
#include "glide8.h"
#define RS8_BLEND_CODE(...) __VA_ARGS__
#define BLEND_SPLAT(v) ((RS8Color)(v))
#define BLEND_MIN __builtin_elementwise_min
#define BLEND_MAX __builtin_elementwise_max
#define BLEND_ABS fabsf
#define BLEND_RGBA rs8_rgba
#endif
RS8_BLEND_CODE(
// Normalized blend state internal to the host. Bits 0..2 select the
// operation, 3..6 protect R/G/B/A, and 7 enables stored target alpha.
// Bits 8..19 retain the optional alpha equation from RS8Output9.
enum { RS8_KEEP_ALPHA = 64, RS8_KEEP_CHANNELS = 15 << 3, RS8_DEST_ALPHA = 128,
       RS8_POST_SRGB = 1u << 20 };

static inline unsigned rs8_opaque_mask(unsigned blend)
{
    return blend & RS8_DEST_ALPHA ? 0u : 0xff000000u;
}

// For projected primitives use the very same coordinates and inverse
// area as depth interpolation. Indexed Metal draws use fragment slopes.
static inline float rs8_depth_slope(float x1, float y1, float x2, float y2,
                                    float z1, float z2, float inverse)
{
    float x = (z1 * y2 - z2 * y1) * inverse;
    float y = (z2 * x1 - z1 * x2) * inverse;
    return BLEND_MAX(BLEND_ABS(x), BLEND_ABS(y));
}

static inline RS8Color rs8_blend_weight(unsigned op, RS8Color a, RS8Color b, unsigned factor)
{
    switch (op) {
    case 1: return BLEND_SPLAT(0.f);
    case 3: return a;
    case 4: return 1.f - a;
    case 5: return a.wwww;
    case 6: return 1.f - a.wwww;
    case 7: return b.wwww;
    case 8: return 1.f - b.wwww;
    case 9: return b;
    case 10: return 1.f - b;
    case 11: {
        float f = a.w < 1.f - b.w ? a.w : 1.f - b.w;
        RS8Color v = {f, f, f, 1.f};
        return v;
    }
    case 14: return BLEND_RGBA(factor);
    case 15: return 1.f - BLEND_RGBA(factor);
    default: return BLEND_SPLAT(1.f);
    }
}

static inline RS8Color rs8_blend_equation(unsigned op, unsigned source, unsigned destination,
                                          RS8Color src, RS8Color dst, unsigned factor)
{
    if (op == 4) return BLEND_MIN(src, dst);
    if (op == 5) return BLEND_MAX(src, dst);
    RS8Color a = src * rs8_blend_weight(source, src, dst, factor);
    RS8Color b = dst * rs8_blend_weight(destination, src, dst, factor);
    return op == 2 ? a - b : op == 3 ? b - a : a + b;
}

static inline RS8Color rs8_blend_result(unsigned blend, unsigned source, unsigned destination,
                                        RS8Color src, RS8Color dst, unsigned factor)
{
    if (blend & RS8_POST_SRGB) dst = rs8_linear_rgb(dst);
    RS8Color result = rs8_blend_equation(blend & 7, source, destination, src, dst, factor);
    // Both equations read the original fragments, including when
    // color depends on destination alpha and alpha depends on source.
    if (blend & (15u << 8))
        result.w = rs8_blend_equation((blend >> 8) & 15, (blend >> 12) & 15, (blend >> 16) & 15,
                                      src, dst, factor).w;
    return result;
}

// Only used for tagged Glide triangles. D3D's SRC/DESTCOLOR
// pairs both mean "the other colour" to the two CVG multipliers.
static inline unsigned rs8_glide_scale(unsigned d3d)
{
    switch (d3d) {
    case 2: case 7: return 4;
    case 3: case 9: return 2;
    case 4: case 10: return 6;
    case 5: return 1;
    case 6: return 5;
    case 8: return 7;
    case 11: return 15;
    default: return 0;
    }
}

static inline unsigned rs8_glide_blend(unsigned src, unsigned old, unsigned source,
                                       unsigned destination, unsigned adjust)
{
    return v2_blend_rgb(src, old, rs8_glide_scale(source), rs8_glide_scale(destination), adjust, 255, src);
}

// The two multipliers read the old auxiliary pixel, even when this
// fragment replaces it. Keep the input to the fog unit for selector 15.
static inline unsigned rs8_glide_aux_color(unsigned src, unsigned old, unsigned stored,
                                           unsigned prefog, unsigned bits, unsigned dither,
                                           unsigned x, unsigned y)
{
    unsigned a = (bits >> 2) & 15, b = bits >> 6;
    unsigned adjust = dither == 2 ? v2_dither_sub(x, y) : 0;
    unsigned rgb = v2_blend_rgb(src, old, a, b, adjust, stored & 255, prefog);
    if (dither) return v2_dither(rgb, x, y, dither == 1);
    return ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
}

// With A1, alpha shares the RGB mask. With 565 it comes from the
// auxiliary surface or defaults to one when the plane is used for Z.
static inline int rs8_is_1555(unsigned control)
{
    return (control & 0xffff0000u) == RS8_GLIDE_1555;
}

static inline int rs8_is_eq565(unsigned control)
{
    return (control & 0xffff0000u) == RS8_GLIDE_EQ565;
}

static inline unsigned rs8_glide_h5_color(unsigned src, unsigned old, unsigned prefog, unsigned bits,
                                          unsigned da, unsigned x, unsigned y)
{
    int five = rs8_is_1555(bits);
    unsigned a = (bits >> 2) & 15, b = (bits >> 6) & 15;
    unsigned dither = (bits >> 10) & 3;
    unsigned adjust = dither == 2 ? v2_dither_sub(x, y) : 0;
    if (five) da = (old >> 15) * 255u;
    unsigned rgb = 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned shift = 8 * i, s = (src >> shift) & 255;
        int green = i == 1 && !five;
        unsigned c = (old >> (i == 2 && !five ? 11 : 5 * i)) & (green ? 63 : 31);
        unsigned d = green ? ((c << 2) | (c >> 4)) + (adjust >> 1) : ((c << 3) | (c >> 2)) + adjust;
        rgb |= v2_h5_channel(a, b, src >> 24, da, s, d, (prefog >> shift) & 255, (bits >> 12) & 3) << shift;
    }
    if (five) {
        unsigned alpha = v2_h5_alpha(bits, src >> 24, da, (bits >> 14) & 3);
        return v2_pack_1555(rgb, alpha, x, y, dither);
    }
    if (dither) return v2_dither(rgb, x, y, dither == 1);
    return ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
}

// RGB565 and XRGB do not store alpha. For those targets an alpha-only
// write can still update depth and stencil without changing the color.
static inline unsigned rs8_color_write(unsigned blend, unsigned old, unsigned color, int wide)
{
    if (!(blend & RS8_KEEP_CHANNELS)) return color;
    unsigned mask = (blend & 8 ? (wide ? 0xff0000u : 0xf800u) : 0) |
                    (blend & 16 ? (wide ? 0xff00u : 0x7e0u) : 0) |
                    (blend & 32 ? (wide ? 0xffu : 0x1fu) : 0) |
                    (blend & RS8_KEEP_ALPHA ? 0xff000000u : 0);
    return (old & mask) | (color & ~mask);
}
)
#undef RS8_BLEND_CODE
#undef BLEND_SPLAT
#undef BLEND_MIN
#undef BLEND_MAX
#undef BLEND_ABS
#undef BLEND_RGBA
