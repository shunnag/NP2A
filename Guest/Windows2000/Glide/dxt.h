/* Glide 3 DXT transfers and expansion into the managed texture cache.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "texchroma.h"
#include "../../../Sources/NP2Core/rs/voodoo2/block8.h"

// A 4-wide DXT1 level has one packed 64-bit block per four rows. In
// Napalm memory it occupies the first half of each 128-bit block pair.
// Partial transfers number packed rows as in grTexDownloadMipMapLevel.
static inline unsigned dxt_offset(const Mip *m, unsigned row)
{
    return (row / 4) * 16 + (row & 3) * m->row;
}

static inline void dxt_upload(unsigned kind, const uint8_t *p, const Mip *src, const Mip *dst,
                              uint32_t *pixels, unsigned pitch, TexChroma key)
{
    unsigned tw = mip_coordinate(4, dst->width, src->width);
    unsigned th = mip_coordinate(4, dst->height, src->height);
    unsigned bytes = kind == 1 ? 8 : 16;
    unsigned step = src->row < 4 ? 16 : src->row * 4;
    for (unsigned y = 0; y < dst->height; y += th) {
        const uint8_t *block = p + (y / th) * step;
        for (unsigned x = 0; x < dst->width; x += tw, block += bytes) {
            // The address can be unaligned. DXT2/4 contain premultiplied
            // colour. Keep it as stored for the application's blend state.
            uint32_t w[4] = {0};
            if (kind == 1) __builtin_memcpy(w+2, block, 8);
            else __builtin_memcpy(w, block, 16);
            for (unsigned j = 0; j < th && y+j < dst->height; ++j) {
                unsigned sy = mip_coordinate(j, src->height, dst->height);
                uint32_t *row = pixels + (y+j) * pitch + x;
                for (unsigned i = 0; i < tw && x+i < dst->width; ++i) {
                    unsigned sx = mip_coordinate(i, src->width, dst->width);
                    uint32_t c = rs8_decode_block(kind, w[0], w[1], w[2], w[3], 4*sy + sx);
                    row[i] = key.enabled ? tex_chroma_sample(key.rgb, c) : c;
                }
            }
        }
    }
}
