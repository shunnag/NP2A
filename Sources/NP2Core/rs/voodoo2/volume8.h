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

static inline int rs8_volume_format(unsigned format)
{
    return format == RS8_X8888 || format == RS8_8888;
}

static inline int rs8_volume_extent(unsigned size)
{
    return size <= RS8_VOLUME_MAX && rs8_dimension(size);
}

static inline unsigned rs8_volume_dim(unsigned size, unsigned level)
{
    unsigned n = size >> level;
    return n ? n : 1;
}

static inline int rs8_volume_valid(const RS8Image *s, unsigned depth, unsigned first, unsigned end)
{
    if (!rs8_volume_extent(s->width) || !rs8_volume_extent(s->height) || !rs8_volume_extent(depth) ||
        !rs8_volume_format(s->format) || !s->levels || s->levels > RS8_LODS) return 0;
    unsigned step = rs8_pixel_bytes(s->format);
    for (unsigned i = 0; i < s->levels; ++i) {
        unsigned w = rs8_volume_dim(s->width, i), h = rs8_volume_dim(s->height, i);
        unsigned d = rs8_volume_dim(depth, i), pitch = s->pitch[i], at = s->offset[i];
        // The upper bounds make the product fit even with row padding.
        if (at < first || at > end || ((at | pitch) & (step - 1)) ||
            pitch < step * w || pitch > RS8_TEXTURE_PITCH || pitch * h * d > end - at) return 0;
        if (w == 1 && h == 1 && d == 1 && i + 1 < s->levels) return 0;
    }
    return 1;
}
