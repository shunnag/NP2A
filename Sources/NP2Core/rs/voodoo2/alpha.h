// Voodoo2 §§5.17, 5.19. Alpha combiner and RGB565 destination.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_ALPHA_H
#define RS_V2_ALPHA_H

static inline bool v2_blend_factor(unsigned n)
{
    return n <= 7 || n == 15;
}

static inline bool v2_blend_valid(uint32_t mode, bool aux)
{
    if (!(mode & 16)) return true;
    // Each alpha multiplier supports only ZERO (0) and ONE (4).
    if (aux && (mode & 0xbb0000u)) return false;
    return v2_blend_factor((mode >> 8) & 15) && v2_blend_factor((mode >> 12) & 15);
}

static inline bool v2_alpha_valid(uint32_t path, uint32_t mode, bool textured, bool aux)
{
    unsigned other = (path >> 2) & 3, local = (path >> 5) & 3, scale = (path >> 19) & 7;
    if (other == 3 || local > 1 || scale > 4 || ((other == 1 || scale == 4) && !textured))
        return false;
    return v2_blend_valid(mode, aux);
}

// The alpha mask and colour key see the selected inputs before
// lighting and inversion. The alpha function sees the combined alpha.
static inline unsigned v2_iter_alpha(const V2Card *c, int dx, int dy)
{
    int64_t a = v2_plane(c, V2_A, dx, dy, 12);
    return a < 0 ? 0 : a > 255 ? 255 : (unsigned)a;
}

static inline unsigned v2_other_alpha(const V2Card *c, unsigned texture, unsigned iterated)
{
    unsigned sel = (c->reg[V2_COLOR_PATH/4] >> 2) & 3;
    return sel == 1 ? texture : sel == 2 ? c->reg[V2_COLOR1/4] >> 24 : iterated;
}

// CVG §§5.28-29. Both limit values are included before the optional
// per-channel inversion. Bit 27 selects the union of prohibited values.
static inline bool v2_chroma_match(const V2Card *c, uint32_t rgb)
{
    uint32_t lo = c->reg[V2_CHROMA_KEY/4], hi = c->reg[V2_CHROMA_RANGE/4];
    if (!(hi & (1u << 28))) return ((rgb ^ lo) & 0xffffff) == 0;
    unsigned reject = (hi >> 24) & 7;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned k = 8*i, v = (rgb >> k) & 255;
        if (v >= ((lo >> k) & 255) && v <= ((hi >> k) & 255)) reject ^= 1u << i;
    }
    return (hi & (1u << 27)) ? reject != 0 : reject == 7;
}

static inline unsigned v2_alpha_source(const V2Card *c, unsigned texture, int dx, int dy)
{
    uint32_t path = c->reg[V2_COLOR_PATH / 4];
    unsigned iterated = v2_iter_alpha(c, dx, dy);
    unsigned local = path & 32 ? c->reg[V2_COLOR0 / 4] >> 24 : iterated;
    unsigned other = v2_other_alpha(c, texture, iterated);
    unsigned m = (path >> 19) & 7;
    unsigned factor = m == 0 ? 0 : m == 2 ? other : m == 4 ? texture : local;
    if (!(path & (1u << 22))) factor ^= 255;
    int x = path & (1u << 17) ? 0 : (int)other;
    if (path & (1u << 18)) x -= (int)local;
    x = (x * (int)(factor + 1)) >> 8;
    if (path & (3u << 23)) x += (int)local;
    unsigned result = x < 0 ? 0 : x > 255 ? 255 : (unsigned)x;
    return path & (1u << 25) ? 255 - result : result;
}

static inline bool v2_alpha_pass(unsigned mode, unsigned a)
{
    unsigned ref = mode >> 24;
    return !(mode & 1) || (mode & (a < ref ? 2 : a == ref ? 4 : 8));
}

// A zeroed input followed by an add of the local constant has no
// dependency on any interpolator. Only fold a passing, opaque result.
// See alpha_source above for the general expression.
static inline bool v2_opaque_constant(const V2Card *c, unsigned mode)
{
    unsigned p = c->reg[V2_COLOR_PATH / 4];
    if ((p & ((3u << 17) | (3u << 5))) != ((1u << 17) | (1u << 5))) return false;
    unsigned a = (p & (3u << 23)) ? c->reg[V2_COLOR0 / 4] >> 24 : 0;
    if (p & (1u << 25)) a ^= 255;
    if (!v2_alpha_pass(mode, a)) return false;
    return !(mode & 16) || (mode & 0xff00) == 0x0400 ||
           ((mode & 0xff00) == 0x5100 && a == 255 && !(c->reg[V2_FBZ/4] & V2_DITHER_SUB));
}

static inline unsigned v2_alpha_result(unsigned mode, unsigned a, unsigned stored)
{
    if (!(mode & 16)) return a;
    unsigned flags = !(mode & (4u << 16)) | (!!(mode & (4u << 20)) << 1);
    return v2_aux_alpha(flags, a, stored);
}

static inline uint32_t v2_blend(unsigned mode, unsigned a, uint32_t src, uint16_t dst,
                                unsigned da, unsigned adjust, uint32_t prefog)
{
    return v2_blend_rgb((src & 0xffffffu) | (a << 24), dst, (mode >> 8) & 15,
                        (mode >> 12) & 15, adjust, da, prefog);
}

#endif
