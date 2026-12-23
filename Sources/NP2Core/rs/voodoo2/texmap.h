// Voodoo2 §5.92 and §10. Byte maps, including YIQ/NCC. The TMU backing
// store is still a single ring shared with the 16-bit texture formats.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_BYTE_TEXTURE_H
#define RS_V2_BYTE_TEXTURE_H

typedef struct {
    unsigned base, width, height, level;
} V2ByteLevel;

enum {
    V2_YIQ = 1 << 8, V2_A8 = 2 << 8, V2_I8 = 3 << 8, V2_AI44 = 4 << 8,
    V2_NCC_SELECT = 1 << 5, V2_TLOD = 0x304, V2_NCC0 = 0x324, V2_NCC1 = 0x354
};

static inline bool v2_byte_format(unsigned mode)
{
    unsigned format = mode & 0xf00;
    return format >= V2_YIQ && format <= V2_AI44;
}

static inline bool v2_byte_level(const V2Card *c, unsigned unit, unsigned level, V2ByteLevel *m)
{
    unsigned lod = c->lod[unit];
    // Contiguous, non-split mipmaps. All addresses wrap in this TMU,
    // including a base chosen below zero to skip missing large levels.
    if (level > 8 || (lod & ~0x00f3ffffu)) return false;
    unsigned aspect = (lod >> 21) & 3;
    unsigned w = 256, h = 256;
    if (lod & (1 << 20)) h >>= aspect;
    else w >>= aspect;
    unsigned offset = c->texbase[unit] * 2;
    for (unsigned i = 0; i < level; ++i) {
        offset += w*h < 4 ? 4 : w*h;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    *m = (V2ByteLevel){offset & (2*V2_WORDS-1), w, h, level};
    return true;
}

static inline unsigned v2_byte_destination(const V2Card *c, unsigned off, unsigned *offset)
{
    unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
    if (unit >= 2 || (off & 3) || !v2_byte_format(c->mode[unit])) return 0;
    V2ByteLevel m;
    if (!v2_byte_level(c, unit, (off >> 17) & 15, &m)) return 0;
    unsigned t = (off >> 9) & 255, s = off & 511;
    // Legacy upload uses every other dword. With seq_8_downld only
    // S[7:2] is in the address. Each transaction supplies four bytes.
    if (c->mode[unit] >> 31) {
        if (s & 256) return 0;
    } else s = (s >> 1) & ~3u;
    if (s >= m.width || t >= m.height) return 0;
    *offset = (m.base + t*m.width + s) & (2*V2_WORDS-1);
    return m.width < 4 ? m.width : 4;
}

static inline bool v2_store_bytes(V2Card *c, unsigned off, uint32_t value)
{
    unsigned pos;
    unsigned n = v2_byte_destination(c, off, &pos);
    if (!n) return false;
    unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
    for (unsigned i = 0; i < n; ++i) {
        unsigned addr = (pos + i) & (2*V2_WORDS-1), shift = (addr & 1) * 8;
        uint16_t *pixel = &c->texture[unit][addr >> 1];
        *pixel = (uint16_t)((*pixel & ~(255u << shift)) | (((value >> (i*8)) & 255) << shift));
    }
    c->downloads += n;
    return true;
}

static inline int v2_coeff(uint32_t value, unsigned shift)
{
    return (int)(((value >> shift) & 511) ^ 256) - 256;
}

static inline uint32_t v2_byte_color(const V2Card *c, unsigned unit, unsigned pixel)
{
    unsigned mode = c->mode[unit];
    switch (mode & 0xf00) {
    case V2_I8: return 0xff000000u | (pixel * 0x010101);
    case V2_A8: return pixel * 0x01010101u;
    case V2_AI44: return (pixel & 15) * 0x111111u | (pixel >> 4) * 0x11000000u;
    default: break;
    }
    const uint32_t *table = c->ncc[unit][!!(mode & V2_NCC_SELECT)];
    unsigned y = pixel >> 4;
    int luma = (table[y >> 2] >> (8 * (y & 3))) & 255;
    unsigned i = table[4 + ((pixel >> 2) & 3)], q = table[8 + (pixel & 3)];
    uint32_t color = 0xff000000;
    for (unsigned channel = 0; channel < 3; ++channel) {
        int v = luma + v2_coeff(i, channel * 9) + v2_coeff(q, channel * 9);
        color |= (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v) << (channel * 8);
    }
    return color;
}

static inline unsigned v2_byte_axis(int64_t p, unsigned size, bool clamp)
{
    if (clamp) return p < 0 ? 0 : p >= size ? size-1 : (unsigned)p;
    return (unsigned)p & (size-1);
}

static inline uint32_t v2_byte_fetch(const V2Card *c, unsigned unit, const V2ByteLevel *m,
                                     int64_t s, int64_t t)
{
    unsigned mode = c->mode[unit];
    unsigned u = v2_byte_axis(s, m->width, mode & V2_CLAMP_S);
    unsigned v = v2_byte_axis(t, m->height, mode & V2_CLAMP_T);
    unsigned addr = (m->base + u + v*m->width) & (2*V2_WORDS-1);
    unsigned pixel = c->texture[unit][addr >> 1] >> ((addr & 1) * 8);
    return v2_byte_color(c, unit, pixel & 255);
}

static uint32_t v2_byte_sample(const V2Card *c, unsigned unit, const V2ByteLevel *m,
                               int64_t s, int64_t t)
{
    s >>= m->level;
    t >>= m->level;
    if (!(c->mode[unit] & V2_LINEAR)) return v2_byte_fetch(c, unit, m, s >> 8, t >> 8);
    s -= 128;
    t -= 128;
    unsigned x = (unsigned)s & 255, y = (unsigned)t & 255;
    unsigned sum[4] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned weight = ((i & 1) ? x : 256-x) * ((i & 2) ? y : 256-y);
        uint32_t argb = v2_byte_fetch(c, unit, m, (s >> 8) + (i & 1), (t >> 8) + (i >> 1));
        for (unsigned k = 0; k < 4; ++k) sum[k] += ((argb >> (8*k)) & 255) * weight;
    }
    return (sum[0] >> 16) | (sum[1] >> 16) << 8 | (sum[2] >> 16) << 16 | (sum[3] >> 16) << 24;
}

#endif
