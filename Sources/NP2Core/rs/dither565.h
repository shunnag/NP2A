// CVG RGB565 quantization shared by the CPU rasterizer, Metal and LFB.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#if defined(V2_DITHER_CODE) || !defined(V2_DITHER_565_H)
#ifndef V2_DITHER_CODE
#define V2_DITHER_565_H
#include <stdint.h>
#include <stdbool.h>
#define V2_DITHER_CODE(...) __VA_ARGS__
#define V2_TABLE static const uint8_t
#endif

V2_DITHER_CODE(
// The small matrix has its own thresholds (MAME's Voodoo video RAM
// tests), not the upper left quadrant of the 4x4 Bayer matrix.
V2_TABLE v2_threshold[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
V2_TABLE v2_fine[4] = {8,10,11,9};

static inline unsigned v2_matrix(unsigned x, unsigned y, int small)
{
    return small ? v2_fine[(x & 1) + 2 * (y & 1)] : v2_threshold[(x & 3) + 4 * (y & 3)];
}

// Scale to 0..31 and 0..63 before adding the threshold so white
// cannot wrap. See the hardware measurements in MAME voodoo_render.h.
static inline unsigned v2_dither(unsigned rgb, unsigned x, unsigned y, int small)
{
    unsigned n = v2_matrix(x, y, small);
    unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    r = (r * 2 - r / 16 + r / 128 + n) / 16;
    b = (b * 2 - b / 16 + b / 128 + n) / 16;
    g = (g * 4 - g / 16 + g / 64 + n) / 16;
    return (r << 11) | (g << 5) | b;
}

// H5 15bpp uses the five-bit thresholds on green as well. Select
// renderMode alpha source 2 (bit 7 of the blended alpha).
static inline unsigned v2_pack_1555(unsigned rgb, unsigned alpha, unsigned x,
                                    unsigned y, unsigned dither)
{
    unsigned word = (alpha & 128) << 8;
    unsigned n = dither ? v2_matrix(x, y, dither == 1) : 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned c = (rgb >> (8 * i)) & 255;
        unsigned q = dither ? (c * 2 - c / 16 + c / 128 + n) / 16 : c >> 3;
        word |= q << (5 * i);
    }
    return word;
}

// fbzMode bit 19 on CVG. Glide turns it on only for 4x4. Keep
// the extra destination precision until the sum is clamped.
static inline unsigned v2_dither_sub(unsigned x, unsigned y)
{
    return (15 - v2_matrix(x, y, false)) >> 1;
}

// Alpha uses independent ZERO/ONE factors. Bit 0 removes the source,
// bit 1 adds the old low byte, and their sum saturates.
static inline unsigned v2_aux_alpha(unsigned factors, unsigned src, unsigned stored)
{
    unsigned value = (factors & 1 ? 0 : src) + (factors & 2 ? stored & 255 : 0);
    return value > 255 ? 255 : value;
}

// Selector 15 is source saturation
// on the left and pre-fog colour on the right.
static inline int v2_blend_scale(unsigned op, int alpha, int da, int other, int prefog, int source)
{
    switch (op) {
    case 1: return alpha + 1;
    case 2: return other + 1;
    case 3: return da + 1;
    case 4: return 256;
    case 5: return 256 - alpha;
    case 6: return 256 - other;
    case 7: return 256 - da;
    case 15: return source ? 1 + (alpha < 256 - da ? alpha : 256 - da) : prefog + 1;
    default: return 0;
    }
}

// Napalm selects the subtraction order independently for RGB and A.
// Keep both weighted terms signed until after subtraction. Clamping an
// intermediate product loses precision near a quantization boundary.
static inline unsigned v2_h5_equation(int a, int b, unsigned op)
{
    int value = op == 1 ? a - b : op == 2 ? b - a : a + b;
    return value < 0 ? 0u : value > 65280 ? 255u : (unsigned)value >> 8;
}

static inline unsigned v2_h5_alpha(unsigned factors, unsigned src, unsigned stored, unsigned op)
{
    int a = factors & 1 ? 0 : (int)src;
    int b = factors & 2 ? (int)(stored & 255) : 0;
    return v2_h5_equation(a * 256, b * 256, op);
}

static inline unsigned v2_h5_channel(unsigned source, unsigned destination, int alpha,
                                     int da, int src, int dst, int prefog, unsigned op)
{
    int a = source == 8 ? src + 1 : source == 9 ? 256 - src :
            v2_blend_scale(source, alpha, da, dst, prefog, true);
    int b = destination == 8 ? dst + 1 : destination == 9 ? 256 - dst :
            v2_blend_scale(destination, alpha, da, src, prefog, false);
    return v2_h5_equation(a * src, b * dst, op);
}

static inline unsigned v2_blend_channel(unsigned source, unsigned destination, int alpha,
                                         int da, int src, int dst, int prefog)
{
    int a = v2_blend_scale(source, alpha, da, dst, prefog, true);
    int b = v2_blend_scale(destination, alpha, da, src, prefog, false);
    int value = (a * src + b * dst) >> 8;
    return value < 0 ? 0u : value > 255 ? 255u : (unsigned)value;
}

static inline unsigned v2_blend_rgb(unsigned src, unsigned old, unsigned a, unsigned b,
                                   unsigned adjust, unsigned da, unsigned prefog)
{
    unsigned rgb = 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned shift = 8 * i;
        unsigned s = (src >> shift) & 255;
        unsigned c = i == 0 ? old & 31 : i == 1 ? (old >> 5) & 63 : (old >> 11) & 31;
        unsigned d = i == 1 ? ((c << 2) | (c >> 4)) + (adjust >> 1) :
                              ((c << 3) | (c >> 2)) + adjust;
        rgb |= v2_blend_channel(a, b, src >> 24, da, s, d, (prefog >> shift) & 255) << shift;
    }
    return rgb;
}
)
#undef V2_DITHER_CODE
#undef V2_TABLE
#endif
