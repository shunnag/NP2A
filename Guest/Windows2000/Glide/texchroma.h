/* Glide 3 TEXCHROMA works on each TMU texel before the texture filter.
 * The source in TMU memory is never changed.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdbool.h>
#include "layout.h"
#include "combine.h"
#include "../../../Sources/NP2Core/rs/nd2_lfb_math.h"

typedef struct {
    KeyRange rgb;
    uint32_t enabled;
} TexChroma;

static inline int tex_chroma_valid(TexChroma key)
{
    return key.enabled <= 1 && !((key.rgb.low | key.rgb.high) >> 24) &&
           nd2_rgb_in_range(key.rgb.low, key.rgb.low, key.rgb.high);
}

static inline KeyRange tex_chroma_range(unsigned order, uint32_t a, uint32_t b)
{
    return key_interval(pack_color(order, a), (pack_color(order, b) << 8) | RANGE_ON);
}

// A matching RGB565 texel also needs zero alpha, so convert the three
// native 16-bit formats to ARGB8888 while keying is active.
static inline uint32_t tex_chroma_argb16(unsigned format, uint16_t word)
{
    if (format == ARGB4444) {
        unsigned a = word >> 12, r = word >> 8 & 15, g = word >> 4 & 15, b = word & 15;
        return ((a << 24) | (r << 16) | (g << 8) | b) * 17u;
    }
    unsigned opaque = format == RGB565 || (word & 0x8000);
    return nd2_lfb_rgb(word, format == ARGB1555) | (opaque ? 0xff000000u : 0);
}

static inline uint32_t tex_chroma_sample(KeyRange range, uint32_t color)
{
    return nd2_rgb_in_range(color, range.low, range.high) ? 0 : color;
}
