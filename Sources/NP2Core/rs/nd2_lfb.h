// Optional linear framebuffer writes on the RS-GPU adapter. Both the
// source window and its destinations belong to the display aperture.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <stdint.h>

enum {
    ND2_LFB_QUERY = 0x52534c51, ND2_LFB_REPLY = 0x4c460001,
    ND2_LFB_BEGIN = 0x52534c42, ND2_LFB_END = 0x52534c45
};

// Fields are values or byte offsets, never addresses in the caller.
// Zero window means the normal memory mapping. Front colour can be at
// offset zero. An absent Z surface has zero offset and stride.
typedef struct {
    uint32_t version, window, stride, format, layout, origin;
    uint32_t width, height, color, pitch, z, z_pitch;
    uint32_t left, top, right, bottom;
    uint32_t alpha, depth, mode, compare, write_z, write_rgb;
    uint32_t chroma, key, test, reference, src, dst, dither;
    uint32_t fog, fog_color;
    uint8_t fog_table[64];
} ND2Lfb;
_Static_assert(sizeof(ND2Lfb) == 188, "NT5 LFB request layout");

static inline unsigned nd2_lfb_size(unsigned format)
{
    return format <= 2 || format == 15 ? 2 :
           format == 4 || format == 5 || (format >= 12 && format <= 14) ? 4 : 0;
}

static inline int nd2_lfb_span(uint32_t base, uint32_t pitch, unsigned line, unsigned rows)
{
    return !((base | pitch) & 3) && pitch >= line && pitch <= 4096 &&
           base <= 64u * 1024 * 1024 - rows * pitch;
}

static inline int nd2_lfb_blend(unsigned f)
{
    return f <= 7 || f == 15;
}

// Use the same checks at bind and when restoring an in-progress lock.
// All additions below are bounded by the span tests and the mode.
static inline int nd2_lfb_valid(const ND2Lfb *p, unsigned width, unsigned height, unsigned scan)
{
    enum { HEAP = 3 * 1024 * 1024 };
    unsigned bytes = nd2_lfb_size(p->format);
    if (p->version != ND2_LFB_REPLY || !bytes || p->layout > 15 || p->origin > 1 ||
        !width || width > 1024 || (width & 1) || !height || height > 768 ||
        p->width != width || p->height != height || p->left > width || p->right > width ||
        p->top > height || p->bottom > height || p->alpha > 255 || p->depth > 65535 ||
        p->mode > 4 || p->compare > 7 || p->write_z > 1 || p->write_rgb > 1 ||
        p->chroma > 1 || p->key > 0xffffff || p->test > 7 || p->reference > 255 ||
        !nd2_lfb_blend(p->src) || !nd2_lfb_blend(p->dst) || p->dither > 2 ||
        p->fog > 4 || p->fog_color > 0xffffff) return 0;
    if (!nd2_lfb_span(p->window, p->stride, width * bytes, height) || p->window < HEAP ||
        !nd2_lfb_span(scan, width * 2, width * 2, height)) return 0;
    unsigned end = p->window + p->stride * height, visible = scan + width * 2 * height;
    if (p->window < visible && end > scan) return 0;
    if (p->format == 15) {
        if (p->color || p->pitch || p->write_rgb || !p->z) return 0;
    } else if (!nd2_lfb_span(p->color, p->pitch, width * 2, height) ||
               (p->color < HEAP && (p->color || p->pitch != width * 2))) return 0;
    unsigned rgb = p->color + p->pitch * height;
    if ((p->color < end && rgb > p->window) ||
        (p->color < visible && rgb > scan && (p->color != scan || rgb != visible))) return 0;
    if (!p->z) return !p->z_pitch && !p->mode && !p->write_z && p->format < 12;
    if (p->z < HEAP || !nd2_lfb_span(p->z, p->z_pitch, width * 2, height)) return 0;
    unsigned z_end = p->z + p->z_pitch * height;
    return (p->z >= end || z_end <= p->window) && (p->z >= visible || z_end <= scan) &&
           (p->z >= rgb || z_end <= p->color);
}
