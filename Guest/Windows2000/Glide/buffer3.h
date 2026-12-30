/* Glide 3 texture colour and auxiliary surfaces in physical TMU bytes.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "multibase.h"

enum { TEXTURE_BUFFER3 = 6, TEXTURE_AUX3 = 7 };
typedef struct {
    unsigned base, width, height, pitch;
} TextureBuffer3;

// Use exactly the placement that grTexSource and the download functions
// use, including the packed offsets of an odd-only or even-only chain.
// A table entry stays physical across a change in TEXUMA selection.
static inline int texture_buffer3(TextureBuffer3 *out, TexSpan window, unsigned start,
                                  const Texture2 *info, unsigned mask, unsigned rgba)
{
    Layout l;
    if (!info || (rgba ? info->format != ARGB8888 :
                  info->format != RGB565 && info->format != ARGB1555)) return 0;
    unsigned bytes = mip_layout3(&l, info, mask);
    if (!texture_fits(window, start, bytes)) return 0;
    const Mip *m = &l.level[l.count - 1];
    // The RS display driver's renderable extent is smaller than the
    // maximum size of a sampled image. Never silently crop a target.
    if (m->offset == ABSENT_MIP || m->width > 1024 || m->height > 1024) return 0;
    *out = (TextureBuffer3){window.start + start + m->offset, m->width, m->height, m->row};
    return 1;
}

static inline unsigned texture_buffer_end3(TextureBuffer3 b)
{
    return b.base + b.pitch * b.height;
}

static inline int texture_buffer_hit3(TextureBuffer3 b, unsigned start, unsigned end)
{
    return b.width && b.base < end && texture_buffer_end3(b) > start;
}

static inline int texture_buffer_pair3(TextureBuffer3 c, TextureBuffer3 z)
{
    return c.width && c.width == z.width && c.height == z.height &&
           !texture_buffer_hit3(c, z.base, texture_buffer_end3(z));
}
