/* LFB colours are independent of vertex and constant colours.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

enum { LFB_ORDER = 3, LFB_BYTES = 4, LFB_WORDS = 8 };

static inline unsigned lfb_pair_swap(unsigned layout)
{
    // A 32-bit byte reversal also exchanges the two 16-bit positions.
    return !!(layout & LFB_BYTES) ^ !!(layout & LFB_WORDS);
}

static inline uint32_t lfb_shuffle32(uint32_t v, unsigned layout)
{
    if (layout & LFB_BYTES) v = __builtin_bswap32(v);
    if (layout & LFB_WORDS) v = (v << 16) | (v >> 16);
    return v;
}

static inline uint16_t lfb_decode32(uint32_t v, unsigned layout)
{
    return pixel565(pack_color(layout & LFB_ORDER, lfb_shuffle32(v, layout)));
}

static inline uint32_t lfb_encode32(uint16_t pixel, unsigned layout, unsigned format)
{
    unsigned r = pixel >> 11, g = (pixel >> 5) & 63, b = pixel & 31;
    if (layout & 1) { unsigned tmp = b; b = r; r = tmp; }
    unsigned rgb = ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    unsigned a = format == 5 ? 255 : 0;
    return lfb_shuffle32(layout & 2 ? (rgb << 8) | a : rgb | (a << 24), layout);
}

static inline uint16_t lfb_swap_rb(uint16_t pixel)
{
    return (uint16_t)((pixel & 0x07e0) | (pixel << 11) | (pixel >> 11));
}

// Layouts 0/1 put the X or alpha bit at bit 15. Layouts 2/3
// put it at bit 0. RGB565 has no such bit.
static inline uint16_t lfb_decode16(uint16_t v, unsigned layout, unsigned format)
{
    if (layout & LFB_BYTES) v = __builtin_bswap16(v);
    if (format) {
        if (layout & 2) v >>= 1;
        v = (uint16_t)(((v << 1) & 0xffc0) | ((v >> 4) & 0x20) | (v & 31));
    }
    return layout & 1 ? lfb_swap_rb(v) : v;
}

static inline uint16_t lfb_encode16(uint16_t pixel, unsigned layout, unsigned format)
{
    uint16_t v = layout & 1 ? lfb_swap_rb(pixel) : pixel;
    if (format) {
        unsigned a = format == 2;
        unsigned c = ((v >> 1) & 0x7fe0) | (v & 31);
        v = (uint16_t)(layout & 2 ? (c << 1) | a : c | (a << 15));
    }
    return layout & LFB_BYTES ? __builtin_bswap16(v) : v;
}

// In a write-only mapping the application may leave any subset of
// pixels alone. A 555 mapping cannot represent the low green bit.
// Compare in the mapped format before expanding the pixel again.
static inline uint16_t lfb_merge16(uint16_t previous, uint16_t v, unsigned layout, unsigned format)
{
    if (format && v == lfb_encode16(previous, layout, format)) return previous;
    return lfb_decode16(v, layout, format);
}
