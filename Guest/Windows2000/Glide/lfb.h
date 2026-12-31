/* LFB colours are independent of vertex and constant colours.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"
#include "../../../Sources/NP2Core/rs/nd2_lfb.h"

enum { LFB_ORDER = 3, LFB_BYTES = 4, LFB_WORDS = 8 };
enum { LFB_Z32 = 8, LFB_Z565 = 12, LFB_Z555, LFB_Z1555, LFB_ZA16 };

// VirtualQuery verifies only the suffix starting at this page. Accept
// exactly the two DdMapMemory sizes, never a mixed or resized mapping.
enum { LFB_LIMIT = 64u * 1024 * 1024, LFB_EXTENDED = 192u * 1024 * 1024 };
typedef struct { uint32_t base, first, limit; } LfbMapping;

static inline int lfb_contains(const LfbMapping *m, uint32_t address, uint32_t bytes)
{
    return m->base && address >= m->first && bytes && bytes <= m->limit &&
           address - m->base <= m->limit - bytes;
}

static inline int lfb_mapping(LfbMapping *m, uint32_t base, uint32_t first, uint32_t size,
                              uint32_t address, uint32_t bytes)
{
    if (!base || first < base || first - base >= LFB_EXTENDED || !size ||
        size > LFB_EXTENDED - (first - base)) return 0;
    uint32_t limit = first - base + size;
    LfbMapping next = {base, first, limit};
    if ((limit != LFB_LIMIT && limit != LFB_EXTENDED) || base > UINT32_MAX - (limit - 1) ||
        (m->base && (base != m->base || limit != m->limit)) ||
        !lfb_contains(&next, address, bytes)) return 0;
    *m = next;
    return 1;
}

static inline int lfb_combined(unsigned format)
{
    return format >= LFB_Z565 && format <= LFB_Z1555;
}

static inline int lfb_write_format(unsigned buffer, unsigned format)
{
#ifdef RS_GLIDE3
    if (buffer == AUX_BUFFER && format == LFB_Z32) return 1;
#endif
    if (buffer == AUX_BUFFER) return format == LFB_ZA16;
    return buffer <= BACK && (format <= 2 || format == 4 || format == 5 || lfb_combined(format));
}

static inline unsigned lfb_pair_swap(unsigned layout)
{
    // A 32-bit byte reversal also exchanges the two 16-bit positions.
    return !!(layout & LFB_BYTES) ^ !!(layout & LFB_WORDS);
}

static inline uint32_t lfb_shuffle32(uint32_t v, unsigned layout)
{
    return nd2_lfb_shuffle32(v, layout);
}

static inline uint16_t lfb_decode32(uint32_t v, unsigned layout)
{
    return pixel565(pack_color(layout & LFB_ORDER, lfb_shuffle32(v, layout)));
}

static inline uint32_t lfb_encode32(uint16_t pixel, unsigned layout, unsigned format)
{
    return nd2_lfb_encode32(pixel, layout, format);
}

static inline uint16_t lfb_swap_rb(uint16_t pixel)
{
    return nd2_lfb_swap_rb(pixel);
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
    return nd2_lfb_encode16(pixel, layout, format);
}

// Each lookup maps a native RGB565 value into the application's
// byte order. Only the current lock's layout has to be resident.
typedef struct {
    uint32_t encoded[65536];
    unsigned layout, format, valid;
} LfbTable;

static inline void lfb_prepare(LfbTable *t, unsigned layout, unsigned format)
{
    if (t->valid && t->layout == layout && t->format == format) return;
    for (unsigned i = 0; i < 65536; ++i)
        t->encoded[i] = format >= 4 ? lfb_encode32(i, layout, format) : lfb_encode16(i, layout, format);
    t->layout = layout;
    t->format = format;
    t->valid = 1;
}

// The three display modes have even widths. A pair of 16-bit pixels
// never straddles two rows. Compare in the mapped format on unlock,
// since a 555 mapping cannot represent the low green bit of a 565 pixel.
static inline int lfb_row(const LfbTable *t, uint16_t *screen, void *mapping, unsigned width, int commit)
{
    int changed = 0;
    if (t->format >= 4) {
        uint32_t *row = mapping;
        for (unsigned x = 0; x < width; ++x) {
            uint32_t initial = t->encoded[screen[x]];
            if (!commit) row[x] = initial;
            else if (row[x] != initial) {
                screen[x] = lfb_decode32(row[x], t->layout);
                changed = 1;
            }
        }
    } else {
        uint16_t *row = mapping;
        unsigned swap = lfb_pair_swap(t->layout);
        for (unsigned x = 0; x < width; ++x) {
            uint16_t initial = (uint16_t)t->encoded[screen[x]];
            if (!commit) row[x ^ swap] = initial;
            else if (row[x ^ swap] != initial) {
                screen[x] = lfb_decode16(row[x ^ swap], t->layout, t->format);
                changed = 1;
            }
        }
    }
    return changed;
}

// The CVG Glide test programs put RGB in the low word and depth in
// the high word. Apply the 32-bit lane swaps once to the entire pair.
enum { LFB_COLOR_DIRTY = 1, LFB_DEPTH_DIRTY = 2 };
static inline unsigned lfb_combined_row(const LfbTable *t, uint16_t *screen, uint16_t *depth,
                                        uint32_t *row, unsigned width, unsigned layout, int commit)
{
    unsigned dirty = 0;
    for (unsigned x = 0; x < width; ++x) {
        uint16_t initial = (uint16_t)t->encoded[screen[x]];
        if (!commit) {
            row[x] = lfb_shuffle32(((uint32_t)depth[x] << 16) | initial, layout);
            continue;
        }
        uint32_t v = lfb_shuffle32(row[x], layout);
        // A depth-only edit in a 555 mapping must preserve green bit 5.
        if ((uint16_t)v != initial) {
            screen[x] = lfb_decode16((uint16_t)v, t->layout, t->format);
            dirty |= LFB_COLOR_DIRTY;
        }
        if ((v >> 16) != depth[x]) {
            depth[x] = (uint16_t)(v >> 16);
            dirty |= LFB_DEPTH_DIRTY;
        }
    }
    return dirty;
}

enum { LFB_RLE16 = 0x80, LFB_RUN_MAX = 0x7fff };

// guEncodeRLE16 is a size query when dest is NULL. Runs span rows.
// The low word holds the full RGB565 value, including its high bit.
// The high word is a positive signed count, never a wrapped length.
static inline int lfb_encode_rle16(void *dest, const void *src, unsigned width, unsigned height)
{
    if (!src || !width || !height || height > (INT32_MAX / 4u) / width) return 0;
    const uint8_t *p = src;
    unsigned pixels = width * height, bytes = 0;
    while (pixels) {
        uint16_t color;
        __builtin_memcpy(&color, p, sizeof color);
        unsigned n = 1;
        while (n < pixels && n < LFB_RUN_MAX) {
            uint16_t next;
            __builtin_memcpy(&next, p + 2*n, sizeof next);
            if (next != color) break;
            ++n;
        }
        if (dest) {
            uint32_t pair = (n << 16) | color;
            __builtin_memcpy((uint8_t *)dest + bytes, &pair, sizeof pair);
        }
        p += 2*n;
        pixels -= n;
        bytes += 4;
    }
    return (int)bytes;
}

// Expand into private storage before touching the display or opening
// a write lock. The API has no compressed-size argument. Limit the
// number of records even for a stream of ignored negative counts.
static inline int lfb_expand_rle16(uint16_t *out, unsigned pixels, const void *src, unsigned records)
{
    if (!out || !src || !pixels) return 0;
    const uint8_t *p = src;
    while (pixels) {
        if (!records) return 0;
        --records;
        uint32_t pair;
        __builtin_memcpy(&pair, p, sizeof pair);
        p += 4;
        unsigned n = pair >> 16;
        if (n > LFB_RUN_MAX) continue;
        if (!n || n > pixels) return 0;
        for (unsigned i = 0; i < n; ++i) out[i] = (uint16_t)pair;
        out += n;
        pixels -= n;
    }
    return 1;
}

// Mapped video pages have a bulk REP MOVSD path on RS. A region
// may start on an odd byte or end with an unpaired pixel.
static inline void lfb_copy(void *dst, const void *src, unsigned pixels)
{
#if defined(__i386__)
    unsigned n = pixels / 2;
    __asm__ volatile("rep movsl" : "+D"(dst), "+S"(src), "+c"(n) :: "memory");
    if (pixels & 1) __builtin_memcpy(dst, src, sizeof(uint16_t));
#else
    __builtin_memcpy(dst, src, pixels * sizeof(uint16_t));
#endif
}
