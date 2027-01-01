/* Clip a convex Glide primitive after projection and before triangulation.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

typedef struct {
    float x, y, z, rhw;
    uint32_t color, specular;
    float u, v;
} TL;
typedef struct { TL v; Projected second; float fog; } GlideVertex;

typedef struct {
    float edge[4];  // right, bottom, left, top, in D3D window coordinates
    unsigned second, fog;
} GlideWindow;

static inline float visible_area(const GlideVertex *a, const GlideVertex *b, const GlideVertex *c,
                                 unsigned lower, unsigned cull)
{
    float area = (b->v.x - a->v.x) * (c->v.y - a->v.y) - (b->v.y - a->v.y) * (c->v.x - a->v.x);
    // Glide culls by the signed area in the caller's coordinates.
    // project() has already flipped Y for the lower-left origin.
    // AA still needs the physical winding to place the outside strip.
    float orientation = lower ? -area : area;
    if (!area || !__builtin_isfinite(area) || (cull == 1 && orientation < 0) ||
        (cull == 2 && orientation > 0)) return 0;
    return area;
}

static inline GlideVertex crossing(const GlideVertex *start_vertex, const GlideVertex *end_vertex, double fraction,
                                   unsigned axis, float edge, const GlideWindow *window)
{
    TL a = start_vertex->v, b = end_vertex->v;
    float t = (float)fraction;
    // Interpolate S/W, T/W and Q, then divide. A weight rounded to
    // one would lose a small but visible contribution from the other
    // endpoint when the application uses single-precision x87.
    double qa = (1. - fraction) * a.rhw, qb = fraction * b.rhw;
    double q = a.rhw == b.rhw ? a.rhw : qa + qb;
    float u = a.u, v = a.v;
    if (a.rhw == b.rhw || q <= 0) {
        u = (float)(a.u + ((double)b.u - a.u) * fraction);
        v = (float)(a.v + ((double)b.v - a.v) * fraction);
    } else if (u != b.u || v != b.v) {
        double inverse = 1. / q;
        u = (float)((qa * a.u + qb * b.u) * inverse);
        v = (float)((qa * a.v + qb * b.v) * inverse);
    }
    // Flat colours are common on textured geometry. Preserve their
    // exact codes without six guest x87 conversions per intersection.
    uint32_t rgba = a.color, specular = a.specular;
    if (rgba != b.color) {
        rgba = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            float x = (a.color >> shift) & 255, y = (b.color >> shift) & 255;
            rgba |= component(x + (y - x) * t) << shift;
        }
    }
    if (specular != b.specular) {
        float start = a.specular >> 24, end = b.specular >> 24;
        float za = (a.specular >> 16) & 255, zb = (b.specular >> 16) & 255;
        specular = (component(start + (end - start) * t) << 24) | (component(za + (zb - za) * t) << 16);
    }
    float x = edge, y = edge;
    if (axis) x = (float)(a.x + ((double)b.x - a.x) * fraction);
    else y = (float)(a.y + ((double)b.y - a.y) * fraction);
    GlideVertex cut = {.v = {x, y, a.z + (b.z - a.z) * t, (float)q, rgba, specular, u, v}};
    if (window->second) {
        Projected p = start_vertex->second, r = end_vertex->second;
        cut.second = (Projected){(float)(p.s + ((double)r.s - p.s)*fraction),
                                 (float)(p.t + ((double)r.t - p.t)*fraction),
                                 (float)(p.q + ((double)r.q - p.q)*fraction)};
    }
    if (window->fog)
        cut.fog = start_vertex->fog + (end_vertex->fog - start_vertex->fog) * t;
    return cut;
}

// A convex polygon gains at most one vertex per clipping plane.
// A convex combination stays inside every plane that contained both
// endpoints. Skip those passes without changing the intersection order.
static inline unsigned clip_convex(GlideVertex **result, GlideVertex *scratch, unsigned n, unsigned capacity,
                                   const GlideWindow *window)
{
    GlideVertex *p = *result;
    const float *edge = window->edge;
    if (n < 3 || n > capacity) return 0;
    unsigned any = 0, common = 15;
    for (unsigned i = 0; i < n; ++i) {
        float x = p[i].v.x, y = p[i].v.y;
        if (!__builtin_isfinite(x) || !__builtin_isfinite(y)) return 0;
        unsigned outside = (x > edge[0]) | ((y > edge[1]) << 1) |
                           ((x < edge[2]) << 2) | ((y < edge[3]) << 3);
        any |= outside;
        common &= outside;
    }
    if (common) return 0;
    for (unsigned k = 0; k < 4 && n >= 3; ++k) {
        if (!(any & (1u << k))) continue;
        const GlideVertex *prev = p+n-1;
        double last = (double)(k & 1 ? prev->v.y : prev->v.x) - edge[k];
        unsigned m = 0;
        for (unsigned i = 0; i < n; ++i) {
            double d = (double)(k & 1 ? p[i].v.y : p[i].v.x) - edge[k];
            if ((last < 0 && d > 0) || (last > 0 && d < 0)) {
                if (m == capacity) return 0;
                // Use the nearer endpoint first on both sides of a shared
                // edge. Pin the constrained coordinate even for long edges.
                GlideVertex *cut = scratch + m++;
                if (__builtin_fabs(last) < __builtin_fabs(d) ||
                    (__builtin_fabs(last) == __builtin_fabs(d) && last < 0))
                    *cut = crossing(prev, p+i, last / (last - d), k & 1, edge[k], window);
                else
                    *cut = crossing(p+i, prev, d / (d - last), k & 1, edge[k], window);
            }
            if (k < 2 ? d <= 0 : d >= 0) {
                if (m == capacity) return 0;
                scratch[m++] = p[i];
            }
            prev = p+i;
            last = d;
        }
        n = m;
        GlideVertex *swap = p;
        p = scratch;
        scratch = swap;
    }
    *result = p;
    return n;
}

// The half-pixel shift is exactly eight 12.4 units. Round the
// binary32 significand directly so ties do not depend on the caller's
// x87 rounding mode. clip_convex has already bounded the coordinate.
static inline float snap_window(float coordinate)
{
    union { float f; uint32_t bits; } value = {coordinate};
    unsigned magnitude = value.bits & 0x7fffffff;
    if (magnitude <= 0x3d000000) return 0.f;  // |x| <= 1/32
    if (magnitude < 0x3d800000) return coordinate < 0.f ? -1.f/16.f : 1.f/16.f;
    unsigned exponent = magnitude >> 23;
    if (exponent >= 127 + 19) return coordinate;
    unsigned shift = 127 + 19 - exponent;
    unsigned step = 1u << shift;
    value.bits += (step >> 1) - 1 + ((value.bits >> shift) & 1);
    value.bits &= ~(step - 1);
    return value.f;
}
