// A programmable fragment draw uses the existing DP2 stream, clipping,
// setup and Z/blend rules. Validate the entire batch before touching any
// pixel. Up to eight sets of homogeneous coordinates live only for this draw.
static bool rs8_ps_images(ND2 *d, RS8PSState *ps, const unsigned *maps, unsigned units, bool cascade)
{
    ND2 request = *d;
    for (unsigned j = 0; j < units; ++j) {
        if (!(ps->program.samples & (1u << j))) continue;
        RS8PSMap *m = rs8_ps_mutable(ps, j);
        const RS8Stage *s = &m->stage;
        if (!rs8_address_valid(s) ||
            s->mag < 1 || s->mag > 2 || s->min < 1 || s->min > RS8_MIN_LIMIT || !rs8_mip_valid(s)) return false;
        unsigned faces = ps->cubes & (1u << j) ? 6 : 1;
        bool tmu = rs8_tmu_active(s->color);
        if (tmu && (ps->model20 || !ps->program.phase14 || cascade || j >= 2 ||
                    faces != 1 || (ps->cubes & rs8_volume_bit(j)) || s->min > 2 ||
                    !rs8_tmu_valid(s->color) || rs8_max_mip(s->u))) return false;
        request.state.address = maps[j];
        if (ps->cubes & rs8_volume_bit(j)) {
            RS8Volume v;
            if (faces != 1 || s->min > 2 || !nd2_request(&request, &v, sizeof v) ||
                !rs8_volume_valid(&v.image, v.depth, XPDM_HEAP, XPDM_BYTES) ||
                v.address_w < 1 || v.address_w > 5) return false;
            if (cascade && (s->color <= 1 || !rs8_layer_state(s) || !rs8_matches_image(s->color, v.image.format)))
                return false;
            m->face[0] = v.image;
            m->depth = v.depth;
            m->address_w = v.address_w;
            m->border = v.border;
        } else if (!nd2_request(&request, m->face, (unsigned)sizeof(RS8Image) * faces)) return false;
        for (unsigned k = 0; !m->depth && k < faces; ++k) {
            const RS8Image *im = m->face + k;
            if (!rs8_image_valid(im, XPDM_HEAP, XPDM_BYTES)) return false;
            if (cascade && (s->color <= 1 || !rs8_layer_ok(im, s) ||
                (rs8_bump(s->color) && (j + 1 >= ps->program.addressing || !maps[j+1] ||
                                         (j && rs8_bump(ps->map[j-1].stage.color)))))) return false;
            if (faces == 6 && (!rs8_dimension(im->width) || im->width != im->height || im->width != m->face->width ||
                im->levels != m->face->levels || im->format != m->face->format)) return false;
        }
        if (tmu) {
            unsigned top = (s->color >> 17) & 15u;
            const RS8Image *im = m->face;
            if ((im->width > im->height ? im->width : im->height) != (256u >> top) ||
                im->levels > 9 - top) return false;
        }
        if (ps->model20 && (((RS8PS20State *)ps)->helpers & (1u << j)) && !rs8_ps14_vary(m))
            ((RS8PS20State *)ps)->helpers &= ~(1u << j);
    }
    return true;
}

static bool rs8_ps2x_read(ND2 *request, const RS8PS20Code *code,
                           RS8PS20Info *info, RS8PSInstruction *inst)
{
    RS8PS2XHeader h;
    memcpy(&h, code->code, sizeof h);
    if (!h.words || h.words > RS8_PS2X_WORDS) return false;
    unsigned words[RS8_PS2X_WORDS];
    for (unsigned k = 0; k < h.words; k += RS8_PS2X_PAGE) {
        request->state.address = h.address[k / RS8_PS2X_PAGE];
        unsigned n = h.words - k;
        if (n > RS8_PS2X_PAGE) n = RS8_PS2X_PAGE;
        if (!nd2_request(request, words + k, 4*n)) return false;
    }
    if (code->size == RS8_PS2F_BLOCK || code->size == RS8_PS2D_BLOCK) {
        RS8PS2FlowHeader flow;
        memcpy(&flow, code->code, sizeof flow);
        return rs8_ps20_parse(info, inst, words, h.words, code->size == RS8_PS2D_BLOCK ? 3 : 2, &flow.constants);
    }
    return rs8_ps20_stream(info, inst, words, h.words, code->size == RS8_PS2A_BLOCK ? 2 : 1);
}

static bool rs8_ps20_open(ND2 *d, const RS8PSBinding *p, RS8PS20State *state)
{
    ND2 request = *d;
    request.state.address = p->program;
    RS8PS20Code code;
    RS8PS20Info info;
    if (!nd2_request(&request, &code, sizeof code)) return false;
    if (code.size == RS8_PS2X || code.size == RS8_PS2A_BLOCK ||
        code.size == RS8_PS2F_BLOCK || code.size == RS8_PS2D_BLOCK) {
        if (!rs8_ps2x_read(&request, &code, &info, state->inst)) return false;
    } else if (!rs8_ps20_decode(&info, state->inst, &code)) return false;
    if ((rs8_sampler_mask(info.samples) & p->cubes) != info.cubes) return false;
    RS8PSState *ps = &state->base;
    ps->model20 = 1;
    ps->program.count = info.count;
    ps->program.coords = info.coords;
    ps->program.samples = info.samples;
    ps->program.writes_depth = info.writes_depth;
    ps->cubes = info.cubes;
    state->helpers = info.dependent;
    state->outputs = info.outputs;
    for (unsigned j = 0; j < RS8_PS20_CONSTANTS; ++j) {
        RS8Vec v = rs8_vector(code.constants[j], 16, 0);
        if (!rs8_finite(v)) return false;
        state->constants[j] = v;
    }
    memcpy(ps->transform, code.transform, sizeof ps->transform);
    memcpy(ps->texture, code.texture, sizeof ps->texture);
    memcpy(state->transform, code.transform + 2, sizeof state->transform);
    memcpy(state->texture, code.texture + 2, sizeof state->texture);
    for (unsigned i = 0; i < RS8_PS20_SAMPLERS; ++i)
        rs8_ps_mutable(ps, i)->stage = code.stages[i];
    return rs8_ps_images(d, ps, code.maps, RS8_PS20_SAMPLERS, false);
}
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static bool rs8_ps_open(ND2 *d, const RS8PSDraw *call, RS8PSState *ps, unsigned op)
{
    bool cascade = op == RS8_PS_CASCADE || op == RS8_CASCADE6;
    bool extended = op == RS8_PS14_DRAW || op == RS8_CASCADE6;
    const RS8PSBinding *p = &call->pixel;
    const RS8Triple *t = &call->vertex.triple;
    const RS8Dual *dual = &t->env.dual;
    RS8PS14Code full;
    const unsigned *matrix[] = {t->env.bump, t->middle_bump, p->bump2, p->bump3,
                                full.upper.bump[0], full.upper.bump[1]};
    unsigned maps[RS8_PS14_SAMPLERS] = {p->maps[0], p->maps[1], p->maps[2], p->maps[3]};
    unsigned units = extended ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
    ND2 request = *d;
    bool project = (p->cubes & RS8_PS_PROJECTED) != 0;
    if ((project && op == RS8_PS14_DRAW) ||
        (p->cubes & ~(RS8_PS_PROJECTED | rs8_sampler_mask((1u << units) - 1)))) return false;
    request.state.address = p->program;
    if (extended) {
        if (cascade) {
            if (!nd2_request(&request, &full.upper, sizeof full.upper)) return false;
            ps->program.phase14 = 1;
        } else if (!nd2_request(&request, &full, sizeof full) || !rs8_ps14_decode(&ps->program, &full))
            return false;
        for (unsigned i = 0; i < 2; ++i) {
            maps[i+4] = full.upper.maps[i];
            ps->transform[i] = full.upper.extra[i].transform;
            memcpy(ps->texture[i], full.upper.extra[i].texture, sizeof ps->texture[i]);
        }
    }
    if (cascade) {
        if (!call->vertex.binding.layers || call->vertex.binding.layers > units ||
            (extended && call->vertex.binding.layers <= RS8_PS_SAMPLERS)) return false;
        ps->program.addressing = call->vertex.binding.layers;
        for (unsigned j = 0; j < ps->program.addressing; ++j)
            if (maps[j]) ps->program.samples |= 1u << j;
        ps->program.coords = ps->program.samples;
        ps->constants[0] = rs8_rgba(dual->model.packet.style.factor);
    } else {
        if (!extended) {
            RS8PSCode code;
            if (!nd2_request(&request, &code, sizeof code) || !rs8_ps_decode(&ps->program, &code)) return false;
        }
        for (unsigned j = 0; j < RS8_PS_CONSTANTS; ++j) {
            RS8Vec v = rs8_vector(p->constants[j], 16, 0);
            if (!rs8_finite(v)) return false;
            ps->constants[j] = __builtin_elementwise_max((RS8Vec)(-1.f), __builtin_elementwise_min(v, (RS8Vec)1.f));
        }
    }
    ps->cubes = p->cubes & rs8_sampler_mask(ps->program.samples);
    ps->projection = 0;
    if (project) {
        const unsigned flags[] = {dual->model.tl.transform, dual->second.transform, t->third.transform,
                                  p->fourth.transform, ps->transform[0], ps->transform[1]};
        for (unsigned j = 0; j < units; ++j) {
            if (!(ps->program.coords & (1u << j)) || !(flags[j] & 0x100u)) continue;
            unsigned count = flags[j] ^ 0x100u;
            if (count < 2 || count > 4) return false;
            ps->projection |= count << (3*j);
        }
    }
    for (unsigned j = 0; j < units; ++j) {
        RS8PSMap *m = ps->map + j;
        m->stage = j >= 4 ? full.upper.extra[j-4].layer.stage :
                   j == 3 ? p->fourth.layer.stage : j == 2 ? t->third.layer.stage :
                   j == 1 ? dual->second.layer.stage : dual->model.packet.style.stage;
        if ((ps->program.samples | ps->program.bump14) & (1u << j)) {
            memcpy(m->bump, matrix[j], sizeof m->bump);
            for (unsigned k = 0; k < 6; ++k)
                if (!(fabsf(m->bump[k]) <= 32768.f)) return false;
        }
        if (!(ps->program.samples & (1u << j))) {
            if (cascade && j < ps->program.addressing) {
                m->face->format = RS8_COLOR_ONLY;
                if (!rs8_layer_ok(m->face, &m->stage)) return false;
            }
            continue;
        }
    }
    return rs8_ps_images(d, ps, maps, units, cascade);
}

// DP2 may contain software-transformed XYZRHW data even with a pixel
// shader. Derive each set's own width from FVF, including 3D directions.
static bool rs8_screen_layout(RS8Context *ctx, const RS8Packet *q, unsigned mask,
                              const unsigned coord_set[RS8_PS20_COORDS])
{
    unsigned sets = (q->fvf >> 8) & 15;
    unsigned offset[9];
    if (!rs8_screen_offsets(q, offset)) return false;
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) {
        if (!(mask & (1u << j))) continue;
        unsigned coord = coord_set[j];
        if (coord >= sets) return false;
        ctx->tex_offset[j] = offset[coord];
        ctx->tex_size[j] = offset[coord + 1] - offset[coord];
    }
    return true;
}

static bool rs8_ps_layout(RS8Context *ctx, const RS8PSState *ps, const RS8Packet *q)
{
    unsigned set[RS8_PS20_COORDS] = {0};
    for (unsigned i = 0; i < (ps->model20 ? RS8_PS20_COORDS : RS8_PS14_SAMPLERS); ++i)
        set[i] = rs8_ps_map(ps, i)->stage.coord;
    return rs8_screen_layout(ctx, q, ps->program.coords, set);
}

static bool rs8_ps_screen(const RS8Context *ctx, const RS8Packet *q, const uint8_t *src,
                          RS8Vertex *v, RS8PSUV *uv)
{
    *v = (RS8Vertex){.diffuse = 0xffffffffu, .secondary = 0xff000000u};
    memcpy(v, src, 16);
    if (!(fabsf(v->x) <= 8192.f && fabsf(v->y) <= 8192.f && fabsf(v->z) <= 65536.f)) return false;
    unsigned color = 16 + 4 * !!(q->fvf & 32);
    if (q->fvf & 64) memcpy(&v->diffuse, src + color, 4);
    if (q->fvf & 128) memcpy(&v->secondary, src + color + 4 * !!(q->fvf & 64), 4);
    if ((q->style.fog & RS8_FOG_FBI) && !rs8_fog_plane(v, src)) return false;
    if (q->fvf & RS8_FVF_FOG) {
        unsigned offset = color + 4 * (!!(q->fvf & 64) + !!(q->fvf & 128));
        memcpy(&v->fog, src + offset, 4);
        if (!isfinite(v->fog)) return false;
        if (q->style.fog != RS8_FOG_FACTOR) v->far_z = 0.f;
    }
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j)
        uv->t[j] = rs8_vector(src + ctx->tex_offset[j], ctx->tex_size[j], 1.f);
    return true;
}

static bool rs8_ps_coords(const RS8PSState *ps, const RS8Vertex *v, RS8PSFace *face)
{
    RS8Vertex tri[3];
    memcpy(tri, v, sizeof tri);
    for (unsigned i = 0; i < 3; ++i)
        if (!(v[i].rw > 1.e-18f && v[i].rw <= 1.e18f)) return false;
    float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
    face->lod = (RS8Color)0.f;
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) {
        for (unsigned k = 0; k < 3; ++k) {
            RS8Vec t = face->v[k].t[j];
            if (!rs8_uv_range(t)) return false;
            tri[k].u = t.x;
            tri[k].v = t.y;
        }
        if (j < 4 && area && !ps->model20 && !ps->program.phase14 && (ps->program.samples & (1u << j))) {
            if (ps->map[j].depth && v[0].rw == v[1].rw && v[1].rw == v[2].rw)
                face->lod[j] = rs8_ps_lod(ps->map+j, rs8_affine_step(v, 1.f / area),
                                          face->v[0].t[j], face->v[1].t[j], face->v[2].t[j]);
            else face->lod[j] = rs8_lod(ps->map[j].face, tri, 1.f / area, 0);
        }
    }
    return true;
}

typedef struct {
    RS8Vertex *position;
    RS8PSFace *face;
    unsigned visible, capacity, budget;
    bool vs20;
    const RS8Planes9 *planes;
} RS8PSBatch;

static bool rs8_ps_grow(RS8PSBatch *batch, unsigned n)
{
    if (n > 65536 || !n) return false;
    RS8Vertex *v = realloc(batch->position, n * 3 * sizeof(*v));
    if (!v) return false;
    batch->position = v;
    RS8PSFace *f = realloc(batch->face, n * sizeof(*f));
    if (!f) return false;
    batch->face = f;
    batch->capacity = n;
    return true;
}

#include "points8.h"

// The slow recovery path receives a verified slice of the original
// indexed draw. It cannot observe a remapped or modified guest page.
typedef struct {
    const RS8VS *program;
    const uint32_t *indices;
    const uint8_t *stream;
} RS8PSReplay;

static bool rs8_ps_geometry(ND2 *d, RS8Packet *q, const RS8PSDraw *call,
                            const RS8PSState *ps, RS8PSBatch *batch, const RS8PSReplay *saved)
{
    const RS8VSDraw *state = &call->vertex;
    const RS8Dual *dual = &state->triple.env.dual;
    unsigned size = 0;
    if (!saved && !rs8_input(d, q, q->stride, &size)) return false;
    RS8Context ctx = {.planes = batch->planes};
    RS8Skin skin;
    RS8VS vs;
    RS8VS20 vs20;
    bool program = state->binding.program != 0, screen = !program && (q->fvf & 14) == 4;
    if (screen && ctx.planes) return false;
    if (program) {
        if (!rs8_viewport(&ctx, &dual->model.tl, q) ||
            (!saved && !rs8_vs_open(d, &state->binding, q->stride, &vs, &vs20))) return false;
        batch->vs20 = !saved && vs.extended;
        ctx.sampled = ps->program.coords;
    } else if (screen) {
        if (!rs8_ps_layout(&ctx, ps, q)) return false;
    } else if (!rs8_skin_open(saved ? NULL : d, &ctx, &skin, q) ||
               !rs8_camera_stages(&ctx, &dual->model.tl, q, &dual->second,
                                  &state->triple.third, &call->pixel.fourth, ps->program.coords, ps)) return false;
    if (!rs8_ps_grow(batch, q->count)) return false;
    RS8Reader reader = {.d = d};
    uint8_t *ix = size ? malloc(size) : NULL;
    if (size && (!ix || !rs8_read(d, ix, q->indices, size))) goto fail;
    enum { CACHE = 64 };
    unsigned tags[CACHE] = {0};
    RS8Clip cache[CACHE];
    RS8PSUV attrs[CACHE];
    for (unsigned j = 0; j < q->count; ++j) {
        RS8Vertex poly[RS8_CLIP_MAX];
        RS8Clip clip[2][RS8_CLIP_MAX];
        RS8PSUV uv[2][RS8_CLIP_MAX];
        RS8Polygon shape = {0};
        unsigned count = 3, mask = 0, reject = 127 | RS8_USER_BITS;
        for (unsigned k = 0; k < 3; ++k) {
            unsigned index = saved ? saved->indices[3*j + k] : rs8_vertex_index(q, ix, j, k);
            unsigned slot = index & (CACHE - 1);
            if (index >= q->bytes / q->stride) goto fail;
            if (screen || tags[slot] != index + 1) {
                uint8_t bytes[RS8_MAX_STRIDE];
                const uint8_t *src;
                if (saved) src = saved->stream + index * q->stride;
                else if (!rs8_source(q, &reader, index, &src, bytes)) goto fail;
                if (screen) {
                    if (!rs8_ps_screen(&ctx, q, src, poly + k, uv[0] + k)) goto fail;
                    continue;
                }
                RS8Clip *p = cache + slot;
                attrs[slot] = (RS8PSUV){0};
                if (program) {
                    if (!rs8_vs_attributes(saved ? saved->program : &vs, src, p,
                                           q->style.fog, attrs + slot)) goto fail;
                } else {
                    if (!rs8_attributes(&ctx, src, p, attrs + slot)) goto fail;
                    if (!ctx.lit && !(q->fvf & 128)) p->secondary.xyz = 0.f;
                }
                if (ctx.planes && !rs8_user_vertex(&ctx, src, p, program)) goto fail;
                tags[slot] = index + 1;
            }
            clip[0][k] = cache[slot];
            uv[0][k] = attrs[slot];
            mask |= cache[slot].outside;
            reject &= cache[slot].outside;
        }
        if (!screen) {
            if (reject || (mask & RS8_CLIP_NONFINITE)) continue;
            RS8Clip first = clip[0][0];
            mask = rs8_prepare_clip(&ctx, clip[0], mask);
            if (mask) count = rs8_clip_polygon(clip, uv, mask, &shape, ctx.planes);
            if (count > RS8_CLIP_MAX) goto fail;
            for (unsigned k = 0; k < count; ++k)
                if (!rs8_project(&ctx, clip[shape.side] + k, &first, poly + k)) goto fail;
        }
        for (unsigned i = 2; i < count; ++i) {
            if (batch->visible == batch->capacity &&
                (batch->capacity == 65536 || !rs8_ps_grow(batch, batch->capacity > 32768 ?
                                                           65536 : batch->capacity * 2))) goto fail;
            RS8Vertex *v = batch->position + 3 * batch->visible;
            RS8PSFace *face = batch->face + batch->visible;
            unsigned index[3];
            rs8_polygon_triangle(&shape, i, index);
            for (unsigned k = 0; k < 3; ++k) {
                unsigned p = index[k];
                v[k] = poly[p];
                face->v[k] = uv[shape.side][p];
            }
            bool keep;
            if (!rs8_order_face(q, v, &batch->budget, &keep, face->v)) goto fail;
            if (!keep) continue;
            if (!rs8_ps_coords(ps, v, face)) goto fail;
            ++batch->visible;
        }
    }
    free(ix);
    return true;
fail:
    free(ix);
    return false;
}

#ifdef RS8_METAL
// A single linear wrap sample, an optional independent kill and one
// ALU instruction. The CPU always interprets the full decoded program.
// A projected face and a vertex program share this immutable snapshot.
static bool rs8_ps_direct_dxt5(const RS8PSState *ps)
{
    const RS8PSProgram *p = &ps->program;
    const RS8Stage *t = &ps->map[0].stage;
    const RS8Image *im = &ps->map[0].face[0];
    if (ps->model20 || ps->projection || p->phase14 || (p->addressing != 1 && p->addressing != 2)) return false;
    if (p->count != p->addressing + 1 || ps->cubes || p->samples != 1 ||
        p->inst[0].op != 66 || (p->inst[0].dst & 255) != RS8_PS_T) return false;
    if (p->addressing == 2) {
        unsigned unit = (p->inst[1].dst & 255) - RS8_PS_T;
        if (p->inst[1].op != 65 || unit >= RS8_PS_SAMPLERS) return false;
    }
    return im->format == RS8_DXT5 && im->levels && t->u == 1 && t->v == 1 &&
           t->min == 2 && t->mag == 2 && t->mip == 2;
}

// Keep all faces in issue order, even across fixed and programmable
// draws. Preflight the whole packet before committing any queue entry.
// The aligned program, extra vertex attributes and texels form an
// immutable snapshot for both Metal and recovery on the CPU.
static bool rs8_ps_enqueue(const RS8Target *r, const RS8PSState *ps, const RS8PSBatch *batch)
{
    // For an indexed packet Metal produces the attributes directly.
    unsigned faces = batch ? batch->visible : 0;
    if ((batch && (faces != r->q->count || !faces || faces > RS8_GROUP)) ||
        rs8_active(&r->q->image) ||
        rs8_active(&r->next.image) || rs8_active(&r->third.image)) return false;
    _Static_assert(sizeof(RS8PS20State) + sizeof(RS8PSFace)*RS8_GROUP <= RS8_SNAPSHOT,
                   "a batch of untextured faces must fit");
    unsigned size = rs8_ps_bytes(ps);
    unsigned used = size + sizeof(RS8PSFace) * faces;
    unsigned sizes[RS8_PS20_SAMPLERS][6][RS8_WIDE_LODS];
    unsigned units = ps->model20 ? RS8_PS20_SAMPLERS : ps->program.phase14 ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
    for (unsigned i = 0; i < units; ++i) for (unsigned k = 0; k < 6; ++k) {
        const RS8PSMap *map = rs8_ps_map(ps, i);
        const RS8Image *im = map->face + k;
        for (unsigned j = 0; j < im->levels; ++j) {
            unsigned height = im->height >> j;
            unsigned bytes = rs8_pitch_at(im, j) * rs8_rows(im->format, height ? height : 1);
            if (map->depth) bytes *= rs8_volume_dim(map->depth, j);
            if (bytes > RS8_SNAPSHOT - used) return false;
            sizes[i][k][j] = bytes;
            used += (bytes + 3) & ~3u;
        }
    }
    RS8Queue *a = &rs8_queue;
    if (used > RS8_SNAPSHOT - ((a->used + 15u) & ~15u)) rs8_flush();
    // The ordinary allocator can flush on a size, mode or bin limit.
    // Recompute offsets and consult snapshot indices only after it.
    if (!rs8_enqueue(r, batch ? batch->position : NULL)) return false;
    a->region.features |= RS8_PIXEL_PROGRAM;
    if (ps->model20) a->region.features |= RS8_PIXEL_PROGRAM20;
    a->used = (a->used + 15u) & ~15u;
    a->map.materials[a->materials - 1].program = a->used + 1;
    a->map.materials[a->materials - 1].direct_dxt5 = rs8_ps_direct_dxt5(ps);
    RS8PSState *copy = (RS8PSState *)(a->map.textures + a->used);
    memcpy(copy, ps, size);
    unsigned uv = (unsigned)sizeof(RS8PSFace) * faces;
    if (uv) {
        RS8PSFace *dest = (RS8PSFace *)((uint8_t *)copy + size);
        memcpy(dest, batch->face, uv);
        // Match the normalized vertex order in the queue, preserving
        // the leading vertex, all sampler coordinates and the LOD.
        if (r->q->preserve_winding) for (unsigned i = 0; i < faces; ++i)
            if (rs8_batch[i].edges.remainder & RS8_BACK_FACE) rs8_reverse(NULL, dest[i].v);
    }
    a->used += size + uv;
    for (unsigned i = 0; i < units; ++i) for (unsigned k = 0; k < 6; ++k) {
        RS8PSMap *map = rs8_ps_mutable(copy, i);
        RS8Image *im = map->face + k;
        if (!im->levels) continue;
        // A repeated guest address is a hint, never proof of identity.
        // Compare every used level including padding before sharing.
        unsigned slot = rs8_slot(im);
        // A flat descriptor does not identify the number of slices.
        // Never compare a volume against a single-plane snapshot.
        unsigned at = map->depth ? 0 : a->program_image[slot];
        if (at) {
            const RS8Image *old = (const RS8Image *)(a->map.textures + (at - 1));
            if (rs8_same_image(a, r, sizes[i][k], im, old)) {
                *im = *old;
                continue;
            }
        }
        if (!map->depth) a->program_image[slot] = (unsigned)((uint8_t *)im - a->map.textures) + 1;
        for (unsigned j = 0; j < im->levels; ++j) {
            unsigned bytes = sizes[i][k][j];
            memcpy(a->map.textures + a->used, r->ram + rs8_offset_at(im, j), bytes);
            rs8_assign_offset(im, j, a->used);
            a->used += (bytes + 3) & ~3u;
        }
    }
    return true;
}

static bool rs8_mesh_program(ND2 *, const RS8Target *, const RS8Transform *,
                             const RS8VSBinding *, const RS8PSState *);

// Count accepted guest draws once, independently of clipping, Metal
// submission and CPU recovery. A fixed-function cascade has no code.
static void rs8_ps_count(const RS8PSProgram *p)
{
    ++rs8_stats.draws;
    if (!p->count) return;
    ++rs8_stats.pixel_shaders;
    if (p->phase14 > 1) ++rs8_stats.two_phase;
    if (p->writes_depth) ++rs8_stats.shader_depth;
    if (p->samples == 0x3f) ++rs8_stats.six_samplers;
}
#endif

static unsigned rs8_ps_draw(ND2 *d, RS8Target *r, RS8Packet *q)
{
    RS8PSDraw call;
    RS8PS20State storage;
    RS8PSState *state = &storage.base;
    bool wide = q->op == RS8_PS20_DRAW;
    memset(&storage, 0, wide ? sizeof storage : sizeof(*state));
    RS8PSBatch batch = {.budget = RS8_AREA_LIMIT, .planes = r->planes};
    // The fixed function texture cascade and additive specular stage
    // are bypassed by pixel shaders. Fog, alpha, depth and blending remain.
    q->image = (RS8Image){0};
    bool cascade = q->op == RS8_PS_CASCADE || q->op == RS8_CASCADE6;
    if (!rs8_style_ok(q) || !nd2_request(d, &call, sizeof call) ||
        (q->style.z > 1 && call.vertex.binding.program) ||
        !(wide ? rs8_ps20_open(d, &call.pixel, &storage) : rs8_ps_open(d, &call, state, q->op)))
        return ND2_INVALID;
    if (q->style.z > 1 && state->program.writes_depth) return ND2_INVALID;
    if (r->multiple) r->multiple->mask &= storage.outputs >> 1;
    if (!cascade) q->style.specular = 0;
#ifdef RS8_METAL
    if (!r->chip && !r->planes && !r->counting && !r->multiple &&
        q->primitive != RS8_POINTS && call.vertex.binding.program &&
        rs8_mesh_program(d, r, &call.vertex.triple.env.dual.model.tl, &call.vertex.binding, state)) {
        rs8_ps_count(&state->program);
        if (wide) ++rs8_stats.ps20_draws;
        return ND2_OK;
    }
#endif
    bool ok = q->primitive == RS8_POINTS
                  ? rs8_points(d, q, &batch, state, call.vertex.binding.program != 0, true, true)
                  : rs8_ps_geometry(d, q, &call, state, &batch, NULL);
    if (ok) {
        if (q->primitive != RS8_POINTS && (call.vertex.binding.program || (q->fvf & 14) != 4) &&
            !rs8_limit_viewport(r, &call.vertex.triple.env.dual.model.tl))
            batch.visible = 0;
        q->count = batch.visible;
        bool submitted = false;
#ifdef RS8_METAL
        rs8_ps_count(&state->program);
        if (wide) ++rs8_stats.ps20_draws;
        if (batch.vs20) ++rs8_stats.vs20_draws;
        submitted = rs8_ps_enqueue(r, state, &batch);
        if (!submitted && q->count) {
            rs8_stats.direct += q->count;
            rs8_flush();
        }
#endif
        if (!submitted) for (unsigned j = 0; j < q->count; ++j)
            rs8_raster(r, batch.position + 3*j, state, batch.face + j);
    }
    free(batch.position);
    free(batch.face);
    return ok ? ND2_OK : ND2_INVALID;
}
