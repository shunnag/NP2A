// Direct3D 9 implicit mip layouts. Only the top level is visible to
// DirectDraw. Both sides derive exactly the same packed tail.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"

enum { RS8_AUTOGEN = 0x4d395352u, RS8_AUTOGEN_VERSION = 0x10000 };
typedef struct {
    unsigned version, size, filter, format, width, height, count;
    struct { unsigned base, pitch; } face[6];
} RS8AutoMip;
_Static_assert(sizeof(RS8AutoMip) == 76, "RS9 mip generation packet");

static inline int rs8_auto_format(unsigned format)
{
    return format == RS8_8888 || format == RS8_X8888;
}

// Managed D3D9 textures with a complete chain can arrive as a
// multi-level system image and a single, non-lockable local surface.
// Reserve the extra bytes at DdCreateSurface, owned by the same DD
// allocation. The caller supplies only the first level. Return the
// total length, including padding between compressed or RGB levels.
static inline unsigned rs8_mip_storage(RS8Image *image, unsigned limit)
{
    unsigned w = image->width, h = image->height;
    unsigned block = rs8_block_bytes(image->format);
    unsigned step = block ? block : rs8_pixel_bytes(image->format);
    if (!step || !rs8_extent(w) || !rs8_extent(h) || image->levels != 1) return 0;
    unsigned pitch = rs8_pitch_at(image, 0), base = rs8_offset_at(image, 0);
    if (!pitch || pitch > ((unsigned)RS8_TEXTURE_PITCH << rs8_pitch_shift(image->format)) || base >= limit) return 0;
    unsigned bytes = pitch * rs8_rows(image->format, h);
    while (w > 1 || h > 1) {
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        pitch = block ? ((w + 3) >> 2) * block : (w * step + 3) & ~3u;
        if (!rs8_append_level(image, base + bytes, pitch)) return 0;
        bytes += pitch * rs8_rows(image->format, h);
    }
    return rs8_image_valid(image, 0, limit) ? bytes : 0;
}
