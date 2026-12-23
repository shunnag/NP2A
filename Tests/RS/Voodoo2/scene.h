/* Original, deterministic geometry. No board ROM or vendor API needed.
 * The reference and the RS CPU issue the same public register commands.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_LAB_SCENE_H
#define RS_V2_LAB_SCENE_H
#include "raster.h"
#include <math.h>
#include <stdlib.h>

typedef struct { unsigned offset; uint32_t value; } V2Write;
typedef struct { unsigned n; V2Write words[65536]; } V2Stream;

static void v2_push(V2Stream *s, unsigned off, uint32_t val)
{
    if (s->n == sizeof s->words / sizeof *s->words) abort();
    s->words[s->n++] = (V2Write){off, val};
}

static void v2_rect(V2Stream *s, unsigned x, unsigned y, unsigned w, unsigned h, unsigned rgb)
{
    v2_push(s, V2_CLIP_X, (x << 16) | (x + w));
    v2_push(s, V2_CLIP_Y, (y << 16) | (y + h));
    v2_push(s, V2_COLOR1, rgb);
    v2_push(s, V2_FILL, 0);
}

static void v2_face(V2Stream *s, V2Point a, V2Point b, V2Point c)
{
    V2Point v[] = {a, b, c};
    for (unsigned i = 0; i < 3; ++i) {
        v2_push(s, V2_AX + i*8, (uint16_t)v[i].x);
        v2_push(s, V2_AX + i*8 + 4, (uint16_t)v[i].y);
    }
    v2_push(s, V2_TRI, v2_side(a, b, c) < 0 ? 0x80000000u : 0);
}

static void v2_quad(V2Stream *s, unsigned x, unsigned y, unsigned w, unsigned h)
{
    int l = (int)x * 16, r = (int)(x+w) * 16, t = (int)y * 16, b = (int)(y+h) * 16;
    V2Point lt = {l,t}, rt = {r,t}, rb = {r,b}, lb = {l,b};
    v2_face(s, lt, rt, rb);
    v2_face(s, lt, lb, rb);
}

static unsigned v2_tint(unsigned rgb, double light, double white)
{
    unsigned mix = 0;
    for (int i = 0; i < 24; i+=8) {
        double value = ((rgb >> i) & 255) * light + white;
        mix |= (unsigned)fmax(0, fmin(value, 255)) << i;
    }
    return mix;
}

typedef struct { double x, y, z; } V2Vector;
typedef struct { V2Point p[3]; int z[3]; double depth; unsigned color, order; } V2Facet;

static int v2_depth(const void *p, const void *q)
{
    const V2Facet *a = p, *b = q;
    if (a->depth != b->depth) return a->depth > b->depth ? 1 : -1;
    return (int)a->order - (int)b->order;
}

static V2Vector v2_ring(double u, double v, double angle, double tilt)
{
    double major = .235 + .065 * cos(v), x = major * cos(u), y = major * sin(u), z = .065 * sin(v);
    double w = y * cos(tilt) - z * sin(tilt);
    return (V2Vector){x * cos(angle) - w * sin(angle), x * sin(angle) + w * cos(angle),
                      z * cos(tilt) + y * sin(tilt)};
}

/* Convert projected depths into the chip's starting Z and per-pixel
 * gradients. Coordinates have four fractional bits, Z has twelve. */
static bool v2_z_plane(V2Stream *s, const V2Facet *f)
{
    V2Point a = f->p[0], b = f->p[1], c = f->p[2];
    int64_t det = v2_side(a, b, c);
    if (!det) return false;
    int64_t dzb = f->z[1] - f->z[0], dzc = f->z[2] - f->z[0];
    int64_t dx = (dzb * (c.y-a.y) - dzc * (b.y-a.y)) * 65536 / det;
    int64_t dy = (dzc * (b.x-a.x) - dzb * (c.x-a.x)) * 65536 / det;
    if (dx < INT32_MIN || dx > INT32_MAX || dy < INT32_MIN || dy > INT32_MAX) abort();
    v2_push(s, V2_Z, (uint32_t)f->z[0] * 4096);
    v2_push(s, V2_Z + 32, (uint32_t)dx);
    v2_push(s, V2_Z + 64, (uint32_t)dy);
    return true;
}

static void v2_rings(V2Stream *s, unsigned width, unsigned height, bool depth)
{
    enum { N = 52, M = 14 };
    V2Facet *facets = calloc(4 * N * M, sizeof(V2Facet));
    if (!facets) abort();
    unsigned count = 0;
    const double tau = 6.283185307179586;
    for (unsigned ring = 0; ring < 2; ++ring) {
        double angle = ring ? -0.49 : 0.44;
        double tilt = ring ? 0.8 : -0.84;
        double cx = width * (ring ? .625 : .375), cy = height * .46;
        if (depth) {
            angle = ring ? 0.84 : -0.79;
            tilt = ring ? -0.92 : 0.86;
            cy = height * (ring ? 0.57 : 0.43);
        }
        for (int u = 0; u < N; ++u) for (int v = 0; v < M; ++v) {
            V2Vector pts[4];
            for (int j = 0; j < 4; ++j)
                pts[j] = v2_ring(tau * (u + (j & 1)) / N, tau * (v + (j >> 1)) / M, angle, tilt);
            for (int half = 0; half < 2; ++half) {
                V2Vector a = pts[half ? 3 : 0], b = pts[half ? 2 : 1], c = pts[half ? 1 : 2];
                double x = (b.y-a.y)*(c.z-a.z) - (b.z-a.z)*(c.y-a.y);
                double y = (b.z-a.z)*(c.x-a.x) - (b.x-a.x)*(c.z-a.z);
                double z = (b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x);
                if (z <= 0) continue;
                double length = sqrt(x*x + y*y + z*z);
                double light = (-.53*x - .57*y + .62*z) / length;
                double shining = fmax(0, (-.29*x - .32*y + .9*z) / length);
                double edge = 1.0 - z / length;
                V2Facet *f = &facets[count];
                f->order = count++;
                f->depth = a.z + b.z + c.z;
                f->color = v2_tint(ring ? 0xff7535 : 0x26c4ee,
                                   .30 + .84*fmax(0, light) + .28*edge,
                                   pow(shining, 26) * 190 + 30*edge*edge);
                V2Vector points[] = {a,b,c};
                for (unsigned j = 0; j < 3; ++j) {
                    double scale = height * 1.26 / (1.0 - points[j].z * .45);
                    f->p[j].x = (int)lround(16 * (cx + scale * points[j].x));
                    f->p[j].y = (int)lround(16 * (cy + scale * points[j].y));
                    if (depth)
                        f->z[j] = (int)lround(32768 - 72000 * points[j].z / (1.0 - points[j].z * .45));
                }
            }
        }
    }
    if (!depth) qsort(facets, count, sizeof *facets, v2_depth);
    v2_push(s, V2_COLOR_PATH, 2 | (depth ? V2_CLAMP : 0));
    for (unsigned i = 0; i < count; ++i) {
        const V2Facet *f = facets + i;
        if (depth && !v2_z_plane(s, f)) continue;
        v2_push(s, V2_COLOR1, f->color);
        v2_face(s, f->p[0], f->p[1], f->p[2]);
    }
    free(facets);
}

/* Two small level-zero patches. Vary the two TMUs independently, leave
 * their base addresses different, and read them through two color paths. */
static void v2_texture(V2Stream *s, unsigned unit, unsigned x, unsigned y, unsigned w)
{
    unsigned tag = 0x800u << unit;
    v2_push(s, V2_TEX_BASE + tag, unit * 0x4000);
    v2_push(s, V2_TEX_MODE + tag, V2_565 | V2_REPLACE);
    for (unsigned t = 0; t < 16; ++t) {
        for (unsigned u = 0; u < 64; u += 2) {
            uint16_t rgb = v2_rgb(((t/4) ^ (u/4)) & 1 ? (unit ? 0xff8b54 : 0x51d9fd) : 0x223651);
            v2_push(s, V2_TEX + unit * V2_TMU_APERTURE + 512*t + 2*u, rgb * 0x10001u);
        }
    }
    if (unit) v2_push(s, V2_TEX_MODE + 0x800, V2_565);
    v2_push(s, V2_COLOR_PATH, V2_TEX_COLOR);
    v2_push(s, V2_S, 0);
    v2_push(s, V2_T, 0);
    v2_push(s, V2_S + 32, (64 << 18) / w);
    v2_push(s, V2_T + 32, 0);
    v2_push(s, V2_S + 64, 0);
    v2_push(s, V2_T + 64, (16 << 18) / (w / 4));
    v2_quad(s, x, y, w, w / 4);
}

static void v2_backdrop(V2Stream *s, unsigned width, unsigned height)
{
    s->n = 0;
    v2_push(s, V2_FBZ, V2_BACK | V2_RGB | 1);
    v2_push(s, V2_LFB_MODE, 16);
    v2_push(s, V2_CLIP_X, width);
    v2_push(s, V2_CLIP_Y, height);
    v2_push(s, V2_COLOR_PATH, 0);
    /* Interpolated RGB backdrop. */
    static const unsigned ramp[][3] = {{6,10,19}, {12,20,44}, {27,33,64}};
    for (unsigned i = 0; i < 3; i++) {
        v2_push(s, V2_RED + 4*i, ramp[i][0] << 12);
        v2_push(s, V2_RED + 32 + 4*i, (ramp[i][1] << 12) / width);
        v2_push(s, V2_RED + 64 + 4*i, (ramp[i][2] << 12) / height);
    }
    v2_quad(s, 0, 0, width, height);
    const unsigned d = width / 20;
    for (unsigned x = d; x < width; x += d)
        v2_rect(s, x, 0, 1, height, 0x23344f);
    for (unsigned y = d; y < height; y += d)
        v2_rect(s, 0, y, width, 1, 0x23344f);
    v2_push(s, V2_CLIP_X, width);
    v2_push(s, V2_CLIP_Y, height);
}

static void v2_z_scene(V2Stream *s, unsigned width, unsigned height)
{
    v2_backdrop(s, width, height);
    /* Keep the colour backdrop. Clear just the Z buffer and submit
       unsorted triangles. Both boards see the same global Y coordinate. */
    v2_push(s, V2_FBZ, V2_BACK | V2_WRITE_Z | 1);
    v2_push(s, V2_ZA, 0xffff);
    v2_push(s, V2_FILL, 0);
    v2_push(s, V2_FBZ, V2_BACK | V2_RGB | V2_WRITE_Z | V2_TEST_Z | V2_LT | 1);
    v2_rings(s, width, height, true);
    v2_push(s, V2_SWAP, 1);
}

static void v2_scene(V2Stream *s, unsigned width, unsigned height)
{
    v2_backdrop(s, width, height);
    v2_rings(s, width, height, false);
    const unsigned d = width / 20;
    unsigned w = (width / 5) & ~3u, bottom = height - w / 4 - d / 2;
    v2_texture(s, 0, d, bottom, w);
    v2_texture(s, 1, width - d - w, bottom, w);
    /* LFB stripes at a fixed 1024-pixel pitch, even on narrower modes. */
    for (unsigned j = 0; j < 16; ++j) {
        unsigned y = bottom + w / 8 - 8 + j;
        for (unsigned x = (width * 3 / 10) & ~1u; x < width * 7 / 10; x += 2) {
            uint16_t pixel = v2_rgb((y & 1) ? 0xff834a : 0x40cffb);
            v2_push(s, V2_LFB + y * 2048 + x * 2, pixel * 0x10001u);
        }
    }
    v2_push(s, V2_SWAP, 1);
}

static void v2_mode(V2Stream *s, unsigned width, unsigned height, bool pair)
{
    s->n = 0;
    unsigned columns = (width + 63) / 64;
    /* Match the extra line reserved by the original SLI initialization.
       A 1024-wide layout needs the high bit of the tile count. */
    unsigned pages = columns * (pair ? (height / 2 + 32) / 32 : (height + 31) / 32);
    v2_push(s, V2_DIM, (height << 16) | (width-1));
    v2_push(s, V2_INIT1, ((columns & 15) << 4) | ((columns >> 4) << 24) | (pair ? V2_SLI : 0));
    v2_push(s, V2_INIT2, (pages << 11) | (pair ? V2_SYNC : 0));
}
#endif
