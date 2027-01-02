// D3D8/9 non-solid triangle fill. Carry original edge membership
// through clipping. Never outline a clip plane or triangulation seam.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// Adjacent expanded faces with the same post-clip depth offset share
// a material. All such runs are still staged before the first write.
static bool rs8_fill_bias(RS8PSBatch *batch, const RS8Vertex *v, int64_t area)
{
    float m = area ? rs8_depth_slope(v[1].x - v[0].x, v[1].y - v[0].y,
        v[2].x - v[0].x, v[2].y - v[0].y, v[1].z - v[0].z, v[2].z - v[0].z,
        (1.f / (float)area) * RS8_UNIT_AREA) : 0.f;
    float offset = batch->constant + batch->slope * m;
    if (!isfinite(offset)) return false;
    unsigned bits;
    memcpy(&bits, &offset, sizeof bits);
    if (!batch->run_count || batch->runs[batch->run_count - 1].bias != bits) {
        if (batch->run_count == batch->run_capacity) {
            unsigned n = batch->run_capacity ? 2 * batch->run_capacity : 16;
            struct RS8FillRun *p = realloc(batch->runs, sizeof(*p) * n);
            if (!p) return false;
            batch->run_capacity = n;
            batch->runs = p;
        }
        batch->runs[batch->run_count++].bias = bits;
    }
    batch->runs[batch->run_count - 1].end = batch->visible;
    return true;
}

static bool rs8_fill_triangle(const RS8Context *ctx, RS8PSBatch *batch,
                              const RS8PSState *ps, const RS8PointState *point,
                              const RS8LineEnd *poly, const unsigned *tags, const float *sizes,
                              unsigned count, const unsigned index[3], unsigned edges,
                              unsigned cull, bool two_sided)
{
    const RS8Packet *q = ctx->q;
    RS8Vertex v[3];
    V2Point grid[3];
    for (unsigned i = 0; i < 3; ++i) {
        v[i] = poly[index[i]].v;
        grid[i] = (V2Point){(int)roundf(v[i].x * RS8_GRID), (int)roundf(v[i].y * RS8_GRID)};
        v[i].x = grid[i].x / (float)RS8_GRID;
        v[i].y = grid[i].y / (float)RS8_GRID;
    }
    int64_t area = v2_side(grid[0], grid[1], grid[2]);
    bool back = area <= 0;
    if (cull == (back ? 3u : 2u)) return true;
    unsigned before = batch->visible;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned a = index[i], b = index[(i+1)%3];
        // Only the outgoing boundary side owns this original corner.
        if ((a+1)%count != b && (b+1)%count != a) continue;
        if (q->primitive == RS8_LINES) {
            if (!(tags[a] & tags[b] & edges)) continue;
            RS8LineEnd x = poly[a], y = poly[b];
            if (!rs8_line_space(batch, q->count*3, ps != NULL) ||
                !rs8_line_segment(ctx, batch, ps, &x, &y)) return false;
        } else {
            // A retained original vertex belongs to exactly two of
            // the three edges. A newly cut vertex belongs to at most one.
            unsigned k = tags[a] == 5 ? 0 : tags[a] == 3 ? 1 : tags[a] == 6 ? 2 : 3;
            if (k == 3 || !sizes[k]) continue;
            if (!rs8_line_space(batch, q->count*3, ps != NULL) ||
                !rs8_point_quad(q, ctx->t, batch, ps, &poly[a].v, &poly[a].tex,
                                sizes[k], point->sprite, NULL)) return false;
        }
    }
    // Coverage has a canonical winding. VFACE and two-sided stencil
    // see the orientation of the triangle that supplied the edge.
    if (back && two_sided) for (unsigned i = before; i < batch->visible; ++i) {
        rs8_reverse(batch->position + 3*i, ps ? batch->face[i].v : NULL);
        // rs8_ps_coords ran on the clockwise expansion. Only SM3
        // reserves the fourth LOD lane for the vFace sign.
        if (ps && ps->model20 == 2) batch->face[i].lod.w = -1.f;
    }
    return before == batch->visible || !batch->slope || rs8_fill_bias(batch, v, area);
}

// Share per-vertex size and distance attenuation with point lists.
static bool rs8_fill_size(const RS8Context *ctx, const RS8PointState *p, const uint8_t *src,
                          float lo, float hi, bool scale, float *size)
{
    if (scale) {
        RS8Vec eye = rs8_weighted(ctx, src, rs8_vector(src, 12, 1), false);
        float d2 = rs8_dot(eye, eye);
        float denom = rs8_float(p->a) + rs8_float(p->b)*sqrtf(d2) + rs8_float(p->c)*d2;
        if (!isfinite(denom)) return false;
        *size = denom > 0 ? ctx->t->height * *size / sqrtf(denom) : hi;
    }
    if (!isfinite(*size)) return false;
    *size = fminf(hi, fmaxf(lo, *size));
    return true;
}

static float rs8_initial_size(const RS8Context *ctx, const RS8PointState *p,
                              const uint8_t *src, bool program, bool screen)
{
    unsigned fvf = ctx->q->fvf;
    float size = rs8_float(p->size);
    if (!program && (fvf & 32)) {
        unsigned offset = screen ? 16 : (fvf & 16) ? 24 : 12;
        if (ctx->skin) offset += 4 * ctx->skin->fields;
        memcpy(&size, src + offset, 4);
    }
    return size;
}

static bool rs8_polygon_source(ND2 *d, RS8Packet *q, RS8PSBatch *batch, const RS8PSState *ps,
                               RS8Context *ctx, const RS8VS *vs, bool screen,
                               const RS8PointState *point, float lo, float hi, bool scale)
{
    RS8Packet tri = *q;
    unsigned fill = rs8_polygon_fill(tri.primitive);
    bool perimeter = tri.primitive == RS8_WIRE_FAN;
    if (perimeter) {
        if (tri.indices || tri.start || tri.count > 30) return false;
        tri.index_stride = 0;
    }
    tri.primitive &= 3;
    unsigned bytes;
    if (!rs8_input(d, &tri, tri.stride, &bytes)) return false;
    uint8_t *ix = bytes ? malloc(bytes) : NULL;
    RS8Reader reader = {.d=d};
    bool ok = false, wire = fill == RS8_FILL_WIRE;
    if (bytes && (!ix || !rs8_read(d, ix, tri.indices, bytes))) goto done;
    // The edges form a closed loop. Each corner is owned by the
    // outgoing edge, irrespective of the line-list LASTPIXEL state.
    q->primitive = wire ? RS8_LINES : RS8_POINTS;
    q->style.cull = (q->preserve_winding & 4) ? RS8_SMOOTH_CULL : 1;
    q->preserve_winding &= ~1u;
    if (!rs8_line_space(batch, 3*q->count, ps != NULL)) goto done;
    for (unsigned j = 0; j < tri.count; ++j) {
        RS8LineEnd poly[RS8_CLIP_MAX];
        RS8Clip clip[2][RS8_CLIP_MAX];
        RS8PSUV uv[2][RS8_CLIP_MAX];
        RS8Polygon shape = {0};
        unsigned tags[RS8_CLIP_MAX] = {5,3,6};
        unsigned mask = 0, reject = 127 | RS8_USER_BITS, count = 3;
        // Old D3DHAL_DP2INDEXEDTRIANGLELIST appends a WORD of
        // D3DTRIFLAG_EDGEENABLE1..3. Compact lists have no such field.
        unsigned edges = tri.index_stride == 8 ? (rs8_index16(ix + 8*j + 6) >> 8) & 7 : 7;
        if (perimeter) {
            unsigned flags = q->index_stride;
            edges = (!j && (flags & 1)) | (((flags >> (j+1)) & 1) << 1) |
                    ((j+1 == tri.count && (flags & (1u << (j+2)))) << 2);
            // Flat fans use (outer0, outer1, centre) to retain the
            // provoking colour. Rotate the three local flags as well.
            if (q->style.shade == 1) edges = (edges >> 1) | ((edges & 1) << 2);
        }
        float sizes[3] = {0};
        bool discard = false;
        for (unsigned k = 0; k < 3; ++k) {
            const uint8_t *src;
            uint8_t split[RS8_MAX_STRIDE];
            unsigned index = rs8_vertex_index(&tri, ix, j, k);
            if (!rs8_source(&tri, &reader, index, &src, split)) goto done;
            if (!wire) sizes[k] = rs8_initial_size(ctx, point, src, vs != NULL, screen);
            RS8PSUV *tex = uv[0] + k;
            *tex = (RS8PSUV){0};
            if (screen) {
                RS8Vertex *v = &poly[k].v;
                // Read the original triangle. Its winding and clipped
                // edges still need the triangle guard band even when
                // q now describes the output as separate points.
                if (!rs8_ps_screen(ctx, &tri, src, ps, v, tex, &discard)) goto done;
                if (discard) continue;
                if (!ctx->sampled && !rs8_eye_fog(q->style.fog) && q->style.shade != RS8_SHADE_PERSPECTIVE)
                    v->rw = 1.f;
                if (q->style.shade == 1 && k) {
                    v->diffuse = poly[0].v.diffuse;
                    unsigned keep = q->style.fog == 1 ? 0xff000000u : 0;
                    v->secondary = (v->secondary & keep) | (poly[0].v.secondary & ~keep);
                }
            } else {
                RS8Clip *p = clip[0]+k;
                if (vs) {
                    if (!rs8_vs_evaluate(vs, src, p, q->style.fog, tex, wire ? NULL : sizes+k)) goto done;
                } else {
                    if (!rs8_attributes(ctx, src, p, tex)) goto done;
                    if (ps && !ctx->lit && !(q->fvf & 128)) p->secondary.xyz = 0.f;
                }
                if (ctx->planes && !rs8_user_vertex(ctx, src, p, vs != NULL)) goto done;
                mask |= p->outside;
                reject &= p->outside;
            }
            if (!wire && !rs8_fill_size(ctx, point, src, lo, hi, scale, sizes+k)) goto done;
        }
        if (discard) continue;
        if (ctx->wrap) rs8_wrap_attributes(ctx->wrap, uv[0], 3);
        if (!screen) {
            if (reject || (mask & RS8_CLIP_NONFINITE)) continue;
            RS8Clip first = clip[0][0];
            mask = rs8_prepare_clip(ctx, clip[0], mask, false);
            for (unsigned k = 0; k < 3; ++k) clip[0][k].outside = tags[k] << RS8_EDGE_SHIFT;
            if (mask) count = rs8_clip_polygon(clip, uv, mask, &shape, ctx);
            if (count > RS8_CLIP_MAX) goto done;
            if (count < 3) continue;
            for (unsigned k = 0; k < count; ++k) {
                const RS8Clip *p = clip[shape.side] + k;
                tags[k] = p->outside >> RS8_EDGE_SHIFT;
                if (!rs8_project(ctx, p, &first, &poly[k].v)) goto done;
            }
        }
        for (unsigned k = 0; k < count; ++k) {
            poly[k].tex = uv[shape.side][k];
            if (!ps) rs8_line_tex(poly+k);
        }
        for (unsigned k = 2; k < count; ++k) {
            unsigned index[3];
            rs8_polygon_triangle(&shape, k, index);
            if (!rs8_fill_triangle(ctx, batch, ps, point, poly, tags, sizes, count,
                                   index, edges, tri.style.cull, tri.preserve_winding & 1)) goto done;
        }
    }
    ok = true;
done:
    q->preserve_winding = tri.preserve_winding;
    free(ix);
    return ok;
}
