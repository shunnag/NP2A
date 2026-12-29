/* 3DFX_texture_compression_FXT1. Decode one 8x4, 128-bit block into
 * straight ARGB8888 before any texture key or filter is applied.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "texchroma.h"

// Selectors and channels occupy at most five bits. A block can start
// anywhere in TMU memory, including exactly 16 bytes from its end.
static inline unsigned fxt1_bits(const uint8_t *p, unsigned at, unsigned n)
{
    unsigned byte = at >> 3, shift = at & 7;
    unsigned v = p[byte];
    if (shift + n > 8) v |= (unsigned)p[byte + 1] << 8;
    return (v >> shift) & ((1u << n) - 1);
}

static inline unsigned fxt1_expand5(unsigned v)
{
    return (v << 3) | (v >> 2);
}

// Negative glsb selects RGB555. In RGB565 the extra bit is stored
// separately from the 15-bit triplet.
static inline uint32_t fxt1_color(const uint8_t *p, unsigned at, int glsb, unsigned alpha)
{
    unsigned b = fxt1_expand5(fxt1_bits(p, at, 5));
    unsigned g = fxt1_bits(p, at + 5, 5);
    unsigned r = fxt1_expand5(fxt1_bits(p, at + 10, 5));
    if (glsb < 0) g = fxt1_expand5(g);
    else g = (g << 3) | ((unsigned)glsb << 2) | (g >> 3);
    return (alpha << 24) | (r << 16) | (g << 8) | b;
}

static inline uint32_t fxt1_lerp(uint32_t a, uint32_t b, unsigned k, unsigned steps)
{
    uint32_t out = 0;
    // MIXED with transparency truncates its midpoint. HI rounds to
    // nearest, as do the 1/3 and 2/3 entries of MIXED and ALPHA.
    unsigned bias = steps == 2 ? 0 : steps / 2;
    for (unsigned i = 0; i < 32; i += 8) {
        unsigned x = (a >> i) & 255, y = (b >> i) & 255;
        out |= (((steps - k) * x + k * y + bias) / steps) << i;
    }
    return out;
}

static inline void fxt1_decode(const uint8_t *p, uint32_t out[32])
{
    unsigned mode = p[15] >> 5, flag = (p[15] >> 4) & 1;
    unsigned bits = mode < 2 ? 3 : 2;
    uint32_t table[2][8] = {{0}};
    if (mode < 2) { // HI: bit 125 belongs to the second endpoint.
        uint32_t a = fxt1_color(p, 96, -1, 255);
        uint32_t b = fxt1_color(p, 111, -1, 255);
        for (unsigned j = 0; j < 7; ++j) table[0][j] = fxt1_lerp(a, b, j, 6);
    } else if (mode == 2 || mode == 3) { // CHROMA or ALPHA
        unsigned count = mode == 2 ? 4 : 3;
        for (unsigned j = 0; j < count; ++j) {
            unsigned a = mode == 2 ? 255 : fxt1_expand5(fxt1_bits(p, 109 + 5*j, 5));
            table[0][j] = fxt1_color(p, 64 + 15*j, -1, a);
        }
        if (mode == 3 && flag) {
            table[1][0] = table[0][2];
            table[0][3] = table[1][3] = table[0][1];
        }
    } else { // MIXED: independent endpoint pair per 4x4 half.
        for (unsigned half = 0; half < 2; ++half) {
            unsigned at = 64 + half*30;
            int low = fxt1_bits(p, 125 + half, 1);
            int first = flag ? -1 : low ^ (int)fxt1_bits(p, 1 + 32*half, 1);
            uint32_t a = fxt1_color(p, at, first, 255);
            uint32_t b = fxt1_color(p, at + 15, low, 255);
            table[half][0] = a;
            if (flag) {
                table[half][1] = fxt1_lerp(a, b, 1, 2);
                table[half][2] = b;
            } else table[half][3] = b;
        }
    }

    // ALPHA with lerp and opaque MIXED both use two four-entry ramps.
    unsigned ramps = (mode == 3 && flag) || (mode >= 4 && !flag);
    unsigned split = ramps || mode >= 4;
    for (unsigned half = 0; half < 2; ++half) {
        uint32_t *colors = table[split ? half : 0];
        if (ramps) {
            colors[1] = fxt1_lerp(colors[0], colors[3], 1, 3);
            colors[2] = fxt1_lerp(colors[0], colors[3], 2, 3);
        }
        for (unsigned i = 0; i < 16; ++i) {
            unsigned j = fxt1_bits(p, (16*half + i)*bits, bits);
            out[(i >> 2)*8 + half*4 + (i & 3)] = colors[j];
        }
    }
}

// The source can be an adjacent level when the game supplies only
// even or only odd levels. Decode each block once, crop padded edges
// and use the same nearest neighbour convention as the other formats.
static inline void fxt1_upload(const uint8_t *p, const Mip *src, const Mip *dst,
                               uint32_t *pixels, unsigned pitch, TexChroma key)
{
    unsigned tw = mip_coordinate(8, dst->width, src->width);
    unsigned th = mip_coordinate(4, dst->height, src->height);
    for (unsigned y = 0; y < dst->height; y += th) {
        const uint8_t *block = p + (y / th) * 4 * src->row;
        for (unsigned x = 0; x < dst->width; x += tw, block += 16) {
            uint32_t texels[32];
            fxt1_decode(block, texels);
            for (unsigned j = 0; j < th && y+j < dst->height; ++j) {
                unsigned sy = mip_coordinate(j, src->height, dst->height);
                uint32_t *row = pixels + (y+j)*pitch + x;
                for (unsigned i = 0; i < tw && x+i < dst->width; ++i) {
                    unsigned sx = mip_coordinate(i, src->width, dst->width);
                    uint32_t color = texels[sy*8 + sx];
                    row[i] = key.enabled ? tex_chroma_sample(key.rgb, color) : color;
                }
            }
        }
    }
}
