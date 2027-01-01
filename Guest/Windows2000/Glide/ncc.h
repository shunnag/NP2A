/* Narrow channel compressed YIQ 4:2:2 and AYIQ 8:4:2:2 texels.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stddef.h>
#include <stdint.h>

// Win32 GuNccTable. The board is programmed from the final twelve
// words, even if the unpacked editor data in front of them differs.
typedef struct {
    uint8_t y[16];
    int16_t i[4][3], q[4][3];
    uint32_t packed[12];
} NccTable;
_Static_assert(offsetof(NccTable, packed) == 64 && sizeof(NccTable) == 112, "GuNccTable ABI");

typedef struct {
    uint32_t words[12], rgb[256];
} NccLookup;

static inline int ncc_delta(unsigned value)
{
    return (int)((value & 511u) ^ 256u) - 256;
}

static inline int ncc_update(NccLookup *lut, const void *data, int first, int last)
{
    if (!data || first < 0 || last < first || last >= 12) return 0;
    const unsigned char *p = (const unsigned char *)data + offsetof(NccTable, packed);
    // Accept unaligned application storage. Partial downloads index
    // the original table, just like updates to a palette.
    for (int k = first; k <= last; ++k) {
        const unsigned char *w = p + k * 4;
        lut->words[k] = w[0] | w[1] << 8 | w[2] << 16 | (uint32_t)w[3] << 24;
    }
    for (unsigned n = 0; n < 256; ++n) {
        int y = (lut->words[n >> 6] >> (8 * ((n >> 4) & 3))) & 255;
        unsigned i = lut->words[4 + ((n >> 2) & 3)], q = lut->words[8 + (n & 3)];
        unsigned rgb = 0;
        for (unsigned channel = 0; channel < 3; ++channel) {
            unsigned shift = 9 * channel;
            int v = y + ncc_delta(i >> shift) + ncc_delta(q >> shift);
            rgb |= (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * channel);
        }
        lut->rgb[n] = rgb;
    }
    return 1;
}

static inline uint32_t ncc_texel(const NccLookup *lut, unsigned pixel, int alpha)
{
    return lut->rgb[pixel & 255u] | (alpha ? (pixel & 0xff00u) << 16 : 0xff000000u);
}
