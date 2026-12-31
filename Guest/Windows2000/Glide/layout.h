/* Windows x86 Glide API data used by the RS adapter.
 * Original declarations for the public 32-bit ABI. No vendor headers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../../Sources/NP2Core/rs/nd2_modes.h"

typedef struct {
    float s, t, q;
} Projected;

typedef struct {
    float x, y, z, r, g, b, ooz, a, oow;
    Projected uv[2];
} Vertex2;

typedef struct {
    int32_t small, large, aspect, format;
    const void *pixels;
} Texture2;

typedef struct {
    uint32_t size;
    void *pixels;
    uint32_t stride, format, origin;
} Mapping2;

typedef struct {
    int32_t count, type, frame_mb, revision, units, sli;
    struct { int32_t revision, mb; } texture[2];
} Board2;

enum {
    FRONT = 0, BACK = 1, AUX_BUFFER = 2, READ_BUFFER = 0, WRITE_BUFFER = 1,
    RGB332 = 0, YIQ422, A8, I8, AI44, PAL8, ARGB8332 = 8, AYIQ8422, RGB565, ARGB1555, ARGB4444, AI88, AP88,
    ARGB_CMP_FXT1 = 0x11, ARGB8888 = 0x12, YUYV_422, UYVY_422, AYUV_444,
    ARGB_CMP_DXT1 = 0x16, ARGB_CMP_DXT2, ARGB_CMP_DXT3, ARGB_CMP_DXT4, ARGB_CMP_DXT5,
#ifdef RS_GLIDE3
    MEM_BYTES = 16 * 1024 * 1024, LOD_COUNT = 12, BIG_MIP = 16
#else
    MEM_BYTES = 4 * 1024 * 1024, LOD_COUNT = 9
#endif
};

typedef struct {
    unsigned width, height; // dimensions exposed to the sampler
    unsigned row, rows;     // packed transfer stride and row count
    unsigned offset, input, footprint;
} Mip;

typedef struct {
    unsigned count, bytes, format, mask, aspect, large, small;
    Mip level[LOD_COUNT];
} Layout;

static inline unsigned color_bytes(unsigned format)
{
    switch (format) {
    case RGB332: case YIQ422: case A8: case I8: case AI44: case PAL8:
        return 1;
    case ARGB8332: case AYIQ8422: case RGB565: case ARGB1555: case ARGB4444: case AI88: case AP88:
        return 2;
#ifdef RS_GLIDE3
    case YUYV_422: case UYVY_422: return 2;
    case ARGB8888: case AYUV_444: return 4;
#endif
    default: return 0;
    }
}

#ifdef RS_GLIDE3
static inline int packed_video(unsigned format)
{
    return format == YUYV_422 || format == UYVY_422 || format == AYUV_444;
}

static inline unsigned dxt_kind(unsigned format)
{
    return format >= ARGB_CMP_DXT1 && format <= ARGB_CMP_DXT5 ? format - ARGB_CMP_DXT1 + 1 : 0;
}
#endif

// Ordinary texels are packed on the host but have a 2x2 minimum in
// TMU memory. FXT1 pads both sides to whole 8x4 blocks. DXT inputs
// contain 4x4 blocks. Omitted levels still occupy space in the input.
#define ABSENT_MIP UINT32_MAX
static inline unsigned mip_layout(Layout *layout, const Texture2 *spec, unsigned mask)
{
#ifdef RS_GLIDE3
    // Retain legacy indices in states whose largest edge is at most 256.
    // The big marker is valid only on a 2048, 1024 or 512 top level.
    int limit = spec && spec->large >= BIG_MIP && spec->large <= BIG_MIP + 2 ? BIG_MIP + 12 : 9;
#else
    const int limit = LOD_COUNT;
#endif
    if (!layout || !spec || spec->large < 0 || spec->large > spec->small ||
        spec->small >= limit || (unsigned)spec->aspect > 6 || !mask || mask > 3) return 0;
    unsigned unit = color_bytes(spec->format);
#ifdef RS_GLIDE3
    unsigned dxt = dxt_kind(spec->format);
    if (!unit && spec->format != ARGB_CMP_FXT1 && !dxt) return 0;
#else
    if (!unit) return 0;
#endif
    unsigned a = spec->aspect;
    unsigned x = a > 3 ? a - 3 : 0, y = a < 3 ? 3 - a : 0;
    unsigned count = 0, bytes = 0, packed = 0;
    for (int lod = spec->large; lod <= spec->small; ++lod) {
#ifdef RS_GLIDE3
        unsigned edge = 1u << (limit - 1 - lod);
        unsigned w = edge >> x, h = edge >> y;
#else
        unsigned w = 256u >> (x + lod), h = 256u >> (y + lod);
#endif
        if (!w) w = 1;
        if (!h) h = 1;
#ifdef RS_GLIDE3
        // Glide 3 selects uploads by log2(edge), including the odd 2048 level.
        unsigned selected = mask & (1u << ((limit - 1 - lod) & 1));
#else
        unsigned selected = mask & (1u << (lod & 1));
#endif
        unsigned row = w * unit, rows = h;
        unsigned footprint = (w < 2 ? 2 : w) * (h < 2 ? 2 : h) * unit;
#ifdef RS_GLIDE3
        // The last luma sample still needs the chroma byte in the
        // second lane. The 2x2 TMU minimum already covers this.
        if ((spec->format == YUYV_422 || spec->format == UYVY_422) && w == 1) row = 4;
        if (spec->format == ARGB_CMP_FXT1) {
            row = (w < 8 ? 8 : w) / 2;
            rows = h < 4 ? 4 : h;
            footprint = row * rows;
        } else if (dxt) {
            row = (w < 4 ? 4 : w) / (dxt == 1 ? 2 : 1);
            rows = h < 4 ? 4 : h;
            footprint = (row < 4 ? 4 : row) * rows;
        }
#endif
        layout->level[count++] = (Mip){w, h, row, rows, selected ? bytes : ABSENT_MIP, packed, footprint};
        packed += row * rows;
        if (selected) bytes += footprint;
    }
    layout->count = count;
    layout->format = spec->format;
    layout->mask = mask;
    layout->large = spec->large;
    layout->small = spec->small;
    layout->aspect = a;
    layout->bytes = (bytes + 7) & ~7u;
    return layout->bytes;
}

#ifdef RS_GLIDE3
static inline unsigned mip_layout3(Layout *l, const Texture2 *info, unsigned mask)
{
    if (!info || (unsigned)info->large > 11 || (unsigned)info->small > 11 ||
        info->aspect < -3 || info->aspect > 3) return 0;
    int base = info->large > 8 ? BIG_MIP + 11 : 8;
    Texture2 desc = {base - info->small, base - info->large, 3 - info->aspect, info->format, NULL};
    return mip_layout(l, &desc, mask);
}

// Bounding rectangle of a complete Glide 3 tiled mip chain. Offsets
// here are in texels. Neither packed upload lengths nor the 2x2 TMU
// allocation minimum describe this surface. No device is required.
static inline int surface_extent3(const Texture2 *info, unsigned *width, unsigned *height, unsigned *bits)
{
    if (!info || !bits) return 0;
    int format = info->format;
    // The H5 surface query also accepts P_8_6666 (code 6). That says
    // nothing about the palette modes available for texture downloads.
    Texture2 t = {info->small, info->large, info->aspect, format == 6 ? PAL8 : format, NULL};
    Layout l;
    if (packed_video(format) || dxt_kind(format) || !mip_layout3(&l, &t, 3)) return 0;

    unsigned x = 0, y = 0, right = 0, bottom = 0;
    for (unsigned i = 0; i < l.count; ++i) {
        const Mip *m = l.level + i;
        unsigned w = format == ARGB_CMP_FXT1 ? 2 * m->row : m->width;
        unsigned h = m->rows;
        if (right < x + w) right = x + w;
        if (bottom < y + h) bottom = y + h;
        // The next level starts to the right of these five levels,
        // and underneath its predecessor at every other size.
        switch (t.large - (int)i) {
        case 11: case 9: case 8: case 6: case 5: x += w; break;
        default: y += h; break;
        }
    }
    if (width) *width = right;
    if (height) *height = bottom;
    *bits = format == ARGB_CMP_FXT1 ? 4 : color_bytes(t.format) * 8;
    return 1;
}

// The hardware numbers levels from the largest supported edge. For a
// 2048 chain that inverts the parity of the public LOG2 arguments.
static inline unsigned mip_parity3(const Layout *l)
{
    return l->large >= BIG_MIP && l->mask != 3 ? 3u - l->mask : l->mask;
}
#endif

static inline const Mip *sampled_mip(const Layout *layout, unsigned level)
{
    const Mip *m = layout->level + level;
    if (m->offset != ABSENT_MIP) return m;
    // Follow the TMU's split-LOD selection. Advance to the next
    // coarser resident level, except at the end of the chain.
    return level + 1 < layout->count ? m + 1 : m - 1;
}

static inline unsigned mip_coordinate(unsigned i, unsigned src, unsigned dst)
{
    return src == dst ? i : src < dst ? i / 2 : 2 * i;
}

static inline unsigned component(float v)
{
    if (!(v > 0)) return 0;
    return v >= 255.f ? 255 : (unsigned)(v + .5f);
}

static inline uint32_t pack_color(unsigned order, uint32_t value)
{
    // ARGB, ABGR, RGBA, BGRA
    if (order & 2) value = (value >> 8) | (value << 24);
    if (order & 1) value = (value & 0xff00ff00) | ((value & 255) << 16) | ((value >> 16) & 255);
    return value;
}

static inline uint16_t pixel565(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xf800u) | ((rgb >> 5) & 0x7e0u) | ((rgb >> 3) & 31));
}

// 4-bit exponent, 12-bit complement of the significand. As in the
// legacy rasterizer, q=1 is near and a halving is 4096 depth units.
static inline uint16_t depth_w(float q)
{
    if (q >= 1.f || q < 0.f) return 0;
    if (!(q >= 1.f / 65536.f)) return 65535;
    union { float f; uint32_t u; } x = {.f = q};
    unsigned e = 127u - (x.u >> 23);
    unsigned mantissa = (x.u >> 11) & 4095;
    unsigned d = e * 4096u - mantissa;
    return (uint16_t)(d > 65535 ? 65535 : d);
}

static inline int resolution(unsigned mode, unsigned *w, unsigned *h)
{
    switch (mode) {
    case 7: *w = 640; *h = 480; return 1;
    case 8: *w = 800; *h = 600; return 1;
    case 12: *w = 1024; *h = 768; return 1;
#define GAME_RES(i,id,width,height,ht,vt) case id: *w = width; *h = height; return 1;
    ND2_EXTRA_MODES(GAME_RES)
#undef GAME_RES
    default: return 0;
    }
}

static inline float fog_w(unsigned index)
{
    return index >= 64 ? 65536.f : (float)(8u << (index / 4)) / (8u - index % 4);
}

// Glide spaces its four samples per octave uniformly in reciprocal W.
static inline unsigned table_fog(const uint8_t table[64], float reciprocal_w)
{
    if (reciprocal_w >= 1.f) return table[0];
    if (!(reciprocal_w > 1.f / 65536.f)) return table[63];
    union { float f; uint32_t u; } q = {.f = reciprocal_w};
    unsigned power = 126u - (q.u >> 23);
    float pos = (float)(4 * power + 8) - reciprocal_w * (float)(8u << power);
    unsigned i = (unsigned)pos;
    if (i >= 63) return table[63];
    return component(table[i] + (table[i+1] - table[i]) * (pos - i));
}
