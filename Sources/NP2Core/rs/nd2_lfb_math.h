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

// The destination is RGB565, hence its alpha is always 255. Selector
// 15 is source saturation on the left and pre-fog colour on the right.
static inline unsigned nd2_lfb_factor(unsigned op, unsigned alpha, unsigned other,
                                      unsigned prefog, bool source)
{
    switch (op) {
    case 1: return alpha + 1;
    case 2: return other + 1;
    case 3: case 4: return 256;
    case 5: return 256 - alpha;
    case 6: return 256 - other;
    case 7: return 1;
    case 15: return source ? 1 + !!alpha : prefog + 1;
    default: return 0;
    }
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
                                        unsigned x, unsigned y)
{
    uint32_t rgb = s.rgb;
    if (p->fog || p->src != 4 || p->dst) {
        unsigned fog = p->fog ? nd2_lfb_fog(p, s) + 1 : 0;
        unsigned target = nd2_lfb_rgb(to, 0);
        rgb = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            unsigned before = (s.rgb >> shift) & 255, dst = (target >> shift) & 255;
            unsigned input = p->fog & ND2_LFB_MULT2 ? 0 : before;
            unsigned tint = p->fog & ND2_LFB_ADD2 ? 0 : (p->fog_color >> shift) & 255;
            unsigned src = (input * (256 - fog) + tint * fog) >> 8;
            unsigned a = nd2_lfb_factor(p->src, s.alpha, dst, before, true);
            unsigned b = nd2_lfb_factor(p->dst, s.alpha, src, before, false);
            unsigned c = (a * src + b * dst) >> 8;
            rgb |= (c < 255 ? c : 255) << shift;
        }
    }
    if (p->dither) return v2_dither(rgb, x, y, p->dither == 1);
    return (uint16_t)(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31));
}

static inline bool nd2_lfb_pass(const ND2Lfb *p, ND2LfbSample s, unsigned stored)
{
    if (p->mode && !nd2_lfb_compare(p->compare, p->mode >= 3 ? p->depth : s.z, stored)) return false;
    return (!p->chroma || s.rgb != p->key) && nd2_lfb_compare(p->test, s.alpha, p->reference);
}
