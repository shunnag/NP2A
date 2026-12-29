/* S3TC image storage and software sampling for MesaFX.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>
#include "../../../Sources/NP2Core/rs/voodoo2/block8.h"

static inline unsigned rs_s3_load(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

static inline void rs_s3_store(uint8_t *p, unsigned word)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(word >> (8*i));
}

// A selector of 3 in the three-colour DXT1 palette represents black
// in an RGB image and transparent black in an RGBA image.
static inline void rs_s3_fetch(unsigned kind, unsigned channels, const uint8_t *src,
                               unsigned width, unsigned x, unsigned y, uint8_t *out)
{
    unsigned size = kind == 1 ? 8 : 16;
    const uint8_t *p = src + (y / 4 * ((width + 3) / 4) + x / 4) * size;
    unsigned rgba = rs8_decode_block(kind, rs_s3_load(p), rs_s3_load(p+4),
                                     rs_s3_load(p+size-8), rs_s3_load(p+size-4),
                                     (y & 3)*4 + (x & 3));
    out[0] = (uint8_t)(rgba >> 16);
    out[1] = (uint8_t)(rgba >> 8);
    out[2] = (uint8_t)rgba;
    out[3] = channels == 3 ? 255 : (uint8_t)(rgba >> 24);
}

static inline unsigned rs_s3_error(unsigned a, unsigned b)
{
    int r = (int)((a >> 16) & 255) - (int)((b >> 16) & 255);
    int g = (int)((a >> 8) & 255) - (int)((b >> 8) & 255);
    int d = (int)(a & 255) - (int)(b & 255);
    return (unsigned)(r*r + g*g + d*d);
}

static inline unsigned rs_s3_565(unsigned c)
{
    return (((c >> 16 & 255)*31 + 127)/255 << 11) |
           (((c >>  8 & 255)*63 + 127)/255 << 5) |
             ((c       & 255)*31 + 127)/255;
}

static inline void rs_s3_alpha(unsigned kind, const unsigned *argb, uint8_t *out)
{
    uint64_t word = 0;
    if (kind == 3) {
        for (unsigned i = 0; i < 16; ++i)
            word |= (uint64_t)(((argb[i] >> 24) + 8) / 17) << (4*i);
    } else {
        unsigned lo = 255, hi = 0;
        for (unsigned i = 0; i < 16; ++i) {
            unsigned a = argb[i] >> 24;
            if (a < lo) lo = a;
            if (a > hi) hi = a;
        }
        word = hi | (lo << 8);
        if (lo != hi) {
            for (unsigned i = 0; i < 16; ++i) {
                unsigned n = ((hi - (argb[i] >> 24))*7 + (hi-lo)/2) / (hi-lo);
                unsigned entry = n == 0 ? 0 : n == 7 ? 1 : n + 1;
                word |= (uint64_t)entry << (16 + 3*i);
            }
        }
    }
    rs_s3_store(out, (unsigned)word);
    rs_s3_store(out+4, (unsigned)(word >> 32));
}

static inline void rs_s3_encode(unsigned kind, const unsigned *argb, uint8_t *out)
{
    // Use the most distant visible pair for the colour axis. A block
    // with just one colour can use the same endpoint twice.
    unsigned a = 0, b = 0, best = 0, transparent = 0;
    for (unsigned i = 0; i < 16; ++i) {
        if (kind == 1 && argb[i] < 0x80000000u) {
            transparent |= 1u << i;
            continue;
        }
        if (!best) a = b = rs_s3_565(argb[i]);
        for (unsigned j = 0; j < i; ++j) {
            if (transparent & (1u << j)) continue;
            unsigned err = rs_s3_error(argb[i], argb[j]);
            if (err > best) {
                best = err;
                a = rs_s3_565(argb[i]);
                b = rs_s3_565(argb[j]);
            }
        }
    }
    if (transparent ? a > b : a < b) {
        unsigned tmp = a;
        a = b;
        b = tmp;
    }
    unsigned colors = a | (b << 16), entries = 0;
    unsigned three = kind == 1 && a <= b;
    unsigned palette[4];
    for (unsigned j = 0; j < 4-three; ++j)
        palette[j] = rs8_palette(colors, j, three);
    for (unsigned i = 0; i < 16; ++i) {
        unsigned entry = 3, error = ~0u;
        if (!(transparent & (1u << i))) {
            for (unsigned j = 0; j < 4-three; ++j) {
                unsigned d = rs_s3_error(argb[i], palette[j]);
                if (d < error) {
                    entry = j;
                    error = d;
                }
            }
        }
        entries |= entry << (2*i);
    }
    if (kind != 1) {
        rs_s3_alpha(kind, argb, out);
        out += 8;
    }
    rs_s3_store(out, colors);
    rs_s3_store(out+4, entries);
}

static inline void rs_s3_compress(unsigned kind, unsigned channels, unsigned width,
                                  unsigned height, const uint8_t *src, int row,
                                  uint8_t *dst, unsigned stride)
{
    for (unsigned y = 0; y < height; y += 4) {
        for (unsigned x = 0; x < width; x += 4) {
            unsigned argb[16];
            for (unsigned k = 0; k < 16; ++k) {
                unsigned u = x + k%4, v = y + k/4;
                if (u >= width) u = width - 1;
                if (v >= height) v = height - 1;
                const uint8_t *p = src + (int)v*row + u*channels;
                unsigned a = channels == 3 ? 255 : p[3];
                argb[k] = (a << 24) | (p[0] << 16) | (p[1] << 8) | p[2];
            }
            rs_s3_encode(kind, argb, dst + (y/4)*stride + (x/4)*(kind == 1 ? 8 : 16));
        }
    }
}
