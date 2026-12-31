// Voodoo2 §§5.86–87, 5.92 and 10. The two port widths address
// the same 4 MiB ring on each TMU. Offsets here are in bytes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_TEXMAP_H
#define RS_V2_TEXMAP_H

typedef struct {
    unsigned base, width, height, level, bytes;
} V2Mip;

enum {
    V2_RGB332 = 0, V2_YIQ = 1 << 8, V2_A8 = 2 << 8, V2_I8 = 3 << 8, V2_AI44 = 4 << 8,
    V2_P8 = 5 << 8, V2_P6666 = 6 << 8, V2_AP88 = 14 << 8,
    V2_ARGB8332 = 8 << 8, V2_AYIQ = 9 << 8, V2_AI88 = 13 << 8,
    V2_LOD_ODD = 1 << 18, V2_LOD_SPLIT = 1 << 19,
    V2_MULTIBASE = 1 << 24, V2_TDATA_SWIZZLE = 1 << 25, V2_TDATA_SWAP = 1 << 26,
    V2_NCC_SELECT = 1 << 5, V2_TLOD = 0x304, V2_NCC0 = 0x324, V2_NCC1 = 0x354
};

static inline unsigned v2_texel_bytes(unsigned mode)
{
    unsigned fmt = mode & 0xf00;
    if (fmt <= V2_P6666) return 1;
    return fmt >= V2_ARGB8332 && fmt <= V2_AP88 ? 2 : 0;
}

// Only an unsplit square base level can use a linear 256-texel row.
static inline bool v2_square_base(unsigned lod)
{
    return !(lod & ~0x0097ffffu);
}

static inline bool v2_resident(unsigned lod, unsigned level)
{
    return !(lod & V2_LOD_SPLIT) || (level & 1) == !!(lod & V2_LOD_ODD);
}

// tLOD affects the order of incoming bytes only. Both swaps commute
// and are their own inverse, including when reconstructing a PCI write.
static inline uint32_t v2_download_lanes(unsigned lod, uint32_t value)
{
    if (lod & V2_TDATA_SWIZZLE)
        value = (value >> 24) | ((value >> 8) & 0xff00u) |
                ((value & 0xff00u) << 8) | (value << 24);
    if (lod & V2_TDATA_SWAP) value = (value >> 16) | (value << 16);
    return value;
}

static inline bool v2_mip_level(const V2Card *c, unsigned unit, unsigned level, V2Mip *m)
{
    unsigned lod = c->lod[unit], bytes = v2_texel_bytes(c->mode[unit]);
    if (!bytes || level > 8 || (lod & ~0x07ffffffu) || !v2_resident(lod, level)) return false;
    unsigned aspect = (lod >> 21) & 3;
    unsigned w = 256, h = 256;
    if (lod & (1 << 20)) h >>= aspect;
    else w >>= aspect;
    // Glide subtracts the preceding resident levels when programming
    // each base register. Accumulate their offsets even after rebasing.
    unsigned base = c->texbase[unit];
    if ((lod & V2_MULTIBASE) && level) base = c->mipbase[unit][level < 3 ? level-1 : 2];
    unsigned offset = base * 2;
    for (unsigned i = 0; i < level; ++i) {
        // Glide CVG ditex.c: each dimension occupies at least two
        // texels, even when the visible map is e.g. 8x1 or 1x4.
        if (v2_resident(lod, i)) offset += (w < 2 ? 2 : w) * (h < 2 ? 2 : h) * bytes;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    *m = (V2Mip){offset & (2*V2_WORDS-1), w, h, level, bytes};
    return true;
}

// Return the number of writable bytes in a dword. Do not extend a
// narrow row into the next one, including during FIFO preflight.
static inline unsigned v2_tex_destination(const V2Card *c, unsigned off, unsigned *offset)
{
    unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
    V2Mip m;
    if (unit >= 2 || (off & 3) || !v2_mip_level(c, unit, (off >> 17) & 15, &m)) return 0;
    unsigned t = (off >> 9) & 255, s = off & 511;
    if (m.bytes == 2) s >>= 1;
    else if (c->mode[unit] >> 31) {
        if (s & 256) return 0;
    } else s = (s >> 1) & ~3u;
    if (s >= m.width || t >= m.height) return 0;
    *offset = (m.base + (t*m.width + s)*m.bytes) & (2*V2_WORDS-1);
    unsigned left = (m.width - s)*m.bytes;
    return left < 4 ? left : 4;
}

static inline unsigned v2_tex_byte(const V2Card *c, unsigned unit, unsigned pos)
{
    return (c->texture[unit][(pos >> 1) & (V2_WORDS-1)] >> ((pos & 1)*8)) & 255;
}

static inline bool v2_store_mip(V2Card *c, unsigned off, uint32_t value)
{
    unsigned pos, n = v2_tex_destination(c, off, &pos);
    if (!n) return false;
    unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
    value = v2_download_lanes(c->lod[unit], value);
    for (unsigned i = 0; i < n; ++i) {
        unsigned addr = (pos + i) & (2*V2_WORDS-1), shift = (addr & 1) * 8;
        uint16_t *pixel = &c->texture[unit][addr >> 1];
        *pixel = (uint16_t)((*pixel & ~(255u << shift)) | (((value >> (i*8)) & 255) << shift));
    }
    c->downloads += n / v2_texel_bytes(c->mode[unit]);
    return true;
}

static inline uint32_t v2_rgb332(unsigned p)
{
    unsigned r = (p >> 5) & 7, g = (p >> 2) & 7;
    return ((r*36 + r/2) << 16) | ((g*36 + g/2) << 8) | ((p & 3)*85);
}

// The same physical 24-bit word encodes RGB888 or A6R6G6B6.
// Resolve indices before filtering, including the palette alpha.
static inline uint32_t v2_palette6666(unsigned p)
{
    uint32_t channels = ((p & 0xfc0000u) << 8) | ((p & 0x3f000u) << 6) |
                        ((p & 0xfc0u) << 4) | ((p & 0x3fu) << 2);
    return channels | ((channels >> 6) & 0x03030303u);
}

static inline int v2_coeff(uint32_t value, unsigned shift)
{
    return (int)(((value >> shift) & 511) ^ 256) - 256;
}

static inline uint32_t v2_mip_color(const V2Card *c, unsigned unit, unsigned pixel)
{
    unsigned mode = c->mode[unit];
    switch (mode & 0xf00) {
    case V2_P8: return 0xff000000u | c->palette[unit][pixel & 255];
    case V2_P6666: return v2_palette6666(c->palette[unit][pixel & 255]);
    case V2_AP88: return ((pixel >> 8) << 24) | c->palette[unit][pixel & 255];
    case V2_RGB332: return 0xff000000u | v2_rgb332(pixel);
    case V2_ARGB8332: return ((pixel >> 8) << 24) | v2_rgb332(pixel);
    case V2_AI88: return ((pixel >> 8) << 24) | ((pixel & 255) * 0x010101);
    case V2_565: case V2_1555: case V2_4444: return v2_argb(mode, (uint16_t)pixel);
    case V2_I8: return 0xff000000u | (pixel * 0x010101);
    case V2_A8: return pixel * 0x01010101u;
    case V2_AI44: return (pixel & 15) * 0x111111u | (pixel >> 4) * 0x11000000u;
    case V2_YIQ: case V2_AYIQ: break;
    default: return 0;
    }
    const uint32_t *table = c->ncc[unit][!!(mode & V2_NCC_SELECT)];
    unsigned y = (pixel >> 4) & 15;
    int luma = (table[y >> 2] >> (8 * (y & 3))) & 255;
    unsigned i = table[4 + ((pixel >> 2) & 3)], q = table[8 + (pixel & 3)];
    uint32_t color = (mode & 0xf00) == V2_AYIQ ? (pixel >> 8) << 24 : 0xff000000u;
    for (unsigned channel = 0; channel < 3; ++channel) {
        int v = luma + v2_coeff(i, channel * 9) + v2_coeff(q, channel * 9);
        color |= (unsigned)(v < 0 ? 0 : v > 255 ? 255 : v) << (channel * 8);
    }
    return color;
}

static inline unsigned v2_mip_axis(int64_t p, unsigned size, bool clamp)
{
    if (clamp) return p < 0 ? 0 : p >= size ? size-1 : (unsigned)p;
    return (unsigned)p & (size-1);
}

static inline uint32_t v2_mip_fetch(const V2Card *c, unsigned unit, const V2Mip *m,
                                     int64_t s, int64_t t)
{
    unsigned mode = c->mode[unit];
    unsigned u = v2_mip_axis(s, m->width, mode & V2_CLAMP_S);
    unsigned v = v2_mip_axis(t, m->height, mode & V2_CLAMP_T);
    unsigned addr = (m->base + (u + v*m->width)*m->bytes) & (2*V2_WORDS-1);
    unsigned pixel = m->bytes == 1 ? v2_tex_byte(c, unit, addr) : c->texture[unit][addr >> 1];
    return v2_mip_color(c, unit, pixel);
}

static uint32_t v2_mip_sample(const V2Card *c, unsigned unit, const V2Mip *m,
                               int64_t s, int64_t t)
{
    s >>= m->level;
    t >>= m->level;
    if (!(c->mode[unit] & V2_LINEAR)) return v2_mip_fetch(c, unit, m, s >> 8, t >> 8);
    s -= 128;
    t -= 128;
    unsigned x = (unsigned)s & 255, y = (unsigned)t & 255;
    unsigned sum[4] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned weight = ((i & 1) ? x : 256-x) * ((i & 2) ? y : 256-y);
        uint32_t argb = v2_mip_fetch(c, unit, m, (s >> 8) + (i & 1), (t >> 8) + (i >> 1));
        for (unsigned k = 0; k < 4; ++k) sum[k] += ((argb >> (8*k)) & 255) * weight;
    }
    return (sum[0] >> 16) | (sum[1] >> 16) << 8 | (sum[2] >> 16) << 16 | (sum[3] >> 16) << 24;
}

#endif
