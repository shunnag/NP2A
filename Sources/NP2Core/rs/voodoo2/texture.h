/* RGB565, ARGB1555 and ARGB4444 plus selected byte formats. See Voodoo2 §§5.6–7 and textureMode.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_TEXTURE_H
#define RS_V2_TEXTURE_H

enum {
    V2_PERSPECTIVE = 1, V2_MIN_FILTER = 2, V2_MAG_FILTER = 4,
    V2_CLAMP_W = 1 << 3, V2_REVERSE = 1 << 17,
    V2_LINEAR = V2_MIN_FILTER | V2_MAG_FILTER,
    V2_CLAMP_S = 1 << 6, V2_CLAMP_T = 1 << 7
};

#include "texmap.h"

static inline bool v2_texture16(unsigned mode)
{
    unsigned fmt = mode & 0xf00;
    return fmt == V2_565 || fmt == V2_1555 || fmt == V2_4444;
}

static bool v2_tex_setup(const V2Card *c, unsigned unit, const V2Point *v)
{
    unsigned mode = c->mode[unit];
    // ZERO_OTHER + ADD_LOCAL is independent of the multiplier polarity.
    unsigned ncc = v2_byte_format(mode) ? V2_NCC_SELECT : 0;
    if ((!v2_texture16(mode) && !v2_byte_format(mode)) ||
        (mode & ~(V2_PERSPECTIVE | V2_CLAMP_W | V2_REVERSE | V2_LINEAR |
                  V2_CLAMP_S | V2_CLAMP_T | ncc | 0xffe00f00u)) != V2_REPLACE) return false;
    /* Use the most detailed resident level and require both filters to agree. */
    if ((mode & V2_LINEAR) && (mode & V2_LINEAR) != V2_LINEAR) return false;
    if (!(mode & V2_PERSPECTIVE)) return true;
    /* Restrict the entire triangle before the first store. The extrema of
     * each affine plane lie at vertices. Retaining the four subpixel bits,
     * the S,T numerators and positive W then fit in 36 bits up to projection. */
    for (int i = 0; i < 3; ++i) {
        int dx = v[i].x - v[0].x, dy = v[i].y - v[0].y;
        for (unsigned off = V2_S; off <= V2_W; off += 4) {
            int64_t p = v2_raw_plane(c, off, dx, dy);
            // Clamped negative W is only tested for its sign. The raw
            // 64-bit plane can go below the signed register range at
            // an edge, but is never used as a divisor there.
            if (off == V2_W && p <= 0) {
                if (mode & V2_CLAMP_W) continue;
                return false;
            }
            if (p < (int64_t)INT32_MIN * 16 ||
                p > (int64_t)INT32_MAX * 16) return false;
        }
    }
    return true;
}

static inline int64_t v2_project(int64_t s, int64_t w)
{
    /* (14.18 S/W)/(2.30 1/W), retaining 8 bits of fraction. Floor also
     * for negative inputs, e.g. a point just left of the repeat boundary. */
    int64_t n = s * (1 << (30 - 18 + 8));
    return n / w - (n % w < 0);
}

static inline unsigned v2_tex_axis(int64_t p, unsigned clamp)
{
    if (clamp) return p < 0 ? 0 : p > 255 ? 255 : (unsigned)p;
    return (unsigned)p & 255;
}

static inline uint16_t v2_fetch565(const V2Card *c, unsigned unit, unsigned s, unsigned t)
{
    return c->texture[unit][(c->texbase[unit] + t * 256 + s) & (V2_WORDS - 1)];
}

// The color combiner takes eight-bit channels. Do not discard the low
// bits from filtering by packing an intermediate RGB565 surface.
static inline uint32_t v2_expand565(uint16_t p)
{
    unsigned r = p >> 11, g = p >> 5 & 63, b = p & 31;
    return ((r*8 + r/4) << 16) | ((g*4 + g/16) << 8) | (b*8 + b/4);
}

static inline uint32_t v2_argb(unsigned mode, uint16_t p)
{
    switch (mode & 0xf00) {
    case V2_1555: {
        unsigned rb = (p & 31) | ((p & 0x7c00u) << 6);
        unsigned g = (p >> 5) & 31;
        return (p & 0x8000 ? 0xff000000u : 0) | (rb << 3) | ((rb >> 2) & 0x070007) |
               ((g * 8 + g / 4) << 8);
    }
    case V2_4444:
        return (((p & 0x000fu) | ((p & 0x00f0u) << 4) | ((p & 0x0f00u) << 8) |
                 ((p & 0xf000u) << 12)) * 17u);
    default:
        return v2_expand565(p) | 0xff000000u;
    }
}

static inline uint32_t v2_filter(const uint16_t p[4], unsigned x, unsigned y)
{
    const unsigned w[] = {(256-x)*(256-y), x*(256-y), (256-x)*y, x*y};
    unsigned r = 0, g = 0, b = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned u = p[i] >> 11, v = p[i] >> 5 & 63, t = p[i] & 31;
        r += ((u << 3) | (u >> 2)) * w[i];
        g += ((v << 2) | (v >> 4)) * w[i];
        b += ((t << 3) | (t >> 2)) * w[i];
    }
    return ((r >> 16) << 16) | ((g >> 16) << 8) | (b >> 16);
}

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
// B, G, R and A each use four lanes for the four adjacent texels.
// Keep the full 17-bit weight (including 65536) until the final shift.
static inline uint32x4_t v2_weight5(uint16x4_t c, uint32x4_t w)
{
    uint16x4_t u = vand_u16(c, vdup_n_u16(31));
    return vmulq_u32(vmovl_u16(vorr_u16(vshl_n_u16(u, 3), vshr_n_u16(u, 2))), w);
}

static inline uint32_t v2_filter1555(const uint16_t p[4], unsigned x, unsigned y)
{
    const uint16x4_t dx = {(uint16_t)(256-x), x, (uint16_t)(256-x), x};
    const uint16x4_t dy = {(uint16_t)(256-y), (uint16_t)(256-y), y, y};
    uint32x4_t w = vmull_u16(dx, dy);
    uint16x4_t q = vld1_u16(p);
    uint32x4_t b = v2_weight5(q, w), g = v2_weight5(vshr_n_u16(q, 5), w);
    uint32x4_t r = v2_weight5(vshr_n_u16(q, 10), w);
    uint32x4_t a = vmulq_u32(w, vmovl_u16(vshr_n_u16(vcltz_s16(vreinterpret_s16_u16(q)), 8)));
    uint32x4_t sum = vpaddq_u32(vpaddq_u32(b, g), vpaddq_u32(r, a));
    uint16x4_t result = vshrn_n_u32(sum, 16);
    return vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(result, result))), 0);
}
#endif

static inline uint32_t v2_sample(const V2Card *c, unsigned unit, int dx, int dy,
                                 const V2ByteLevel *map)
{
    unsigned mode = c->mode[unit];
    int64_t s = v2_raw_plane(c, V2_S, dx, dy), t = v2_raw_plane(c, V2_T, dx, dy);
    if (mode & V2_PERSPECTIVE) {
        int64_t w = v2_raw_plane(c, V2_W, dx, dy);
        // textureMode.tclampw. Only clamped triangles may cross W = 0.
        // Choose the same origin at the singularity on CPU and Metal.
        if (w <= 0) s = t = 0;
        else {
            s = v2_project(s, w);
            t = v2_project(t, w);
        }
    } else {
        s >>= 14; /* S/T have 18 fractional bits plus the four subpixel bits. */
        t >>= 14;
    }
    if (map) return v2_byte_sample(c, unit, map, s, t);
    unsigned cx = mode & V2_CLAMP_S, cy = mode & V2_CLAMP_T;
    if (!(mode & V2_LINEAR))
        return v2_argb(mode, v2_fetch565(c, unit, v2_tex_axis(s >> 8, cx), v2_tex_axis(t >> 8, cy)));

    /* The centre of texel (0,0) is (0.5,0.5). Clamp or wrap each neighbour
     * independently, in particular the two samples on opposite edges. */
    s -= 128;
    t -= 128;
    unsigned l = v2_tex_axis(s >> 8, cx), r = v2_tex_axis((s >> 8) + 1, cx);
    unsigned a = v2_tex_axis(t >> 8, cy), b = v2_tex_axis((t >> 8) + 1, cy);
    const uint16_t p[] = {v2_fetch565(c, unit, l, a), v2_fetch565(c, unit, r, a),
                          v2_fetch565(c, unit, l, b), v2_fetch565(c, unit, r, b)};
    unsigned x = (unsigned)s & 255, y = (unsigned)t & 255;
    if ((mode & 0xf00) == V2_565) return 0xff000000u | v2_filter(p, x, y);
#if defined(__aarch64__) && defined(__ARM_NEON)
    if ((mode & 0xf00) == V2_1555) return v2_filter1555(p, x, y);
#endif
    // Alpha is filtered like RGB. Packing two eight-bit channels into
    // lanes 32 bits apart leaves enough room for all four weighted terms.
    uint64_t rb = 0, ag = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t q = v2_argb(mode, p[i]);
        unsigned weight = ((i & 1) ? x : 256-x) * ((i & 2) ? y : 256-y);
        rb += ((q & 255) | ((uint64_t)(q & 0xff0000) << 16)) * weight;
        ag += (((q >> 8) & 255) | ((uint64_t)(q & 0xff000000u) << 8)) * weight;
    }
    return ((rb >> 16) & 255) | ((ag >> 8) & 0xff00) |
           ((rb >> 32) & 0xff0000) | ((ag >> 24) & 0xff000000u);
}
#endif
