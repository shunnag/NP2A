/* 3DFX_texture_compression_FXT1. Decode one 8x4, 128-bit block into
 * straight ARGB8888 before any texture key or filter is applied.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "texchroma.h"

#include "fxt1block.h"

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
