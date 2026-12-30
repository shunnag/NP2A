/* Glide 3 raw LFB transfers on a 32-bit colour page.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "lfb.h"
#include "../../../Sources/NP2Core/rs/nd2_lfb_math.h"

// Convert the application's stream to a canonical ARGB word. A 1555
// source carries its own alpha bit, even when alpha is the low bit.
static inline uint32_t lfb_rgba_decode(uint32_t src, unsigned layout, unsigned format, unsigned alpha)
{
    uint32_t rgb;
    if (format >= 4) {
        rgb = pack_color(layout & LFB_ORDER, lfb_shuffle32(src, layout));
        if (format == 5) return rgb;
    } else {
        // Expand 555 directly. Passing green through six bits would
        // replicate its most significant bit twice.
        uint16_t v = (uint16_t)src;
        if (layout & LFB_BYTES) v = __builtin_bswap16(v);
        if (format == 2) alpha = v & (layout & 2 ? 1 : 0x8000) ? 255 : 0;
        if (format && (layout & 2)) v >>= 1;
        rgb = pack_color(layout & 1, nd2_lfb_rgb(v, format));
    }
    return (rgb & 0xffffff) | (alpha << 24);
}

// A write-only lock cannot tell us which addresses were touched.
// Encode the initial word for comparison so that a narrower view never
// quantizes neighbouring pixels when it is unlocked.
static inline uint32_t lfb_rgba_encode(uint32_t pixel, unsigned layout, unsigned format)
{
    if (format >= 4) {
        uint32_t v = pack_color(layout & 1, pixel);
        if (format == 4) v &= 0xffffff;
        if (layout & 2) v = (v << 8) | (v >> 24);
        return lfb_shuffle32(v, layout);
    }
    if (format == 2 && !(pixel & 0x80000000u)) format = 1;
    return lfb_encode16(pixel565(pixel), layout, format);
}
