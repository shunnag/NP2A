// D3D8 point lists. Expand after T&L so a centre beyond an XY clip plane
// can still cover the viewport. Clipped triangles share all colour and
// depth attributes and use the ordinary raster/Metal back ends.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "point_clip8.h"

static bool rs8_point_quad(const RS8Packet *q, const RS8Transform *t, RS8PSBatch *batch,
                           const RS8PSState *ps, const RS8Vertex *center, const RS8PSUV *tex,
                           float size, bool sprite, const RS8PointClip *planes)
{
    float x = center->x, y = center->y;
    float left = x - size * .5f, top = y - size * .5f;
    // Clip the footprint, not the centre, retaining the fraction of
    // the texture visible at a sub-viewport edge. D3D8 samples at integers.
    float l = fmaxf(left, t->x - .5f), u = fmaxf(top, t->y - .5f);
    float r = fminf(x + size * .5f, t->x + t->width - .5f);
    float b = fminf(y + size * .5f, t->y + t->height - .5f);
    if (!(l < r && u < b)) return true;
    RS8PointXY polygon[RS8_POINT_CORNERS] = {{l,u}, {r,u}, {r,b}, {l,b}};
    unsigned count = 4;
    if (planes && !rs8_point_polygon(planes, center, polygon, &count)) return false;
    static const unsigned order[6] = {0,1,3, 3,1,2};
    for (unsigned j = 0; j + 2 < count; ++j) {
        if (batch->visible >= batch->capacity) return false;
        RS8Vertex *v = batch->position + 3 * batch->visible;
        RS8PSFace *face = ps ? batch->face + batch->visible : NULL;
        for (unsigned k = 0; k < 3; ++k) {
            unsigned index = count == 4 ? order[3*j + k] : k == 0 ? count - 1 : j + k - 1;
            v[k] = *center;
            v[k].x = (float)polygon[index].x;
            v[k].y = (float)polygon[index].y;
            float s = (v[k].x - left) / size;
            float h = (v[k].y - top) / size;
            if (face) {
                if (!sprite) face->v[k] = *tex;
                else if (ps->model20 == 2) {
                    // SM3 packs colour and texture components into arbitrary v#.
                    // Keep every component that is not declared as TEXCOORD.
                    const RS8PS30Signature *in = &((const RS8PS20State *)ps)->input;
                    const RS8Vec uv = {s,h,0,1};
                    face->v[k] = *tex;
                    for (unsigned m = 0; m < RS8_PS30_INPUTS; ++m)
                        for (unsigned j = 0; j < 4; ++j)
                            if ((in->semantic[m][j] & 15) == RS8_SEM_TEX)
                                face->v[k].t[m][j] = uv[j];
                } else {
                    for (unsigned m = 0; m < RS8_PS20_COORDS; ++m) face->v[k].t[m] = (RS8Vec){s,h,0,1};
                }
            } else if (sprite) {
                v[k].u = v[k].u1 = v[k].u2 = s;
                v[k].v = v[k].v1 = v[k].v2 = h;
            } else {
                v[k].u = tex->t[0].x;  v[k].v = tex->t[0].y;
                v[k].u1 = tex->t[1].x; v[k].v1 = tex->t[1].y;
                v[k].u2 = tex->t[2].x; v[k].v2 = tex->t[2].y;
            }
        }
        bool keep;
        if (!rs8_order_face(q, v, &batch->budget, &keep, face ? face->v : NULL)) return false;
        if (!keep) continue;
        if (face && !rs8_ps_coords(ps, v, face)) return false;
        ++batch->visible;
    }
    return true;
}

#include "lines8.h"

static bool rs8_point_range(const RS8Packet *q)
{
    return !(q->indices || q->index_stride || !q->stride || q->stride > RS8_MAX_STRIDE ||
        !q->count || q->count > RS8_MAX_PRIMITIVES || !rs8_vertex_range(q) ||
        q->bytes % q->stride || q->bytes / q->stride > RS8_MAX_VERTICES ||
        q->count > q->bytes / q->stride || q->start > q->bytes / q->stride - q->count);
}

static bool rs8_point_source(ND2 *d, RS8Packet *q, RS8PSBatch *batch, const RS8PSState *ps,
                             bool program, bool dual, bool triple, const RS8PointDraw *call,
                             const uint8_t *source)
{
    const RS8PointState *p = &call->state;
    const RS8VSDraw *draw = &call->shader.vertex;
    const RS8Dual *layers = &draw->triple.env.dual;
    const RS8Transform *t = &layers->model.tl;
    RS8Context ctx = {.planes = batch->planes};
    RS8Skin skin;
    RS8VS vs;
    RS8VS20 vs20;
    bool screen = !program && (q->fvf & 14) == 4;
    if (screen && ctx.planes) return false;
    bool line = rs8_is_line(q->primitive);
    bool scale = !line && (p->scale & 1) && !screen && !program;
    bool crop = ctx.planes && (p->scale & RS8_POINT_PLANES);
    RS8PointClip planes = {0};
    float lo = rs8_float(p->minimum), hi = rs8_float(p->maximum);
    float a = rs8_float(p->a), b = rs8_float(p->b), c = rs8_float(p->c);
    if (!rs8_viewport(&ctx, t, q) || (!line && (!isfinite(lo) || !isfinite(hi) || lo < 0 || hi < 0)) ||
        (scale && (!(a >= 0 && b >= 0 && c >= 0) || !isfinite(a+b+c)))) return false;
    hi = fminf(hi, RS8_MAX_POINT_SIZE);
    lo = fminf(hi, lo);
    unsigned mask = ps ? ps->program.coords :
        !!q->image.levels | ((dual && layers->second.layer.image.levels) << 1) |
        ((triple && draw->triple.third.layer.image.levels) << 2);
    if (!line && p->sprite) mask = 0;
    if (program) {
        if (!rs8_vs_open(d, &draw->binding, q->stride, &vs, &vs20)) return false;
        batch->vs20 = vs.extended != NULL;
        if (ps && ps->model20 == 2 && (!batch->vs20 ||
            !rs8_vs30_link(&vs20, &((const RS8PS20State *)ps)->input))) return false;
    } else if (screen) {
        unsigned set[RS8_PS20_COORDS] = {q->style.stage.coord, layers->second.layer.stage.coord,
                                           draw->triple.third.layer.stage.coord};
        if (ps) for (unsigned j = 0; j < (ps->model20 ? RS8_PS20_COORDS : RS8_PS14_SAMPLERS); ++j) set[j] = rs8_ps_map(ps, j)->stage.coord;
        if (ps && ps->model20 == 2) {
            if (!rs8_ps_layout(&ctx, ps, q)) return false;
        } else if (!rs8_screen_layout(&ctx, q, mask, set)) return false;
    } else if ((ps && ps->model20 == 2) || !rs8_skin_open(source ? NULL : d, &ctx, &skin, q) ||
               !rs8_camera_stages(&ctx, t, q, &layers->second, &draw->triple.third,
                                  &call->shader.pixel.fourth, mask, ps)) return false;
    if (!program && !ctx.lit && !(q->fvf & 128)) q->style.specular = 0;
    q->style.cull = 1;
    if (line) {
        ctx.sampled = mask;
        return !source && rs8_line_source(d, q, batch, ps, &ctx, program ? &vs : NULL, screen);
    }
    // Even a maximally sized DP2 range has bounded temporary storage.
    // No geometry becomes visible until the entire range has passed.
    unsigned per = 2 + (crop ? __builtin_popcount(ctx.planes->mask) : 0);
    batch->capacity = q->count * per;
    if (batch->capacity > 2 * RS8_MAX_PRIMITIVES) batch->capacity = 2 * RS8_MAX_PRIMITIVES;
    batch->position = malloc(3 * batch->capacity * sizeof(*batch->position));
    if (!batch->position) return false;
    if (ps) {
        batch->face = calloc(batch->capacity, sizeof(*batch->face));
        if (!batch->face) return false;
    }
    RS8Reader reader = {.d = d};
    for (unsigned i = 0; i < q->count; ++i) {
        uint8_t split[RS8_MAX_STRIDE];
        const uint8_t *src;
        if (source) src = source + (q->start + i) * q->stride;
        else if (!rs8_source(q, &reader, q->start + i, &src, split)) return false;
        float size = rs8_float(p->size);
        RS8Clip clip;
        if (!program && (q->fvf & 32)) {
            unsigned offset = screen ? 16 : (q->fvf & 16) ? 24 : 12;
            if (ctx.skin) offset += 4 * ctx.skin->fields;
            memcpy(&size, src + offset, 4);
        }
        RS8Vertex v = {0};
        RS8PSUV tex = {0};
        if (screen) {
            if (!rs8_ps_screen(&ctx, q, src, ps, &v, &tex)) return false;
            if (v.z < fminf(ctx.z0, ctx.z1) || v.z > fmaxf(ctx.z0, ctx.z1)) continue;
        } else {
            if (program) {
                if (!rs8_vs_evaluate(&vs, src, &clip, q->style.fog, &tex, &size)) return false;
            } else {
                if (!rs8_attributes(&ctx, src, &clip, &tex)) return false;
                if (ps && !ctx.lit && !(q->fvf & 128)) clip.secondary.xyz = 0.f;
            }
            if ((clip.outside & RS8_CLIP_NONFINITE) || clip.p.w <= 0 || clip.p.z < 0 || clip.p.z > clip.p.w) continue;
            if (ctx.planes) {
                if (!rs8_user_vertex(&ctx, src, &clip, program)) return false;
                if (!crop && (clip.outside & RS8_USER_BITS)) continue;
            }
            RS8Vec ndc = clip.p / clip.p.w;
            if (!rs8_finite(ndc)) return false;
            v.x = t->x + (1.f + ndc.x) * (.5f * t->width);
            v.y = t->y + (1.f - ndc.y) * (.5f * t->height);
            v.z = ctx.z0 + (ctx.z1 - ctx.z0) * ndc.z;
            v.diffuse = rs8_pack(clip.diffuse);
            v.secondary = rs8_pack(clip.secondary);
            v.fog = clip.fog;
            if (rs8_eye_fog(q->style.fog)) v.rw = 1.f / clip.p.w;
            if (scale) {
                RS8Vec eye = rs8_weighted(&ctx, src, rs8_vector(src, 12, 1), false);
                float d2 = rs8_dot(eye, eye);
                float denom = a + b * sqrtf(d2) + c * d2;
                if (!isfinite(denom)) return false;
                size = denom > 0 ? t->height * size / sqrtf(denom) : hi;
            }
        }
        // Constant reciprocal W across the quad cancels in interpolation.
        if (!rs8_eye_fog(q->style.fog)) v.rw = 1.f;
        if (!isfinite(size) || !isfinite(v.x) || !isfinite(v.y)) return false;
        size = fminf(hi, fmaxf(lo, size));
        const RS8PointClip *limit = NULL;
        if (crop && size > 1.f) {
            if (!planes.mask && !rs8_point_axes(&ctx, program, &planes)) return false;
            for (unsigned bits=planes.mask; bits; bits &= bits-1) {
                unsigned j = __builtin_ctz(bits);
                RS8Vec n = rs8_vector(ctx.planes->equation[j], 16, 0);
                planes.distance[j] = rs8_user_distance(clip.against, n) / clip.p.w;
            }
            limit = &planes;
        } else if (crop && (clip.outside & RS8_USER_BITS)) continue;
        if (size > 0 && !rs8_point_quad(q, t, batch, ps, &v, &tex, size, p->sprite, limit)) return false;
    }
    return true;
}

static bool rs8_points(ND2 *d, RS8Packet *q, RS8PSBatch *batch, const RS8PSState *ps,
                       bool program, bool dual, bool triple)
{
    RS8PointDraw call;
    if (!d->gpu || !d->page ||
        !(rs8_is_line(q->primitive) ? rs8_line_range(q) : rs8_point_range(q)) ||
        !nd2_request(d, &call, sizeof call))
        return false;
    return rs8_point_source(d, q, batch, ps, program, dual, triple, &call, NULL);
}
