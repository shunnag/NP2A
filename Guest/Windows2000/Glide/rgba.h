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

// H5 reads expose stencil in the most significant byte. Z32 writes
// instead take bits 31:8 as depth. Keep the D3D staging image in D24S8
// order and convert once at the Glide read boundary.
static inline void lfb_aux32_read(void *dst, const void *src, unsigned count)
{
    for (unsigned x = 0; x < count; ++x) {
        uint32_t cell;
        __builtin_memcpy(&cell, (const uint8_t *)src + 4*x, 4);
        cell = (cell >> 8) | (cell << 24);
        __builtin_memcpy((uint8_t *)dst + 4*x, &cell, 4);
    }
}

// A depth word is expanded by appending its most significant byte.
// The low byte of a D24S8 cell belongs to stencil, not to this write.
static inline uint32_t lfb_depth24(uint16_t z)
{
    return ((uint32_t)z << 16) | (z & 0xff00u);
}

typedef struct { uint32_t color, depth; } LfbPair32;

// Formats 12..14 share a single 32-bit swizzle across both planes.
static inline uint32_t lfb_pair32_encode(LfbPair32 p, unsigned layout, unsigned format)
{
    uint32_t rgb = lfb_rgba_encode(p.color, layout & LFB_ORDER, format - LFB_Z565);
    return lfb_shuffle32((p.depth & 0xffff0000u) | rgb, layout);
}

static inline LfbPair32 lfb_pair32_decode(LfbPair32 before, uint32_t stream,
                                        unsigned layout, unsigned format, unsigned alpha,
                                        int mapped)
{
    unsigned order = layout & LFB_ORDER;
    unsigned color = format - LFB_Z565;
    uint32_t pixel = lfb_shuffle32(stream, layout);
    uint32_t mask = color == 1 ? (order & 2 ? 0xfffe : 0x7fff) : 0xffff;
    // A lock is compared separately for each half. Do not quantize
    // untouched ARGB or Z24 channels on a write to the other half.
    if (!mapped || ((lfb_rgba_encode(before.color, order, color) ^ pixel) & mask))
        before.color = lfb_rgba_decode((uint16_t)pixel, order, color, alpha);
    if (!mapped || ((before.depth ^ pixel) & 0xffff0000u))
        before.depth = lfb_depth24((uint16_t)(pixel >> 16)) | (before.depth & 255);
    return before;
}
