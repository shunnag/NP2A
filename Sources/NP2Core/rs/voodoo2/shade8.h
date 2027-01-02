// Software implementation of the private RS3D fixed-function stream.
// Colours are normalized in RGBA order. Texture storage is little-endian.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include <math.h>
#include "block8.h"

typedef unsigned RS8Lanes __attribute__((ext_vector_type(4)));
typedef float RS8Color __attribute__((ext_vector_type(4)));
typedef float RS8UV __attribute__((ext_vector_type(2)));
#include "unorm8.h"
#include "snorm8.h"

static inline RS8Color rs8_normalize(RS8Color v)
{
    return __builtin_elementwise_min(__builtin_elementwise_max(v, (RS8Color)0.0f), (RS8Color)1.0f);
}

static inline RS8Color rs8_rgba(uint32_t c)
{
    return __builtin_convertvector((RS8Lanes){
        (c >> 16) & 255, (c >> 8) & 255, c & 255, c >> 24}, RS8Color) * (1.0f / 255);
}

static inline uint32_t rs8_pack(RS8Color c)
{
#pragma clang fp contract(off)
    RS8Lanes v = __builtin_convertvector(rs8_normalize(c) * 255.f + 0.5f, RS8Lanes);
    return v.w << 24 | v.x << 16 | v.y << 8 | v.z;
}

#include "address8.h"
#include "srgb8.h"
// Decode signed components *before* interpolation. The most negative
// code and its neighbour both map to -1 in a signed normalized format.
static inline RS8Color rs8_delta(unsigned v, unsigned format)
{
    // D3DFMT_Q8W8V8U8 stores U in the low byte, followed by V, W and Q.
    // These are signed normal components. W is not a luminance factor.
    if (format == RS8_Q8W8V8U8) {
        RS8Color c = {(int8_t)v, (int8_t)(v >> 8), (int8_t)(v >> 16), (int8_t)(v >> 24)};
        c *= 1.f / 127;
        return __builtin_elementwise_max(c, (RS8Color)-1.f);
    }
    if (format == RS8_V16U16)
        return (RS8Color){fmaxf(-1.f, (int16_t)v * (1.f / 32767)),
                          fmaxf(-1.f, (int16_t)(v >> 16) * (1.f / 32767)), 1, 1};
    bool small = format == RS8_L6V5U5;
    unsigned bits = small ? 5 : 8, bias = 1u << (bits - 1), mask = bias * 2 - 1;
    int du = (int)((v & mask) ^ bias) - (int)bias;
    int dv = (int)(((v >> bits) & mask) ^ bias) - (int)bias;
    float scale = small ? 1.f / 15 : 1.f / 127;
    float l = small ? (v >> 10) * (1.f / 63) : format == RS8_V8U8 ? 1.f : ((v >> 16) & 255) * (1.f / 255);
    return (RS8Color){fmaxf(-1.f, du * scale), fmaxf(-1.f, dv * scale), l, 1.f};
}

#include "float9.h"

static inline RS8Color rs8_float_texel(const uint8_t *p, unsigned format)
{
    // D3D9 fills every missing component of R and RG textures with 1.
    RS8Color v = {1, 1, 1, 1};
    unsigned bytes = rs8_float_bytes(format);
    if (format >= RS8_R32F) {
        memcpy(&v, p, bytes);
    } else {
        uint16_t word[4];
        memcpy(word, p, bytes);
        for (unsigned i = 0; i < bytes / 2; ++i) v[i] = rs8_half(word[i]);
    }
    return v;
}

static inline RS8Color rs8_texel(const uint8_t *p, unsigned format)
{
    uint32_t c = 0;
    if (format == RS8_CXV8U8) {
        memcpy(&c, p, 2);
        return rs8_normal_uv(c);
    }
    if (format >= RS8_A2W10V10U10) {
        uint32_t hi = 0;
        memcpy(&c, p, 4);
        if (format == RS8_Q16W16V16U16) memcpy(&hi, p + 4, 4);
        return rs8_wide_snorm(c, hi, format);
    }
    if (format >= RS8_R16F) return rs8_float_texel(p, format);
    if (format >= RS8_L8) {
        if (format >= RS8_A2B10G10R10) {
            uint32_t hi = 0;
            memcpy(&c, p, 4);
            if (format == RS8_ABGR16) memcpy(&hi, p + 4, 4);
            return rs8_wide_unorm(c, hi, format);
        }
        memcpy(&c, p, rs8_channel_bytes(format));
        if (format == RS8_L16) {
            float l = (float)c * (1.f / 65535);
            return (RS8Color){l, l, l, 1};
        }
        return rs8_rgba(rs8_channel_argb(c, format));
    }
    if (format >= RS8_V8U8) {
        memcpy(&c, p, rs8_pixel_bytes(format));
        return rs8_delta(c, format);
    }
    if (format >= RS8_X8888) {
        memcpy(&c, p, 4);
        if (format == RS8_X8888) c |= 0xff000000;
    } else {
        uint16_t v;
        memcpy(&v, p, 2);
        if (format == RS8_X1555) v |= 0x8000;
        c = v2_argb(format == RS8_565 ? V2_565 : format == RS8_4444 ? V2_4444 : V2_1555, v);
    }
    return rs8_rgba(c);
}

static inline RS8Color rs8_compressed(const uint8_t *p, unsigned format, unsigned pitch, unsigned x, unsigned y)
{
    unsigned kind = format - RS8_DXT1 + 1, words[4] = {0};
    p += (y / 4) * pitch;
    if (kind == 1) memcpy(words + 2, p + (x / 4) * 8, 8);
    else memcpy(words, p + (x / 4) * 16, 16);
    return rs8_rgba(rs8_decode_block(kind, words[0], words[1], words[2], words[3], (y & 3) * 4 + (x & 3)));
}

static inline RS8Color rs8_tap(const uint8_t *p, const uint8_t *table, unsigned format, unsigned pitch,
                               unsigned step, int x, int y, unsigned border, bool srgb, bool vertex_normal)
{
    if (x < 0 || y < 0) return rs8_raw_rgb(format) ? rs8_byte_rgb(border) : rs8_rgba(border);
    if (table) {
        const uint8_t *q = p + x * step + y * pitch;
        unsigned value = q[0], entry;
        if (format == RS8_A8P8) value |= (unsigned)q[1] << 8;
        memcpy(&entry, table + 4 * q[0], sizeof entry);
        return rs8_rgba(rs8_palette_color(format, value, entry));
    }
    if (rs8_pair_format(format) || rs8_raw_rgb(format)) {
        unsigned pair;
        memcpy(&pair, p + y*pitch + (x & ~1u)*2, sizeof pair);
        unsigned c = rs8_pair_color(pair, x, format);
        return rs8_raw_rgb(format) ? rs8_byte_rgb(c) : rs8_rgba(c);
    }
    RS8Color c = step ? rs8_texel(p + x * step + y * pitch, format)
                      : rs8_compressed(p, format, pitch, x, y);
    if (vertex_normal) return rs8_complete_sample(format, c);
    return srgb ? rs8_linear_texel(c, format) : c;
}

// Keep the four palette lookups off the ordinary RGB sampling path.
static __attribute__((noinline)) RS8Color rs8_blocks(const uint8_t *p, unsigned f, unsigned stride,
                                                    const RS8Stage *s, int w, int h, RS8UV pos, bool linear)
{
#pragma clang fp contract(off)
    int x = (int)floorf(pos.x), y = (int)floorf(pos.y);
    unsigned border = rs8_border(s->u, s->v);
    bool srgb = (s->u & RS8_SRGB_READ) != 0;
    int x0 = rs8_wrap(x, w, s->u), y0 = rs8_wrap(y, h, s->v);
    RS8Color a = rs8_tap(p, NULL, f, stride, 0, x0, y0, border, srgb, false);
    if (!linear) return a;
    int x1 = rs8_wrap(x + 1, w, s->u), y1 = rs8_wrap(y + 1, h, s->v);
    float sx = pos.x - (float)x, sy = pos.y - (float)y;
    a += (rs8_tap(p, NULL, f, stride, 0, x1, y0, border, srgb, false) - a) * sx;
    RS8Color b = rs8_tap(p, NULL, f, stride, 0, x0, y1, border, srgb, false);
    b += (rs8_tap(p, NULL, f, stride, 0, x1, y1, border, srgb, false) - b) * sx;
    return a + (b - a) * sy;
}

// Sampling position precision and vertex-only conversions travel together.
// Volume slices keep their own interpolation order.
typedef enum {
    RS8_TAP_PIXEL, RS8_TAP_PIXEL_5, RS8_TAP_VERTEX, RS8_TAP_VERTEX_CUBE, RS8_TAP_VERTEX_SLICE
} RS8TapMode;

static inline bool rs8_vertex_weights(unsigned format, RS8TapMode mode, bool srgb)
{
    return (mode == RS8_TAP_VERTEX || mode == RS8_TAP_VERTEX_CUBE) &&
           (format == RS8_8888 || format == RS8_X8888) && !srgb;
}

// Only linear, unencoded 8888 vertex textures use the incoming sum.
// The ordinary single-level sampler starts at zero with unit weight.
static inline RS8Color rs8_sample_level(const uint8_t *ram, const RS8Image *m, const RS8Stage *stage,
                                        RS8UV uv, unsigned level, bool linear, RS8TapMode mode,
                                        float weight, RS8Color sum)
{
#pragma clang fp contract(off)
    int w = (int)(m->width >> level), h = (int)(m->height >> level);
    if (!w) w = 1;
    if (!h) h = 1;
    RS8UV pos = uv * (RS8UV){(float)w, (float)h} - (linear ? 0.5f : 0.f);
    if (linear && mode != RS8_TAP_PIXEL)
        pos = (RS8UV){rs8_five_bit_position(pos.x), rs8_five_bit_position(pos.y)};
    int x = (int)floorf(pos.x), y = (int)floorf(pos.y);
    unsigned step = rs8_pixel_bytes(m->format), pitch = rs8_pitch_at(m, level);
    const uint8_t *p = ram + rs8_offset_at(m, level);
    if (rs8_block_bytes(m->format)) return rs8_blocks(p, m->format, pitch, stage, w, h, pos, linear);
    unsigned border = rs8_border(stage->u, stage->v);
    bool vtx = mode == RS8_TAP_VERTEX || mode == RS8_TAP_VERTEX_CUBE;
    bool vertex_normal = m->format == RS8_CXV8U8 && (vtx || mode == RS8_TAP_VERTEX_SLICE);
    bool srgb = rs8_srgb_sampler(m->format, stage->u, stage->v);
    const uint8_t *table = rs8_index_bytes(m->format)
        ? ram + m->offset[0] + rs8_pitch_at(m, 0) * m->height : NULL;
    int x0 = rs8_wrap(x, w, stage->u), y0 = rs8_wrap(y, h, stage->v);
    RS8Color top = rs8_tap(p, table, m->format, pitch, step, x0, y0, border, srgb, vertex_normal);
    if (!linear) return top;
    int x1 = rs8_wrap(x + 1, w, stage->u), y1 = rs8_wrap(y + 1, h, stage->v);
    float sx = pos.x - (float)x, sy = pos.y - (float)y;
    RS8Color right = rs8_tap(p, table, m->format, pitch, step, x1, y0, border, srgb, vertex_normal);
    RS8Color bottom = rs8_tap(p, table, m->format, pitch, step, x0, y1, border, srgb, vertex_normal);
    RS8Color corner = rs8_tap(p, table, m->format, pitch, step, x1, y1, border, srgb, vertex_normal);
    // Software VP visits a 2D texture clockwise and a cube in row
    // order. Apply the LOD weight to each tap before adding it. Rounding
    // either level to a single colour first changes TEXLDL comparisons.
    if (rs8_vertex_weights(m->format, mode, srgb)) {
        sum += top * ((1.f - sx) * (1.f - sy) * weight);
        sum += right * (sx * (1.f - sy) * weight);
        corner *= sx * sy * weight;
        bottom *= (1.f - sx) * sy * weight;
        return mode == RS8_TAP_VERTEX_CUBE ? (sum + bottom) + corner : (sum + corner) + bottom;
    }
    top += (right - top) * sx;
    bottom += (corner - bottom) * sx;
    return top + (bottom - top) * sy;
}

static inline RS8Color rs8_sample_at(const uint8_t *ram, const RS8Image *m, const RS8Stage *stage,
                                     RS8UV uv, unsigned level, bool linear, RS8TapMode mode)
{
    return rs8_sample_level(ram, m, stage, uv, level, linear, mode, 1.f, (RS8Color)0.f);
}

static inline RS8Color rs8_sample(const uint8_t *ram, const RS8Image *m, const RS8Stage *s,
                                  RS8UV uv, unsigned level, bool linear)
{
    return rs8_sample_at(ram, m, s, uv, level, linear, RS8_TAP_PIXEL);
}

static inline RS8Color rs8_filter_levels(const uint8_t *ram, const RS8Image *m, const RS8Stage *s,
                                         RS8UV uv, RS8Mip p, RS8TapMode mode)
{
#pragma clang fp contract(off)
    // At 2048 repeats of a 4096-wide texture the float texel offset
    // can no longer retain the linear filter's half-texel bias. Reduce
    // only after interpolation, independently on each axis. This also
    // keeps the integer conversion in range for far larger coordinates.
    if (fabsf(uv.x) >= 2048.f) uv.x = rs8_reduce(uv.x, s->u);
    if (fabsf(uv.y) >= 2048.f) uv.y = rs8_reduce(uv.y, s->v);
    if (p.fraction && p.linear &&
        rs8_vertex_weights(m->format, mode, rs8_srgb_sampler(m->format, s->u, s->v))) {
        RS8Color sum = rs8_sample_level(ram, m, s, uv, p.level, true, mode,
                                        1.f - p.fraction, (RS8Color)0.f);
        return rs8_sample_level(ram, m, s, uv, p.level + 1, true, mode, p.fraction, sum);
    }
    RS8Color a = rs8_sample_at(ram, m, s, uv, p.level, p.linear, mode);
    if (!p.fraction) return a;
    return a + (rs8_sample_at(ram, m, s, uv, p.level + 1, p.linear, mode) - a) * p.fraction;
}

static inline RS8Color rs8_filter_mip(const uint8_t *ram, const RS8Image *m, const RS8Stage *s,
                                      RS8UV uv, RS8Mip p)
{
    return rs8_filter_levels(ram, m, s, uv, p, RS8_TAP_PIXEL);
}

static inline RS8Color rs8_filter_texture(const uint8_t *ram, const RS8Image *m, const RS8Stage *s,
                                          RS8UV uv, float lod, bool five_bits)
{
    if (!m->levels) return (RS8Color)0.f;
    RS8Mip p = rs8_choose_mip(s->u, s->v, s->mip, s->min, s->mag, m->levels - 1, lod);
    RS8TapMode mode = five_bits ? RS8_TAP_PIXEL_5 : RS8_TAP_PIXEL;
    return rs8_complete_sample(m->format, rs8_filter_levels(ram, m, s, uv, p, mode));
}

static inline RS8Color rs8_filter(const uint8_t *ram, const RS8Image *m, const RS8Stage *s,
                                  RS8UV uv, float lod)
{
    return rs8_filter_texture(ram, m, s, uv, lod, false);
}

#include "combiner8.h"
#include "blend8.h"
static inline bool rs8_compare(unsigned op, unsigned x, unsigned y)
{
    return (op - 1) & (x < y ? 1 : x == y ? 2 : 4);
}
