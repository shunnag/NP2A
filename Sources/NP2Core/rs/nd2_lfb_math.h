// Glide linear writes start at the output of the colour combiner.
// No vertex interpolation, texture fetch or Z bias on these fragments.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "nd2_lfb.h"
#include "dither565.h"

static inline unsigned nd2_lfb_five(unsigned c)
{
    c &= 31;
    return (c << 3) | (c >> 2);
}

static inline uint32_t nd2_lfb_rgb(uint16_t word, unsigned five)
{
    unsigned r = nd2_lfb_five(word >> (five ? 10 : 11));
    unsigned g = (word >> 5) & 63;
    g = five ? nd2_lfb_five(g) : ((g << 2) | (g >> 4));
    return (r << 16) | (g << 8) | nd2_lfb_five(word);
}

typedef struct { uint32_t rgb, alpha, z; } ND2LfbSample;

// v has already passed through the 32-bit byte and word controls.
static inline ND2LfbSample nd2_lfb_decode(const ND2Lfb *p, uint32_t v)
{
    ND2LfbSample s = {0, p->alpha, p->depth};
    unsigned mode = p->format;
    if (mode == 15) {
        s.z = v & 65535;
        return s;
    }
    if (mode >= 12) {
        s.z = v >> 16;
        mode -= 12;
    }
    if (mode >= 4) {
        if (p->layout & 2) v = (v << 24) | (v >> 8);
        if (mode == 5) s.alpha = v >> 24;
        s.rgb = v & 0xffffff;
    } else {
        if (mode == 2) s.alpha = (v & (p->layout & 2 ? 1 : 0x8000)) ? 255 : 0;
        if (mode && (p->layout & 2)) v >>= 1;
        s.rgb = nd2_lfb_rgb((uint16_t)v, mode);
    }
    if (p->layout & 1) s.rgb = (s.rgb >> 16) | (s.rgb & 0xff00) | ((s.rgb & 255) << 16);
    return s;
}

static inline bool nd2_lfb_compare(unsigned func, unsigned a, unsigned b)
{
    return (func & (a < b ? 1u : a == b ? 2u : 4u)) != 0;
}

static inline unsigned nd2_lfb_fog(const ND2Lfb *p, ND2LfbSample s)
{
    if ((p->fog & 255) == 1) return s.alpha;
    if ((p->fog & 255) == 3) return s.z >> 8;
    unsigned i = s.z >> 10;
    if (i == 63) return p->fog_table[i];
    unsigned k = (s.z >> 2) & 255;
    return (p->fog_table[i] * (256 - k) + p->fog_table[i + 1] * k) >> 8;
}

static inline uint16_t nd2_lfb_blended(const ND2Lfb *p, ND2LfbSample s, uint16_t to,
                                        unsigned x, unsigned y, unsigned stored)
{
    uint32_t rgb = s.rgb;
    unsigned five = nd2_lfb_1555(p), dither = p->dither & 3;
    unsigned da = five ? (to >> 15) * 255u : nd2_lfb_alpha(p) ? stored & 255 : 255;
    unsigned op = (p->dither >> 4) & 3;
    if (p->fog || p->src != 4 || p->dst || op) {
        unsigned fog = p->fog ? nd2_lfb_fog(p, s) + 1 : 0;
        unsigned target = nd2_lfb_rgb(to, five);
        unsigned adjust = dither == 2 ? v2_dither_sub(x, y) : 0;
        rgb = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            unsigned before = (s.rgb >> shift) & 255, dst = (target >> shift) & 255;
            unsigned input = p->fog & ND2_LFB_MULT2 ? 0 : before;
            unsigned tint = p->fog & ND2_LFB_ADD2 ? 0 : (p->fog_color >> shift) & 255;
            unsigned src = (input * (256 - fog) + tint * fog) >> 8;
            dst += !five && shift == 8 ? adjust >> 1 : adjust;
            rgb |= v2_h5_channel(p->src, p->dst, s.alpha, da, src, dst, before, op) << shift;
        }
    }
    if (five) {
        unsigned alpha = v2_h5_alpha(p->dither >> 2, s.alpha, da, (p->dither >> 6) & 3);
        return v2_pack_1555(rgb, alpha, x, y, dither);
    }
    if (dither) return v2_dither(rgb, x, y, dither == 1);
    return (uint16_t)(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31));
}

enum { ND2_LFB_PASS, ND2_LFB_REJECT_Z, ND2_LFB_REJECT_KEY, ND2_LFB_REJECT_ALPHA, ND2_LFB_REJECT_STENCIL };
static inline unsigned nd2_lfb_test_pixel(const ND2Lfb *p, ND2LfbSample s, unsigned stored)
{
    if (p->mode && !nd2_lfb_alpha(p) && !nd2_lfb_compare(p->compare, p->mode >= 3 ? p->depth : s.z, stored))
        return ND2_LFB_REJECT_Z;
    if (p->chroma && (p->chroma == 1 ? s.rgb == p->key : nd2_rgb_in_range(s.rgb, p->key, p->chroma)))
        return ND2_LFB_REJECT_KEY;
    return nd2_lfb_compare(p->test, s.alpha, p->reference) ? ND2_LFB_PASS : ND2_LFB_REJECT_ALPHA;
}

// H5 writes supply Z24. A 16-bit source repeats its high byte.
// In Z32 the low byte is fractional Z, never stencil or alpha.
static inline ND2LfbSample nd2_lfb_decode32(const ND2Lfb *p, uint32_t v)
{
    if (p->format == 8 || p->format == 15) {
        unsigned z = p->format == 8 ? v >> 8 : (v << 8) | (v >> 8);
        return (ND2LfbSample){p->wide.constant & 0xffffff, p->alpha, z};
    }
    ND2LfbSample s = nd2_lfb_decode(p, v);
    if (p->format >= 12) s.z = (s.z << 8) | (s.z >> 8);
    return s;
}

// On 32-bit pages, use normalized byte factors as for the RGBA
// triangle path. Both equations read the original destination.
static inline int nd2_lfb_scale32(unsigned factor, unsigned sa, unsigned da,
                                  unsigned same, unsigned other, unsigned special)
{
    switch (factor) {
    case 1: return sa;
    case 2: return other;
    case 3: return da;
    case 4: return 255;
    case 5: return 255 - sa;
    case 6: return 255 - other;
    case 7: return 255 - da;
    case 8: return same;
    case 9: return 255 - same;
    case 15: return special;
    default: return 0;
    }
}

static inline uint32_t nd2_lfb_blended32(const ND2Lfb *p, ND2LfbSample s, uint32_t old)
{
    const ND2Lfb32 *a = &p->wide;
    unsigned sa = s.alpha, da = old >> 24, sat = sa < 255 - da ? sa : 255 - da;
    uint32_t color = old;
    // The fog unit addresses its table with the upper 16 bits.
    s.z >>= 8;
    unsigned fog = p->fog ? nd2_lfb_fog(p, s) + 1 : 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        unsigned bit = shift == 24 ? 8 : 4u >> (shift / 8);
        if (!(p->write_rgb & bit)) continue;
        unsigned src = sa, dst = (old >> shift) & 255;
        unsigned before = sa, left = a->alpha_src, right = a->alpha_dst, op = a->alpha_op;
        if (shift != 24) {
            before = (s.rgb >> shift) & 255;
            unsigned input = p->fog & ND2_LFB_MULT2 ? 0 : before;
            unsigned tint = p->fog & ND2_LFB_ADD2 ? 0 : (p->fog_color >> shift) & 255;
            src = (input * (256 - fog) + tint * fog) >> 8;
            left = a->rgb_src;
            right = a->rgb_dst;
            op = a->rgb_op;
        }
        int x = (int)src * nd2_lfb_scale32(left, sa, da, src, dst, sat);
        int y = (int)dst * nd2_lfb_scale32(right, sa, da, dst, src, before);
        int sum = op == 1 ? x - y : op == 2 ? y - x : x + y;
        unsigned value = sum <= 0 ? 0 : sum >= 255*255 ? 255 : (sum + 127) / 255;
        color = (color & ~(255u << shift)) | (value << shift);
    }
    return color;
}
