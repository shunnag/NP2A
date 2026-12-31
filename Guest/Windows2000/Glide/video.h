/* Packed Glide 3 video textures. Convert before chroma keying and
 * filtering, using the same studio-range BT.601 as RS-GPU StretchRect.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "texchroma.h"
#include "../../../Sources/NP2Core/rs/voodoo2/channels8.h"

static inline uint32_t video_sample(unsigned format, const uint8_t *row, unsigned x)
{
    uint32_t value;
    if (format == AYUV_444) {
        __builtin_memcpy(&value, row + x*4, 4);
        uint32_t rgb = rs8_yuv_rgb((value >> 16) & 255, (value >> 8) & 255, value & 255);
        return (value & 0xff000000u) | (rgb & 0xffffff);
    }
    __builtin_memcpy(&value, row + (x/2)*4, 4);
    return rs8_422_color(value, x, format == UYVY_422);
}

static inline void video_upload(unsigned format, const uint8_t *p, const Mip *src, const Mip *dst,
                                uint32_t *pixels, unsigned pitch, TexChroma key)
{
    for (unsigned y = 0; y < dst->height; ++y) {
        unsigned sy = mip_coordinate(y, src->height, dst->height);
        const uint8_t *row = p + sy*src->row;
        for (unsigned x = 0; x < dst->width; ++x) {
            unsigned sx = mip_coordinate(x, src->width, dst->width);
            uint32_t c = video_sample(format, row, sx);
            pixels[y*pitch+x] = key.enabled ? tex_chroma_sample(key.rgb, c) : c;
        }
    }
}
