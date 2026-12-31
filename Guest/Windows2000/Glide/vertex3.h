/* User-defined Glide 3 vertex records. Byte offsets may be unaligned.
 * Never retain pointers into an application's input arrays.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

enum { P_XY, P_Z, P_W, P_Q, P_FOG, P_A, P_RGB, P_ARGB, P_ST, P_TEXQ, P_ST1, P_TEXQ1, P_COUNT };
typedef struct {
    uint32_t enabled;
    uint16_t offset[P_COUNT];
} Layout3;

typedef struct {
    Layout3 layout;
    uint32_t clip;
    int32_t x, y, width, height;
    float near_z, far_z;
} Transform3;

typedef struct {
    float x, y, z, w, q, r, g, b, a, s, t, tq, fog, s1, t1, tq1;
} Vertex3;

static inline int param3(unsigned id)
{
    switch (id) {
    case 0x01: return P_XY;
    case 0x02: return P_Z;
    case 0x03: return P_W;
    case 0x04: return P_Q;
    case 0x05: return P_FOG;
    case 0x10: return P_A;
    case 0x20: return P_RGB;
    case 0x30: return P_ARGB;
    case 0x40: return P_ST;
    case 0x41: return P_ST1;
    case 0x50: return P_TEXQ;
    case 0x51: return P_TEXQ1;
    default: return -1;
    }
}

static inline unsigned param_size3(unsigned slot)
{
    return slot == P_RGB ? 12 : slot == P_ST || slot == P_ST1 || slot == P_XY ? 8 : 4;
}

static inline int set_layout3(Layout3 *l, unsigned id, int offset, unsigned enable)
{
    int p = param3(id);
    if (p < 0 || enable > 1) return 0;
    if (!enable) {
        l->enabled &= ~(1u << p);
        return 1;
    }
    if ((unsigned)offset > 65536 - param_size3(p)) return 0;
    if (p == P_ARGB) l->enabled &= ~((1u << P_A) | (1u << P_RGB));
    if (p == P_RGB || p == P_A) l->enabled &= ~(1u << P_ARGB);
    l->offset[p] = (uint16_t)offset;
    l->enabled |= 1u << p;
    return 1;
}

static inline int layout_fits3(const Layout3 *l, unsigned stride)
{
    if (l->enabled >> P_COUNT) return 0;
    if ((l->enabled & (1u << P_ARGB)) && (l->enabled & ((1u << P_RGB) | (1u << P_A)))) return 0;
    for (unsigned i = 0; i < P_COUNT; ++i)
        if ((l->enabled & (1u << i)) && l->offset[i] + param_size3(i) > stride) return 0;
    return 1;
}

static inline float field3(const uint8_t *src)
{
    float f;
    __builtin_memcpy(&f, src, sizeof f);
    return f;
}

static inline Vertex3 decode3(const Transform3 *tr, const void *ptr)
{
    const Layout3 *l = &tr->layout;
    const uint8_t *src = ptr;
#define HAS(p) (l->enabled & (1u << (p)))
#define AT(p) (src + l->offset[p])
#define READ(p, def) (HAS(p) ? field3(AT(p)) : (def))
    Vertex3 v = {.x = field3(AT(P_XY)), .y = field3(AT(P_XY)+4), .z = READ(P_Z, 0),
                 .w = READ(P_W, 1), .q = READ(P_Q, 1), .fog = READ(P_FOG, 0),
                 .s = READ(P_ST, 0), .t = HAS(P_ST) ? field3(AT(P_ST)+4) : 0};
    v.tq = READ(P_TEXQ, tr->clip ? 1 : v.q);
    v.s1 = READ(P_ST1, v.s);
    v.t1 = HAS(P_ST1) ? field3(AT(P_ST1)+4) : v.t;
    v.tq1 = READ(P_TEXQ1, v.tq);
    if (HAS(P_ARGB)) {
        uint32_t c;
        __builtin_memcpy(&c, AT(P_ARGB), 4);
        v.r = (c >> 16) & 255;
        v.g = (c >> 8) & 255;
        v.b = c & 255;
        v.a = c >> 24;
    } else {
        float scale = tr->clip ? 255.f : 1.f;
        v.a = HAS(P_A) ? scale * field3(AT(P_A)) : 255;
        v.r = HAS(P_RGB) ? scale * field3(AT(P_RGB)) : 255;
        v.g = HAS(P_RGB) ? scale * field3(AT(P_RGB)+4) : 255;
        v.b = HAS(P_RGB) ? scale * field3(AT(P_RGB)+8) : 255;
    }
#undef READ
#undef AT
#undef HAS
    return v;
}

static inline double distance3(const Vertex3 *v, unsigned plane)
{
    double f = plane < 2 ? v->x : plane < 4 ? v->y : v->z;
    return (plane & 1) ? v->w - f : v->w + f;
}

// Approach a crossing from the closer endpoint, breaking ties
// toward the inside. Opposite edge directions must produce the same
// position and attributes, even when the ratio of W values is large.
static inline Vertex3 cut3(Vertex3 a, Vertex3 b, double da, double db)
{
    if (__builtin_fabs(da) > __builtin_fabs(db) ||
        (__builtin_fabs(da) == __builtin_fabs(db) && da < 0)) {
        Vertex3 swap = a; a = b; b = swap;
        double d = da; da = db; db = d;
    }
    if (!da) return a;
    double t = da / (da - db);
#define MIX(f) a.f = (float)(a.f + ((double)b.f - a.f) * t)
    MIX(x); MIX(y); MIX(z); MIX(w); MIX(q); MIX(r); MIX(g); MIX(b); MIX(a);
    MIX(s); MIX(t); MIX(tq); MIX(fog);
    MIX(s1); MIX(t1); MIX(tq1);
#undef MIX
    return a;
}

// Clip homogeneous coordinates and attributes before dividing by W.
// One extra vertex per clipping plane is sufficient for a triangle.
enum { MAX_CLIP3 = 9 };
// Bit i names the edge starting at vertex i. While clipping, attach
// each flag to the end of its edge instead. A new segment along the
// clipping plane never inherits a boundary requested by the caller.
static inline unsigned clip_edges3(Vertex3 polygon[MAX_CLIP3], unsigned *edges)
{
    Vertex3 tmp[MAX_CLIP3];
    unsigned incoming = edges ? ((*edges & 3u) << 1) | ((*edges >> 2) & 1u) : 0;
    unsigned n = 3;
    for (unsigned k = 0; k < 6; ++k) {
        Vertex3 *p = k & 1 ? tmp : polygon, *out = k & 1 ? polygon : tmp;
        Vertex3 a = p[n-1];
        double da = distance3(&a, k);
        unsigned m = 0, next = 0;
        for (unsigned i = 0; i < n; ++i) {
            double db = distance3(&p[i], k);
            unsigned selected = (incoming >> i) & 1;
            if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
                if (m == MAX_CLIP3) return 0;
                if (da > 0) next |= selected << m;
                out[m++] = cut3(a, p[i], da, db);
            }
            if (db >= 0) {
                if (m == MAX_CLIP3) return 0;
                if (da >= 0 || db > 0) next |= selected << m;
                out[m++] = p[i];
            }
            a = p[i];
            da = db;
        }
        if (m < 3) return 0;
        incoming = next;
        n = m;
    }
    if (edges) *edges = (incoming >> 1) | ((incoming & 1u) << (n-1));
    return n;
}

static inline unsigned clip_triangle3(Vertex3 polygon[MAX_CLIP3])
{
    return clip_edges3(polygon,0);
}

static inline int clip_line3(Vertex3 *a, Vertex3 *b)
{
    for (unsigned k = 0; k < 6; ++k) {
        double da = distance3(a, k), db = distance3(b, k);
        if (da < 0 && db < 0) return 0;
        if (da < 0) *a = cut3(*a, *b, da, db);
        else if (db < 0) *b = cut3(*a, *b, da, db);
    }
    return 1;
}

static inline int window3(const Transform3 *tr, unsigned aspect, unsigned second,
                          const Vertex3 *in, Vertex2 *out)
{
    float x = in->x, y = in->y, z = in->z, s = in->s, t = in->t;
    float s1 = in->s1, t1 = in->t1;
    float iw = 1.f;
    if (tr->clip) {
        if (!(in->w > 0 && in->w < 0x1p100f) || aspect > 6 || second > 6) return 0;
        iw = 1.f / in->w;
        x = tr->x + (.5f * tr->width) * (1.f + x * iw);
        y = tr->y + (.5f * tr->height) * (1.f + y * iw);
        z = 65535.f * (tr->near_z + (tr->far_z - tr->near_z) * .5f * (1.f + z * iw));
        s *= iw * (float)(256u >> (aspect > 3 ? aspect - 3 : 0));
        t *= iw * (float)(256u >> (aspect < 3 ? 3 - aspect : 0));
        s1 *= iw * (float)(256u >> (second > 3 ? second - 3 : 0));
        t1 *= iw * (float)(256u >> (second < 3 ? 3 - second : 0));
    }
    if (!(x > -0x1p22f && x < 0x1p22f && y > -0x1p22f && y < 0x1p22f)) return 0;
    *out = (Vertex2){.x = x, .y = y, .z = in->fog * iw, .ooz = z, .oow = in->q * iw,
                     .r = in->r, .g = in->g, .b = in->b, .a = in->a,
                     .uv = {{s, t, in->tq * iw}, {s1, t1, in->tq1 * iw}}};
    return 1;
}
