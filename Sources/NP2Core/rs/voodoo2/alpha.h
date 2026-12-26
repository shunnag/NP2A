// Voodoo2 §§5.17, 5.19. Alpha combiner and RGB565 destination.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_ALPHA_H
#define RS_V2_ALPHA_H

static inline bool v2_blend_factor(unsigned n)
{
    return n <= 2 || (n >= 4 && n <= 6);
}

static inline bool v2_alpha_valid(uint32_t path, uint32_t mode, bool textured)
{
    unsigned other = (path >> 2) & 3, local = (path >> 5) & 3, scale = (path >> 19) & 7;
    if (other == 3 || local > 1 || scale > 4 || ((other == 1 || scale == 4) && !textured))
        return false;
    return !(mode & 16) || (v2_blend_factor((mode >> 8) & 15) && v2_blend_factor((mode >> 12) & 15));
}

static inline unsigned v2_alpha_source(const V2Card *c, unsigned texture, int dx, int dy)
{
    uint32_t path = c->reg[V2_COLOR_PATH / 4];
    int64_t a = v2_plane(c, 0x30, dx, dy, 12);
    unsigned iterated = a < 0 ? 0 : a > 255 ? 255 : (unsigned)a;
    unsigned local = path & 32 ? c->reg[V2_COLOR0 / 4] >> 24 : iterated;
    unsigned sel = (path >> 2) & 3;
    unsigned other = sel == 1 ? texture : sel == 2 ? c->reg[V2_COLOR1 / 4] >> 24 : iterated;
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
           ((mode & 0xff00) == 0x5100 && a == 255);
}

static inline unsigned v2_factor(unsigned n, unsigned a)
{
    return n == 0 ? 0 : n == 1 ? a + 1 : n == 4 ? 256 : 256 - a;
}

static inline uint32_t v2_blend(unsigned mode, unsigned a, uint32_t src, uint16_t dst)
{
    unsigned fs = (mode >> 8) & 15, fd = (mode >> 12) & 15;
    unsigned s = v2_factor(fs, a), d = v2_factor(fd, a);
    unsigned color = v2_expand565(dst), result = 0;
    for (int i = 0; i <= 16; i += 8) {
        // A_COLOR uses the other operand, independently in each channel.
        unsigned x = (src >> i) & 255, y = (color >> i) & 255;
        unsigned u = fs == 2 ? y + 1 : fs == 6 ? 256 - y : s;
        unsigned w = fd == 2 ? x + 1 : fd == 6 ? 256 - x : d;
        unsigned v = (x * u + y * w) >> 8;
        result |= (v > 255 ? 255 : v) << i;
    }
    return result;
}

#endif
