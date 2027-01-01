// D3D9 volume levels are arrays of equal-pitch slices. DirectDraw can
// place each level separately. Never infer a mip address from its parent.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"

enum { RS8_VOLUME_MAX = 128 };
typedef struct {
    RS8Image image;
    unsigned depth, address_w, border;
} RS8Volume;
_Static_assert(sizeof(RS8Volume) == 100, "RS-GPU volume binding");

// The low sixteen sampler bits select cube descriptors. The corresponding
// upper bits select volumes. Neither flag changes the 2D packet layout.
static inline unsigned rs8_volume_bit(unsigned sampler)
{
    return 0x10000u << sampler;
}

static inline unsigned rs8_sampler_mask(unsigned mask)
{
    return mask | (mask << 16);
}

#if defined(RS_XPDM_GUEST) && !defined(RS_XPDM_DDI9)
// DDI 8 has only the original boolean for extended formats.
enum { RS8_VOLUME_ALL = 1 };
#else
// Format sets are cumulative. A signed-volume flag alone never enables
// sampling on a driver or host without the extended slice layout.
enum { RS8_VOLUME_EXTENDED = 1, RS8_VOLUME_SIGNED = 2,
       RS8_VOLUME_ALL = RS8_VOLUME_EXTENDED | RS8_VOLUME_SIGNED };

static inline int rs8_signed_uv(unsigned f)
{
    return (f >= RS8_V8U8 && f <= RS8_X8L8V8U8) || f == RS8_Q8W8V8U8 || f == RS8_V16U16;
}
#endif

static inline int rs8_volume_format(unsigned format, unsigned features)
{
    if (format == RS8_X8888 || format == RS8_8888) return 1;
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
    if (!(features & RS8_VOLUME_EXTENDED)) return 0;
    // Programmable samplers can read signed deltas without enabling
    // legacy 2D bump operations on the volume.
    if (rs8_signed_uv(format)) return (features & RS8_VOLUME_SIGNED) != 0;
#endif
#ifdef RS8_TEXTURE_PAIRS
    if (rs8_pair_format(format)) return 0;
#endif
    return features && !rs8_index_bytes(format) && rs8_matches_image(2, format);
}

static inline unsigned rs8_volume_row(unsigned format, unsigned width)
{
    unsigned block = rs8_block_bytes(format);
    return block ? block * ((width + 3) / 4) : rs8_pixel_bytes(format) * width;
}

static inline int rs8_volume_extent(unsigned size)
{
    return size && size <= RS8_VOLUME_MAX;
}

static inline unsigned rs8_volume_dim(unsigned size, unsigned level)
{
    unsigned n = size >> level;
    return n ? n : 1;
}

static inline int rs8_volume_valid(const RS8Image *s, unsigned depth, unsigned first, unsigned end)
{
    if (!rs8_volume_extent(s->width) || !rs8_volume_extent(s->height) || !rs8_volume_extent(depth) ||
        !rs8_volume_format(s->format, RS8_VOLUME_ALL) || !s->levels || s->levels > RS8_LODS) return 0;
    unsigned block = rs8_block_bytes(s->format);
    unsigned align = block ? 4 : rs8_pixel_bytes(s->format);
    for (unsigned i = 0; i < s->levels; ++i) {
        unsigned w = rs8_volume_dim(s->width, i), h = rs8_volume_dim(s->height, i);
        unsigned d = rs8_volume_dim(depth, i), pitch = s->pitch[i], at = s->offset[i];
        // The upper bounds make the product fit even with row padding.
        if (at < first || at > end || (at & (align - 1)) || (pitch & ((block ? block : align) - 1)) ||
            pitch < rs8_volume_row(s->format, w) || pitch > RS8_TEXTURE_PITCH ||
            pitch * rs8_rows(s->format, h) * d > end - at) return 0;
        if (w == 1 && h == 1 && d == 1 && i + 1 < s->levels) return 0;
    }
    return 1;
}
