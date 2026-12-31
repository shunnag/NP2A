// Native Voodoo2 fog registers (§§5.18, 5.41).
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_FOG_H
#define RS_V2_FOG_H

enum {
    V2_FOG_ENABLE = 1, V2_FOG_ADD = 2, V2_FOG_MULT = 4,
    V2_FOG_CONSTANT = 32, V2_FOG_DITHER = 64, V2_FOG_ZONES = 128
};

static inline unsigned v2_fog_byte(int64_t value, bool clamp, unsigned mask)
{
    if (clamp) return value < 0 ? 0 : value > 255 ? 255 : (unsigned)value;
    unsigned bits = (unsigned)value & mask;
    return bits == mask ? 0 : bits == 256 ? 255 : bits & 255;
}

static inline unsigned v2_fog_table(const V2Card *c, unsigned mode, unsigned w, unsigned x, unsigned y)
{
    // CVG uses the six high delta bits and bit 1 as the optional sign.
    // Carry four fractional bits through the independent 4x4 dither.
    unsigned pair = c->reg[V2_FOG_TABLE/4 + (w >> 11)];
    unsigned entry = (pair >> ((w & 1024) ? 16 : 0)) & 0xffff;
    int slope = (entry >> 2) & 63;
    if ((mode & V2_FOG_ZONES) && (entry & 2)) slope = -slope;
    int fraction = (w >> 2) & 255;
    int threshold = mode & V2_FOG_DITHER ? (int)v2_matrix(x, y, false) : 0;
    int amount = (int)(entry >> 8) + ((slope * fraction + 16 * threshold) >> 8);
    return amount < 0 ? 0 : amount > 255 ? 255 : (unsigned)amount;
}

static inline unsigned v2_fog_factor(const V2Card *c, unsigned mode, int dx, int dy,
                                      unsigned x, unsigned y, bool clamp, int bias)
{
    switch ((mode >> 3) & 3) {
    case 1: return v2_fog_byte(v2_plane(c, V2_A, dx, dy, 12), clamp, 0xfff);
    case 2: return v2_z_value(v2_plane(c, V2_Z, dx, dy, 12), clamp, 0) >> 8;
    case 3: return v2_fog_byte(v2_fbi_w(c, dx, dy) >> 34, clamp, 0xffff);
    }

    // Depth bias affects the table lookup even with Z buffering.
    return v2_fog_table(c, mode, v2_w_value(v2_fbi_w(c, dx, dy), bias), x, y);
}

static inline uint32_t v2_fog_apply(const V2Card *c, unsigned mode, uint32_t src, unsigned factor)
{
    bool constant = (mode & V2_FOG_CONSTANT) != 0;
    unsigned weight = constant ? 256 : factor + 1;
    unsigned input = (mode & V2_FOG_MULT) ? 0 : constant ? 256 : 256 - weight;
    unsigned tint = !constant && (mode & V2_FOG_ADD) ? 0 : c->reg[V2_FOG_COLOR/4];
    uint32_t rgb = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned a = (src >> shift) & 255, b = (tint >> shift) & 255;
        unsigned sum = (a * input + b * weight) >> 8;
        rgb |= (sum > 255 ? 255 : sum) << shift;
    }
    return rgb;
}

static inline uint32_t v2_fog_rgb(const V2Card *c, unsigned mode, uint32_t src, int dx, int dy,
                                   unsigned x, unsigned y, bool clamp, int bias)
{
    unsigned factor = (mode & V2_FOG_CONSTANT) ? 0 : v2_fog_factor(c, mode, dx, dy, x, y, clamp, bias);
    return v2_fog_apply(c, mode, src, factor);
}

#endif
