// D3D8/9 line lists and strips. Expand after clipping and T&L. Only
// staged vertices go to the existing CPU and Metal triangle back ends.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct { RS8Vertex v; RS8PSUV tex; } RS8LineEnd;

static bool rs8_line_range(const RS8Packet *q)
{
    bool list = q->primitive == RS8_LINES || q->primitive == RS8_LINES_LAST;
    if (!q->count || q->count > RS8_MAX_PRIMITIVES || !q->stride || q->stride > RS8_MAX_STRIDE ||
        !rs8_vertex_range(q) || !q->bytes || q->bytes % q->stride ||
        !rs8_index_span(q)) return false;
    if (q->indices) return rs8_wide_indices(q) || q->index_stride == (list ? 4u : 2u);
    unsigned n = list ? 2*q->count : q->count+1;
    return !q->index_stride && n <= q->bytes / q->stride && q->start <= q->bytes / q->stride - n;
}

// Clip a segment against the guard band, near/far, W and the enabled
// user planes. Both ends carry all linked shader outputs. The original
// leading colour for flat shading is independent of the cuts.
static unsigned rs8_clip_line(const RS8Context *ctx, RS8Clip *p, RS8PSUV *uv)
{
    unsigned mask = p[0].outside | p[1].outside;
    if (mask & RS8_CLIP_NONFINITE) return 0;
    if (!mask) return 2;
    RS8CutSource ends;
    const RS8CutSource *source = NULL;
    if (!ctx->planes) {
        ends = rs8_begin_cut(p, 2);
        source = &ends;
    }
    rs8_vertex_colors(p, 2);
    for (unsigned i = 0; i < 2; ++i) rs8_clip_weight(p+i, p[i].p.w, ctx->q);
    for (unsigned bits = mask & (127 | RS8_USER_BITS); bits;) {
        unsigned plane = rs8_clip_plane(bits);
        bits &= ~(1u << plane);
        double d[2];
        if (plane < RS8_USER_BIT) {
            for (unsigned i = 0; i < 2; ++i) d[i] = rs8_clip_distance(p[i].p, plane);
        } else {
            RS8Vec eq = rs8_vector(ctx->planes->equation[plane-RS8_USER_BIT], 16, 0);
            for (unsigned i = 0; i < 2; ++i) d[i] = rs8_user_distance(p[i].against, eq);
        }
        if (d[0] < 0 && d[1] < 0) return 0;
        if (d[0] >= 0 && d[1] >= 0) continue;
        unsigned out = d[0] < 0 ? 0 : 1;
        // The first output of a clipped two-vertex polygon is the
        // intersection, or the sole vertex exactly on the plane.
        RS8Clip cut[3];
        RS8PSUV attrib[3];
        if (!rs8_clip_attributes(p, 2, cut, plane, uv, attrib, ctx->planes, source)) return 0;
        p[out] = cut[0];
        uv[out] = attrib[0];
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (!(p[i].p.w > 0)) return 0;
        rs8_end_cut(p+i, source);
        rs8_clip_weight(p+i, 1.f / p[i].p.w, ctx->q);
    }
    return 2;
}

static void rs8_line_tex(RS8LineEnd *end)
{
    end->v.u  = end->tex.t[0].x; end->v.v  = end->tex.t[0].y;
    end->v.u1 = end->tex.t[1].x; end->v.v1 = end->tex.t[1].y;
    end->v.u2 = end->tex.t[2].x; end->v.v2 = end->tex.t[2].y;
}

// A terminal sample may have to be excluded even though the triangle
// contains its centre. Keep the original line (and all its attributes)
// intact. Put the terminal vertex first in both faces when trimming,
// so reversing winding or replaying the queue cannot move it.
static bool rs8_line_body(const RS8Packet *q, RS8PSBatch *batch, const RS8PSState *ps,
                          const RS8LineEnd *a, const RS8LineEnd *b, float nx, float ny,
                          bool drop_a, bool drop_b)
{
    const RS8LineEnd *end[4] = {a,b,a,b};
    // Smooth lines use one pixel of padding at each end and two
    // pixels on either side. The shader reconstructs the original
    // segment from the same snapped tangent on both halves.
    bool smooth = q->style.cull == RS8_SMOOTH_CULL;
    float tx = 0.f, ty = 0.f;
    if (smooth) {
        tx = ny;
        ty = -nx;
        nx *= 2.f;
        ny *= 2.f;
    }
    static const unsigned corners[2][6] = {{0,1,2, 2,1,3}, {1,2,0, 1,3,2}};
    for (unsigned j = 0; j < 2; ++j) {
        if (batch->visible == batch->capacity) return false;
        RS8Vertex *v = batch->position + 3*batch->visible;
        RS8PSFace *face = ps ? batch->face + batch->visible : NULL;
        for (unsigned k = 0; k < 3; ++k) {
            static const unsigned aa[6] = {0,1,2, 3,2,1};
            unsigned i = smooth ? aa[3*j+k] : corners[drop_b][3*j+k];
            v[k] = end[i]->v;
            v[k].x += i < 2 ? -nx : nx;
            v[k].y += i < 2 ? -ny : ny;
            if (smooth) {
                v[k].x += i & 1 ? tx : -tx;
                v[k].y += i & 1 ? ty : -ty;
            }
            if (face) face->v[k] = end[i]->tex;
        }
        bool keep;
        if (!rs8_order_face(q, v, &batch->budget, &keep, face ? face->v : NULL)) return false;
        if (!keep) continue;
        if (face && !rs8_ps_coords_for(ps, v, face, smooth)) return false;
        // Both corners have the same major coordinate, including
        // after subpixel snapping. Their minor coordinates differ.
        batch->skip_last[batch->visible++] = drop_a || drop_b ? (nx ? RS8_LINE_ROW : RS8_LINE_COLUMN) : 0;
    }
    return true;
}

// The D3D8/9 pixel centre is integral. For an aliased line, crossing
// the open end of a diamond counts the sample. LASTPIXEL also admits
// a final endpoint contained in a diamond. Ties go to the lower edge
// (and to the right corner for a Y-major line).
static bool rs8_line_pixel(RS8Vertex v, bool vertical, int *major)
{
    float x = ceilf(v.x - .5f), y = ceilf(v.y - .5f);
    float dx = fabsf(v.x - x), dy = v.y - y;
    *major = (int)(vertical ? y : x);
    float r = dx + fabsf(dy);
    return r < .5f || (r == .5f && (dy > 0 || (vertical && !dy)));
}

static bool rs8_line_segment(const RS8Context *ctx, RS8PSBatch *batch, const RS8PSState *ps,
                              RS8LineEnd *a, RS8LineEnd *b)
{
    const RS8Packet *q = ctx->q;
    // Decide all boundaries on the rasterizer's subpixel grid.
    a->v.x = roundf(a->v.x * RS8_GRID) / RS8_GRID;
    a->v.y = roundf(a->v.y * RS8_GRID) / RS8_GRID;
    b->v.x = roundf(b->v.x * RS8_GRID) / RS8_GRID;
    b->v.y = roundf(b->v.y * RS8_GRID) / RS8_GRID;
    float dx = b->v.x - a->v.x, dy = b->v.y - a->v.y;
    bool last = q->primitive >= RS8_LINES_LAST;
    if (!dx && !dy) {
        int unused;
        return !last || (q->preserve_winding & 6) || !rs8_line_pixel(a->v, false, &unused) ||
               rs8_point_quad(q, ctx->t, batch, ps, &a->v, &a->tex, 1, false, NULL);
    }
    if (q->style.cull == RS8_SMOOTH_CULL) {
        float k = RS8_GRID / hypotf(dx, dy);
        return rs8_line_body(q, batch, ps, a, b, roundf(-dy*k) / RS8_GRID, roundf(dx*k) / RS8_GRID,
                             false, false);
    }
    if (q->preserve_winding & 2) {
        // Multisampled lines are one pixel wide perpendicular to the
        // segment. Each sample tests against the actual rectangle.
        float k = .5f / hypotf(dx, dy);
        return rs8_line_body(q, batch, ps, a, b, -dy*k, dx*k, false, false);
    }
    bool vertical = fabsf(dy) > fabsf(dx);
    bool reverse = (vertical ? dy : dx) < 0;
    if (reverse) { RS8LineEnd *tmp = a; a = b; b = tmp; }
    float lo = vertical ? a->v.y : a->v.x, hi = vertical ? b->v.y : b->v.x;
    int first = (int)ceilf(lo), end = (int)ceilf(hi), k;
    if (rs8_line_pixel(a->v, vertical, &k)) first = k + (reverse && !last);
    if (rs8_line_pixel(b->v, vertical, &k)) end = k + (reverse || last);
    if (first >= end) return true;
    // The top-left rule already covers [ceil(lo),ceil(hi)). Extend
    // it with separate endpoint pixels so the interior gradient and
    // perspective weights never move when LASTPIXEL is toggled.
    if (first < lo) {
        if (!rs8_point_quad(q, ctx->t, batch, ps, &a->v, &a->tex, 1, false, NULL)) return false;
        if (++first >= end) return true;
    }
    if (end-1 >= hi) {
        if (!rs8_point_quad(q, ctx->t, batch, ps, &b->v, &b->tex, 1, false, NULL)) return false;
        if (first >= --end) return true;
    }
    return rs8_line_body(q, batch, ps, a, b, vertical ? -.5f : 0.f, vertical ? 0.f : .5f,
                         first > ceilf(lo), end < ceilf(hi));
}

// Reserve at most six triangles per input segment (one body and two
// caps). A full strip can exceed the two-faces-per-point limit. Grow
// as visible segments arrive; do not reserve 393210 shader faces for
// a strip that might be clipped completely.
static bool rs8_line_space(RS8PSBatch *batch, unsigned count, bool pixel)
{
    if (batch->capacity - batch->visible >= 6) return true;
    unsigned capacity = batch->capacity ? batch->capacity * 2 : 1024;
    if (capacity > 6*count) capacity = 6*count;
    if (capacity < batch->visible + 6) return false;
    size_t bytes = 3 * capacity * sizeof(*batch->position);
    RS8Vertex *v = realloc(batch->position, bytes + capacity);
    if (!v) return false;
    batch->position = v;
    // The last-sample flags follow the vertex array. Preserve them
    // through growth; point caps have no column or row to suppress.
    batch->skip_last = (uint8_t *)v + bytes;
    if (batch->visible)
        memmove(batch->skip_last, v + 3*batch->capacity, batch->visible);
    memset(batch->skip_last + batch->visible, 0, capacity - batch->visible);
    if (pixel) {
        RS8PSFace *f = realloc(batch->face, capacity * sizeof(*f));
        if (!f) return false;
        batch->face = f;
        memset(f + batch->visible, 0, (capacity - batch->visible) * sizeof(*f));
    }
    batch->capacity = capacity;
    return true;
}

static bool rs8_line_source(ND2 *d, RS8Packet *q, RS8PSBatch *batch, const RS8PSState *ps,
                            RS8Context *ctx, const RS8VS *vs, bool screen)
{
    bool list = q->primitive == RS8_LINES || q->primitive == RS8_LINES_LAST;
    bool wide = rs8_wide_indices(q);
    if (wide && !d->gpu) return false;
    unsigned size = q->index_stride * (q->count + !list);
    uint8_t *ix = size ? malloc(size) : NULL;
    RS8Reader reader = {.d = d};
    bool ok = false;
    if (size && (!ix || !rs8_read(d, ix, q->indices, size))) goto done;
    // Stage complete segments before any colour or depth write. In
    // particular, a bad index at the end must not commit a prefix.
    if (!rs8_line_space(batch, q->count, ps != NULL)) goto done;
    for (unsigned j = 0; j < q->count; ++j) {
        RS8LineEnd ends[2] = {0};
        bool discard = false;
        RS8Clip p[2] = {0};
        RS8PSUV uv[2] = {0};
        for (unsigned i = 0; i < 2; ++i) {
            unsigned n = (list ? 2*j : j) + i;
            unsigned index = q->start + (wide ? rs8_index32(ix + 4*n) : ix ? rs8_index16(ix + 2*n) : n);
            const uint8_t *src;
            uint8_t split[RS8_MAX_STRIDE];
            if (!rs8_source(q, &reader, index, &src, split)) goto done;
            if (screen) {
                RS8Vertex *v = &ends[i].v;
                if (!rs8_ps_screen(ctx, q, src, ps, v, uv+i, &discard)) goto done;
                if (discard) continue;
                if (!ctx->sampled && !rs8_eye_fog(q->style.fog) && q->style.shade != RS8_SHADE_PERSPECTIVE)
                    v->rw = 1;
                if (!(v->rw > 1.e-18f && v->rw <= 1.e18f)) goto done;
            } else {
                if (vs) {
                    if (!rs8_vs_attributes(vs, src, p+i, q->style.fog, uv+i)) goto done;
                } else {
                    if (!rs8_attributes(ctx, src, p+i, uv+i)) goto done;
                    if (ps && !ctx->lit && !(q->fvf & 128)) p[i].secondary.xyz = 0.f;
                }
                if (ctx->planes && !rs8_user_vertex(ctx, src, p+i, vs != NULL)) goto done;
            }
        }
        if (discard) continue;
        if (ctx->wrap) rs8_wrap_attributes(ctx->wrap, uv, 2);
        if (!screen) {
            RS8Clip first = p[0];
            if (!rs8_clip_line(ctx, p, uv)) continue;
            for (unsigned i = 0; i < 2; ++i)
                if (!rs8_project(ctx, p+i, &first, &ends[i].v)) goto done;
        } else if (q->style.shade == 1) {
            ends[1].v.diffuse = ends[0].v.diffuse;
            unsigned keep = q->style.fog == 1 ? 0xff000000u : 0;
            ends[1].v.secondary = (ends[1].v.secondary & keep) | (ends[0].v.secondary & ~keep);
        }
        for (unsigned i = 0; i < 2; ++i) {
            ends[i].tex = uv[i];
            if (!ps) rs8_line_tex(ends+i);
        }
        if (!rs8_line_space(batch, q->count, ps != NULL) ||
            !rs8_line_segment(ctx, batch, ps, ends, ends+1)) goto done;
    }
    ok = true;
done:
    free(ix);
    return ok;
}
