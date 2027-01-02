// A programmable fragment draw uses the existing DP2 stream, clipping,
// setup and Z/blend rules. Validate the entire batch before touching any
// pixel. Up to ten sets of homogeneous coordinates live only for this draw.
static bool rs8_ps_images(ND2 *d, RS8PSState *ps, const unsigned *maps, unsigned units, bool cascade)
{
    ND2 request = *d;
    for (unsigned j = 0; j < units; ++j) {
        if (!(ps->program.samples & (1u << j))) continue;
        RS8PSMap *m = rs8_ps_mutable(ps, j);
        const RS8Stage *s = &m->stage;
        unsigned faces = ps->cubes & (1u << j) ? 6 : 1;
        bool tmu = rs8_tmu_active(s->color);
        if (tmu && (ps->model20 || !ps->program.phase14 || cascade || j >= 2 ||
                    faces != 1 || (ps->cubes & rs8_volume_bit(j)) || s->min > 2 ||
                    !rs8_tmu_valid(s->color) || rs8_max_mip(s->u))) return false;
        request.state.address = maps[j];
        if (!rs8_program_map(&request, m, faces, ps->cubes & rs8_volume_bit(j))) return false;
        if (cascade) {
            if (s->color <= 1) return false;
            if (rs8_bump(s->color) && (j + 1 >= ps->program.addressing || !maps[j+1] ||
                                       (j && rs8_bump(rs8_ps_map(ps, j-1)->stage.color)))) return false;
            if (rs8_shadow_format(m->face[0].format)) {
                if (!rs8_layer_state(s) || rs8_bump(s->color)) return false;
            } else if (m->depth) {
                if (!rs8_layer_state(s) || !rs8_matches_image(s->color, m->face[0].format)) return false;
            } else {
                for (unsigned k = 0; k < faces; ++k) if (!rs8_layer_ok(m->face + k, s, nd2_texture_end(d))) return false;
            }
        }
        if (tmu) {
            const RS8Image *im = m->face;
            unsigned edge = im->width > im->height ? im->width : im->height;
            if (!rs8_tmu_layout(s->color, edge, im->levels)) return false;
        }
        if (!cascade && !tmu)
            m->face[0].format = rs8_program_format(m->face[0].format);
        if (ps->model20 && (((RS8PS20State *)ps)->helpers & (1u << j)) && !rs8_ps14_vary(m))
            ((RS8PS20State *)ps)->helpers &= ~(1u << j);
    }
    ps->legacy_steps = rs8_legacy_steps(ps);
    return true;
}

// The guest submits whole constant banks, including unused registers and
// masked components. Keep valid lanes bit-exact. Use the same finite limits
// as RCP for infinities and zero for NaNs on both CPU and Metal.
static inline RS8Vec rs8_ps_constant(RS8Vec v)
{
    if (!rs8_finite(v)) {
        for (unsigned c = 0; c < 4; ++c)
            if (!isfinite(v[c])) v[c] = isnan(v[c]) ? 0.f : copysignf(FLT_MAX, v[c]);
    }
    return v;
}

static bool rs8_ps2x_read(ND2 *request, const RS8PS20Code *code,
                           RS8PS20Info *info, RS8PS20State *state)
{
    RS8PSInstruction *inst = state->inst;
    bool sm3 = code->size == RS8_PS30;
    RS8PS30Header full;
    memcpy(&full, code->code, sizeof full);
    RS8PS2XHeader h;
    memcpy(&h, code->code, sizeof h);
    if (!h.words || h.words > (sm3 ? RS8_PS30_WORDS : RS8_PS2X_WORDS)) return false;
    unsigned words[RS8_PS30_WORDS];
    for (unsigned k = 0; k < h.words; k += RS8_PS2X_PAGE) {
        unsigned page = k / RS8_PS2X_PAGE;
        request->state.address = page < 3 ? h.address[page] : full.more[page - 3];
        unsigned n = h.words - k;
        if (n > RS8_PS2X_PAGE) n = RS8_PS2X_PAGE;
        if (!nd2_request(request, words + k, 4*n)) return false;
    }
    if (sm3) {
        state->post = full.post;
        request->state.address = full.high;
        if (!nd2_request(request, state->high, sizeof state->high)) return false;
        for (unsigned i = 0; i < RS8_PS30_EXTRA; ++i)
            state->high[i] = rs8_ps_constant(state->high[i]);
        return rs8_ps_parse_mode(info, inst, words, h.words, 3, &full.base.constants, &full.loop);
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
        code.size == RS8_PS2F_BLOCK || code.size == RS8_PS2D_BLOCK || code.size == RS8_PS30) {
        if (!rs8_ps2x_read(&request, &code, &info, state)) return false;
    } else if (!rs8_ps20_decode(&info, state->inst, &code)) return false;
    if ((rs8_sampler_mask(info.samples) & p->cubes) != info.cubes) return false;
    RS8PSState *ps = &state->base;
    ps->model20 = code.size == RS8_PS30 ? 2 : 1;
    state->input = info.input;
    memcpy(state->centroid, info.input.centroid, sizeof state->centroid);
    ps->program.count = info.count;
    ps->program.coords = info.coords;
    ps->program.samples = info.samples;
    ps->program.writes_depth = info.writes_depth;
    ps->cubes = info.cubes;
    state->helpers = info.dependent;
    state->outputs = info.outputs;
    for (unsigned j = 0; j < RS8_PS20_CONSTANTS; ++j)
        state->constants[j] = rs8_ps_constant(rs8_vector(code.constants[j], 16, 0));
    memcpy(ps->transform, code.transform, sizeof ps->transform);
    memcpy(ps->texture, code.texture, sizeof ps->texture);
    memcpy(state->transform, code.transform + 2, sizeof state->transform);
    memcpy(state->texture, code.texture + 2, sizeof state->texture);
    for (unsigned i = 0; i < RS8_PS20_SAMPLERS; ++i)
        rs8_ps_mutable(ps, i)->stage = code.stages[i];
    return rs8_ps_images(d, ps, code.maps, RS8_PS20_SAMPLERS, false);
}
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The private operation is generated here, never accepted as a D3D
// opcode. It replaces the terminal MOV, leaving address instructions,
// sampler selection and derivatives on the ordinary ps_1_4 path.
static inline int rs8_h5_open(RS8PSProgram *program, const RS8PS14Code *code,
                              unsigned factor, const RS8PSBinding *binding)
{
    RS8H5State state;
    if (binding->cubes != RS8_PS_H5 || program->phase14 != 1 ||
        program->address14 > 2 || program->count != program->address14 + 1 ||
        !rs8_h5_matches(code->code, code->size, program->samples) ||
        !rs8_h5_decode(&state, factor, binding->constants)) return 0;
    for (unsigned j = 0; j < 3; ++j) {
        RS8PSInstruction *inst = program->inst + program->address14 + j;
        *inst = (RS8PSInstruction){RS8_H5_OP, state.key[j],
                                   {state.stage[j][0], state.stage[j][1], state.stage[j][2]}};
    }
    program->count = program->address14 + 3;
    return 1;
}

static bool rs8_ps_open(ND2 *d, const RS8PSDraw *call, RS8PS20State *storage, unsigned op)
{
    RS8PSState *ps = &storage->base;
    bool eight = op == RS8_CASCADE8;
    bool cascade = op == RS8_PS_CASCADE || op == RS8_CASCADE6 || eight;
    bool extended = op == RS8_PS14_DRAW || op == RS8_CASCADE6 || eight;
    const RS8PSBinding *p = &call->pixel;
    const RS8Triple *t = &call->vertex.triple;
    const RS8Dual *dual = &t->env.dual;
    RS8PS14Code full;
    RS8Cascade8 fixed;
    const RS8PSUpper *high = eight ? fixed.pair : &full.upper;
    const unsigned *matrix[RS8_PS20_COORDS] = {t->env.bump, t->middle_bump, p->bump2, p->bump3};
    unsigned maps[RS8_PS20_COORDS] = {p->maps[0], p->maps[1], p->maps[2], p->maps[3]};
    unsigned units = eight ? RS8_PS20_COORDS : extended ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
    ND2 request = *d;
    bool project = (p->cubes & RS8_PS_PROJECTED) != 0;
    bool h5 = op == RS8_PS14_DRAW && p->cubes == RS8_PS_H5;
    unsigned range = cascade ? 0u : RS8_PS_RANGE_255;
    if ((project && op == RS8_PS14_DRAW) ||
        (!h5 && (p->cubes & ~(range | RS8_PS_PROJECTED | rs8_sampler_mask((1u << units) - 1))))) return false;
    request.state.address = p->program;
    if (extended) {
        if (cascade) {
            if (eight) {
                if (!nd2_request(&request, &fixed, sizeof fixed)) return false;
                ps->model20 = RS8_FIXED_WIDE;
            } else if (!nd2_request(&request, &full.upper, sizeof full.upper)) return false;
            ps->program.phase14 = 1;
        } else if (!nd2_request(&request, &full, sizeof full) || !rs8_ps14_decode(&ps->program, &full) ||
                   (h5 && !rs8_h5_open(&ps->program, &full, dual->model.packet.style.factor, p)))
            return false;
        for (unsigned j = 4; j < units; ++j) {
            unsigned i = j & 1u;
            const RS8PSUpper *pair = high + (j-4)/2;
            maps[j] = pair->maps[i];
            matrix[j] = pair->bump[i];
            unsigned *transform = j < 6 ? ps->transform : storage->transform;
            unsigned *texture = j < 6 ? ps->texture[i] : storage->texture[i];
            transform[i] = pair->extra[i].transform;
            memcpy(texture, pair->extra[i].texture, sizeof ps->texture[i]);
        }
    }
    if (cascade) {
        if (!call->vertex.binding.layers || call->vertex.binding.layers > units ||
            (extended && call->vertex.binding.layers <= units - 2)) return false;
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
            // ps_1_x has a smaller constant range, including in the
            // extended arithmetic mode. Sanitize before clamping.
            RS8Vec v = rs8_ps_constant(rs8_vector(p->constants[j], 16, 0));
            ps->constants[j] = __builtin_elementwise_max((RS8Vec)(-1.f), __builtin_elementwise_min(v, (RS8Vec)1.f));
        }
    }
    ps->cubes = p->cubes & (range | rs8_sampler_mask(ps->program.samples));
    ps->projection = 0;
    if (project) {
        const unsigned flags[] = {dual->model.tl.transform, dual->second.transform, t->third.transform,
                                  p->fourth.transform, ps->transform[0], ps->transform[1],
                                  eight ? storage->transform[0] : 0, eight ? storage->transform[1] : 0};
        for (unsigned j = 0; j < units; ++j) {
            if (!(ps->program.coords & (1u << j)) || !(flags[j] & 0x100u)) continue;
            unsigned count = flags[j] ^ 0x100u;
            if (count < 2 || count > 4) return false;
            ps->projection |= count << (3*j);
        }
    }
    for (unsigned j = 0; j < units; ++j) {
        RS8PSMap *m = rs8_ps_mutable(ps, j);
        m->stage = j >= 4 ? high[(j-4)/2].extra[j&1].layer.stage :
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
                if (!rs8_layer_ok(m->face, &m->stage, nd2_texture_end(d))) return false;
            }
            continue;
        }
    }
    return rs8_ps_images(d, ps, maps, units, cascade);
}

// DP2 may contain software-transformed XYZRHW data even with a pixel
// shader. Derive each set's own width from FVF, including 3D directions.
static bool rs8_screen_layout(RS8Context *ctx, const RS8Packet *q, unsigned mask,
                              const unsigned coord_set[RS8_PS20_COORDS], bool fixed)
{
    unsigned sets = (q->fvf >> 8) & 15;
    unsigned offset[9];
    if (!rs8_screen_offsets(q, offset)) return false;
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) {
        if (!(mask & (1u << j))) continue;
        unsigned coord = rs8_coord_index(coord_set[j]);
        if (!rs8_stream_coord(ctx, j, coord, sets, offset, fixed)) return false;
    }
    return true;
}

static bool rs8_ps_layout(RS8Context *ctx, const RS8PSState *ps, const RS8Packet *q)
{
    if (q->fvf == RS8_PS30_SCREEN) {
        if (ps->model20 != 2 || q->stride < 16 || q->stride > RS8_MAX_STRIDE) return false;
        const RS8PS20State *s = (const RS8PS20State *)ps;
        for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
            for (unsigned j = 0; j < 4; ++j) {
                unsigned field = s->post.field[i][j];
                if (!field && !s->input.semantic[i][j]) continue;
                unsigned offset = field >> 8, size = rs8_vs_width9((field & 255u) - 1);
                if (!size || offset < 16 || (offset & 3) || offset + size > q->stride ||
                    !s->input.semantic[i][j]) return false;
            }
        }
        return true;
    }
    unsigned set[RS8_PS20_COORDS] = {0};
    if (ps->model20 == 2) {
        // Software VP can carry COLOR0/1 and up to eight texture sets
        // through the legacy, transformed FVF interface.
        const RS8PS30Signature *s = &((const RS8PS20State *)ps)->input;
        unsigned mask = 0;
        for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i)
            for (unsigned j = 0; j < 4; ++j) {
                unsigned id = s->semantic[i][j];
                if (!id || id == RS8_SEM_COLOR || id == RS8_SEM_COLOR + 16) continue;
                unsigned which = (id - 1) >> 4;
                if ((id & 15) != RS8_SEM_TEX || which >= RS8_PS20_COORDS) return false;
                mask |= 1u << which;
                set[which] = which;
            }
        return rs8_screen_layout(ctx, q, mask, set, false);
    }
    for (unsigned i = 0; i < (ps->model20 ? RS8_PS20_COORDS : RS8_PS14_SAMPLERS); ++i)
        set[i] = rs8_ps_map(ps, i)->stage.coord;
    return rs8_screen_layout(ctx, q, ps->program.coords, set, rs8_fixed_inputs(ps));
}

static bool rs8_ps_screen(const RS8Context *ctx, const RS8Packet *q, const uint8_t *src,
                          const RS8PSState *ps,
                          RS8Vertex *v, RS8PSUV *uv, bool *discard)
{
    *v = (RS8Vertex){.diffuse = 0xffffffffu, .secondary = 0xff000000u};
    if (!rs8_screen_position(v, src, discard, q->primitive == RS8_POINTS)) return false;
    if (*discard) return true;
    if (q->fvf == RS8_PS30_SCREEN) {
        // All selected reads were checked against stride in rs8_ps_layout.
        if (!ps || ps->model20 != 2) return false;
        const RS8PS20State *s = (const RS8PS20State *)ps;
        for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
            RS8Vec t = {0,0,0,1}, value = {0};
            unsigned last = 0;
            for (unsigned j = 0; j < 4; ++j) {
                unsigned field = s->post.field[i][j];
                if (!field) continue;
                if (field != last) value = rs8_vs_element(src + (field >> 8), (field & 255u) - 1);
                last = field;
                t[j] = value[j];
            }
            uv->t[i] = t;
        }
        return true;
    }
    const uint8_t *attr = src + 16 + 4 * !!(q->fvf & 32);
    bool full = ps && ps->model20 == 2;
    RS8Color diffuse = {1,1,1,1}, specular = {0,0,0,1};
    if (q->fvf & 64)
        attr = rs8_screen_color(attr, q->fvf & RS8_FVF_DIFFUSE4, &v->diffuse, full ? &diffuse : NULL);
    if (q->fvf & 128)
        attr = rs8_screen_color(attr, q->fvf & RS8_FVF_SPECULAR4, &v->secondary, full ? &specular : NULL);
    if ((q->style.fog & RS8_FOG_FBI) && !rs8_fog_plane(v, src)) return false;
    if (q->fvf & RS8_FVF_FOG) {
        memcpy(&v->fog, attr, 4);
        if (!isfinite(v->fog)) return false;
        if (q->style.fog != RS8_FOG_FACTOR) v->far_z = 0.f;
    }
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j)
        uv->t[j] = rs8_vector(src + ctx->tex_offset[j], ctx->tex_size[j], 1.f);
    uv->t[8] = uv->t[9] = (RS8Vec)0;
    if (ps && ps->model20 == 2) {
        const RS8PS30Signature *s = &((const RS8PS20State *)ps)->input;
        RS8PSUV sets = *uv;
        for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i) {
            RS8Vec t = {0,0,0,1};
            for (unsigned j = 0; j < 4; ++j) {
                unsigned id = s->semantic[i][j];
                if (id == RS8_SEM_COLOR) t[j] = diffuse[j];
                else if (id == RS8_SEM_COLOR + 16) t[j] = specular[j];
                else if (id && id < 128 && (id & 15) == RS8_SEM_TEX) t[j] = sets.t[id >> 4][j];
            }
            uv->t[i] = t;
        }
    }
    return true;
}

// ps_1_1 through ps_1_3 can read a dependent texture using a single
// level, including a reflection cube. Use a common policy for all
// stages. Short fixed cascades can also project each UV before the
// footprint is measured. Dependent reads with multiple levels still
// need derivatives of the perturbed coordinates.
static void rs8_ps_sampling(const RS8Target *r, RS8PSState *ps)
{
    const RS8Packet *q = r->q;
    bool fixed = q->op == RS8_PS_CASCADE && !ps->program.count && !ps->cubes;
    bool shader = q->op == RS8_PS_DRAW && ps->program.count && !ps->projection;
    if (!rs8_legacy_profile || (!rs8_legacy_mips && !rs8_legacy_filter) || (!fixed && !shader) ||
        r->chip || r->sprite || q->primitive == RS8_POINTS || rs8_is_line(q->primitive) ||
        rs8_polygon_fill(q->primitive) || q->style.cull == RS8_SMOOTH_CULL ||
        ps->model20 || ps->program.phase14 || ps->legacy_steps ||
        ps->program.writes_depth) return;
    bool linear = false, mip = false;
    for (unsigned j = 0; j < RS8_PS_SAMPLERS; ++j) {
        if (!(ps->program.samples & (1u << j))) continue;
        const RS8PSMap *map = ps->map + j;
        const RS8Stage *s = &map->stage;
        if (fixed && rs8_bump(s->color)) return;
        if (map->depth || s->min != s->mag || s->min > 2 || (s->v & RS8_GLIDE_MIP_BITS)) return;
        if (s->min == 2) linear = true;
        if (map->face->levels > 1 && (s->mip & 3) > 1) {
            if ((s->mip & 3) != 2 || (ps->cubes & (1u << j))) return;
            mip = true;
        }
    }
    unsigned sampling = mip && rs8_legacy_mips ? q->width | (q->height << 16) : 0;
    _Static_assert(ND2_GPU_LARGE_EDGE < 16384, "target extent leaves two bits for sampling");
    if (sampling && fixed) sampling |= RS8_FIXED_LOD;
    if (linear && rs8_legacy_filter) sampling |= RS8_FILTER_5;
    for (unsigned j = 0; j < RS8_PS_SAMPLERS; ++j) ps->map[j].sampling = sampling;
}

static bool rs8_ps_coords_for(const RS8PSState *ps, const RS8Vertex *v, RS8PSFace *face, bool smooth)
{
    RS8Vertex tri[3];
    memcpy(tri, v, sizeof tri);
    for (unsigned i = 0; i < 3; ++i)
        if (!(v[i].rw > 1.e-18f && v[i].rw <= 1.e18f)) return false;
    float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
    face->lod = (RS8Color)0.f;
    if (ps->model20 == 2) face->lod.w = area < 0.f ? -1.f : 1.f;
    unsigned sets = ps->model20 == 2 ? RS8_PS30_INPUTS : RS8_PS20_COORDS;
    for (unsigned j = 0; j < sets; ++j) {
        for (unsigned k = 0; k < 3; ++k) {
            RS8Vec t = face->v[k].t[j];
            if (!rs8_uv_range(t)) return false;
            tri[k].u = t.x;
            tri[k].v = t.y;
        }
        if (j < 4 && area && !ps->model20 && !ps->program.phase14 && (ps->program.samples & (1u << j))) {
            RS8Basis basis = rs8_basis(v, 1.f / area, smooth);
            if ((ps->map[j].depth || rs8_mip_extent(ps->map[j].sampling)) &&
                v[0].rw == v[1].rw && v[1].rw == v[2].rw) {
                // Anisotropic volumes need both the LOD and the UVW stride at the fragment.
                RS8Color gradient;
                if (ps->map[j].stage.min <= 3)
                    face->lod[j] = rs8_ps_lod(ps->map+j, rs8_affine_step(basis),
                                              face->v[0].t[j], face->v[1].t[j], face->v[2].t[j], &gradient);
            } else face->lod[j] = rs8_lod(ps->map[j].face, tri, basis, 0, 0);
        }
    }
    return true;
}

static bool rs8_ps_coords(const RS8PSState *ps, const RS8Vertex *v, RS8PSFace *face)
{
    return rs8_ps_coords_for(ps, v, face, false);
}

typedef struct {
    RS8Vertex *position;
    RS8PSFace *face;
    RS8ClipBatch colors;
    unsigned visible, capacity, budget;
    // Only wireframe draws with a slope-scale bias need boundaries.
    struct RS8FillRun { unsigned end, bias; } *runs;
    unsigned run_count, run_capacity;
    float slope, constant;
    uint8_t *skip_last;
    bool vs20, sprite;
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

// Match transformed fixed-function input for independent texture
// coordinates. Only retry a rejected face. Never edit the vertex
// stream or apply this rule to a shader result, a projected divisor
// or SM3's packed input registers (which can also carry colours).
static bool rs8_screen_ps_axes(const RS8PSState *ps, RS8PSFace *face)
{
    if (!rs8_fixed_inputs(ps) || (ps->model20 && ps->model20 != RS8_FIXED_WIDE) || ps->projection)
        return false;
    bool changed = false;
    for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) {
        RS8Vec a = face->v[0].t[j], b = face->v[1].t[j], c = face->v[2].t[j];
        for (unsigned i = 0; i < 3; ++i) {
            if (fabsf(a[i]) > 0x1p27f || fabsf(b[i]) > 0x1p27f || fabsf(c[i]) > 0x1p27f)
                return false;
            if (isnan(a[i]) || isnan(b[i]) || isnan(c[i])) {
                for (unsigned k = 0; k < 3; ++k) face->v[k].t[j][i] = 0.f;
                changed = true;
            }
        }
    }
    return changed;
}

static bool rs8_ps_geometry(ND2 *d, RS8Packet *q, const RS8PSDraw *call,
                            const RS8PSState *ps, RS8PSBatch *batch, const RS8PSReplay *saved)
{
    const RS8VSDraw *state = &call->vertex;
    const RS8Dual *dual = &state->triple.env.dual;
    unsigned size = 0;
    if (!saved && !rs8_input(d, q, q->stride, &size)) return false;
    RS8Context ctx = {.planes = batch->planes};
    RS8Skin skin;
    skin.palette = NULL;
    uint8_t *ix = NULL;
    RS8VS vs;
    RS8VS20 vs20;
    bool program = state->binding.program != 0, screen = !program && (q->fvf & 14) == 4;
    if (screen && ctx.planes) return false;
    if (program) {
        if (!rs8_viewport(&ctx, &dual->model.tl, q) ||
            (!saved && !rs8_vs_open(d, &state->binding, q->stride, &vs, &vs20))) return false;
        ctx.program = saved ? saved->program : &vs;
        batch->vs20 = !saved && vs.extended;
        if (ps->model20 == 2 && (!batch->vs20 ||
            !rs8_vs30_link(&vs20, &((const RS8PS20State *)ps)->input))) return false;
        ctx.sampled = ps->program.coords;
    } else if (screen) {
        if (!rs8_ps_layout(&ctx, ps, q)) return false;
    } else if (ps->model20 == 2 || !rs8_skin_open(saved ? NULL : d, &ctx, &skin, q) ||
               !rs8_camera_stages(&ctx, &dual->model.tl, q, &dual->second,
                                  &state->triple.third, &call->pixel.fourth, ps->program.coords, ps)) goto fail;
    uint64_t wrap = rs8_wrap_inputs(ps);
    if (!rs8_ps_grow(batch, q->count)) goto fail;
    RS8Reader reader = {.d = d};
    ix = size ? malloc(size) : NULL;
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
        RS8Clip first;
        bool discard = false;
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
                    if (!rs8_ps_screen(&ctx, q, src, ps, poly + k, uv[0] + k, &discard)) goto fail;
                    continue;
                }
                RS8Clip *p = cache + slot;
                attrs[slot] = (RS8PSUV){0};
                if (program) {
                    if (!rs8_vs_attributes(ctx.program, src, p, q->style.fog, attrs + slot)) goto fail;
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
        if (discard) continue;
        if (wrap) rs8_wrap_attributes(wrap, uv[0], 3);
        if (!screen) {
            if (reject || (mask & RS8_CLIP_NONFINITE)) continue;
            mask = rs8_prepare_clip(&ctx, clip[0], mask, rs8_four_bit_grid);
            first = clip[0][0];
            if (mask && q->style.shade == 1) rs8_vertex_colors(&first, 1);
            if (mask) count = rs8_clip_polygon(clip, uv, mask, &shape, &ctx);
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
            if (!mask && !screen) rs8_legacy_positions(&ctx, clip[0], v);
            if (!rs8_order_corners(q, v, &batch->budget, &keep, face->v, index,
                                   rs8_four_bit_grid && !mask)) goto fail;
            if (!keep) continue;
            if (!rs8_ps_coords(ps, v, face)) {
                if (!screen || !d || !d->gpu || !rs8_screen_ps_axes(ps, face) ||
                    !rs8_ps_coords(ps, v, face)) goto fail;
            }
            if (mask && !shape.uniform &&
                !rs8_save_colors(&batch->colors, batch->visible, &q->style, &first,
                                  clip[shape.side], index)) goto fail;
            ++batch->visible;
        }
    }
    free(ix);
    if (skin.palette) free(skin.palette);
    return true;
fail:
    free(skin.palette);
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
    if (p->count != p->addressing + 1 || (ps->cubes & ~RS8_PS_RANGE_255) || p->samples != 1 ||
        p->inst[0].op != 66 || (p->inst[0].dst & 255) != RS8_PS_T) return false;
    if (p->addressing == 2) {
        unsigned unit = (p->inst[1].dst & 255) - RS8_PS_T;
        if (p->inst[1].op != 65 || unit >= RS8_PS_SAMPLERS) return false;
    }
    return im->format == RS8_DXT5 && im->levels && t->u == 1 && t->v == 1 &&
           t->min == 2 && t->mag == 2 && t->mip == 2;
}

static unsigned rs8_ps_dxt5_path(const RS8PSState *ps, bool indexed)
{
    if (!rs8_ps_direct_dxt5(ps)) return 0;
    // The vertex cache only carries XY. TEXKILL can inspect a third
    // component or another register, so leave it on the full VS path.
    const RS8PSProgram *p = &ps->program;
    if (indexed && p->addressing == 1 && p->coords == 1 && !ps->map[0].depth) return RS8_DXT5_XY;
    return RS8_DXT5_DIRECT;
}

// Plane offsets refer to the projected face order, before the
// allocator normalizes winding. Check all indices before enqueueing.
static bool rs8_planes_ok(const RS8ClipBatch *colors, unsigned faces)
{
    unsigned planes = colors->used;
    if (planes > faces || (planes && !colors->data)) return false;
    for (unsigned i = 0; i < planes; ++i) {
        unsigned face = colors->data[i].face;
        if (face >= faces || (i && face <= colors->data[i-1].face)) return false;
    }
    return true;
}

static void rs8_copy_planes(RS8Queue *a, const RS8Material *m, const RS8ClipBatch *colors)
{
    // Match the normalized face order on both Metal and CPU replay.
    for (unsigned i = 0; i < colors->used; ++i) {
        const RS8ClipColors *src = colors->data + i;
        RS8ClipColors *dst = (RS8ClipColors *)(a->map.textures + a->used);
        RS8Face *f = a->map.faces + m->first + src->face;
        f->colors = a->used;
        *dst = *src;
        if (f->edges.remainder & RS8_BACK_FACE) {
            dst->diffuse[1] = src->diffuse[2];
            dst->diffuse[2] = src->diffuse[1];
            dst->secondary[1] = src->secondary[2];
            dst->secondary[2] = src->secondary[1];
        }
        a->used += sizeof *dst;
    }
}

// The third-stage LOD slot can hold the same sparse offset as for
// programs. With three texture maps the existing ordered split handles
// the clipped spans instead. Offset zero is reserved for packed colours.
static bool rs8_fixed_planes(RS8Target *r, const RS8PSBatch *batch)
{
    unsigned faces = batch->visible;
    if (r->third.image.levels || faces > RS8_GROUP || faces != r->q->count ||
        !rs8_planes_ok(&batch->colors, faces)) return false;
    unsigned reserve = 16 + batch->colors.used * sizeof(RS8ClipColors);
    if (!rs8_enqueue_reserved(r, batch->position, reserve)) return false;
    RS8Queue *a = &rs8_queue;
    a->used = a->used ? (a->used + 15u) & ~15u : 16;
    rs8_copy_planes(a, a->map.materials + a->materials - 1, &batch->colors);
    return true;
}

// Keep all faces in issue order, even across fixed and programmable
// draws. Preflight the whole packet before committing any queue entry.
// The aligned program, extra vertex attributes and texels form an
// immutable snapshot for both Metal and recovery on the CPU.
static bool rs8_ps_enqueue(RS8Target *r, const RS8PSState *ps, const RS8PSBatch *batch)
{
    bool wide = ps->model20 && ps->model20 != RS8_FIXED_WIDE;
    if (wide ? rs8_metal_specializing() : rs8_metal_pixel_pending()) return false;
    // For an indexed packet Metal produces the attributes directly.
    unsigned faces = batch ? batch->visible : 0;
    if ((batch && (faces != r->q->count || !faces || faces > RS8_GROUP)) ||
        rs8_active(&r->q->image) ||
        rs8_active(&r->next.image) || rs8_active(&r->third.image)) return false;
    unsigned planes = batch ? batch->colors.used : 0;
    if (planes && !rs8_planes_ok(&batch->colors, faces)) return false;
    _Static_assert(sizeof(RS8PS20State) + (sizeof(RS8PSFace)+sizeof(RS8ClipColors))*RS8_GROUP <= RS8_SNAPSHOT,
                   "a batch of untextured faces must fit");
    _Static_assert(__builtin_offsetof(RS8ClipColors, secondary) == 48 && sizeof(RS8ClipColors) % 16 == 0,
                   "Metal reads six aligned float4s");
    unsigned size = rs8_ps_bytes(ps);
    unsigned used = size + sizeof(RS8PSFace)*faces + sizeof(RS8ClipColors)*planes;
    unsigned sizes[RS8_PS20_SAMPLERS][6][RS8_WIDE_LODS];
    unsigned units = ps->model20 == RS8_FIXED_WIDE ? RS8_PS20_COORDS : ps->model20 ? RS8_PS20_SAMPLERS :
                     ps->program.phase14 ? RS8_PS14_SAMPLERS : RS8_PS_SAMPLERS;
    for (unsigned i = 0; i < units; ++i) for (unsigned k = 0; k < 6; ++k) {
        const RS8PSMap *map = rs8_ps_map(ps, i);
        const RS8Image *im = map->face + k;
        for (unsigned j = 0; j < im->levels; ++j) {
            unsigned bytes = rs8_level_bytes(im, j);
            if (map->depth) bytes *= rs8_volume_dim(map->depth, j);
            if (bytes > RS8_SNAPSHOT - used) return false;
            sizes[i][k][j] = bytes;
            used += (bytes + 3) & ~3u;
        }
    }
    RS8Queue *a = &rs8_queue;
    if (used > RS8_SNAPSHOT - ((a->used + 15u) & ~15u)) rs8_flush_draw(r);
    // The ordinary allocator can flush on a size, mode or bin limit.
    // Recompute offsets and consult snapshot indices only after it.
    if (!rs8_enqueue(r, batch ? batch->position : NULL)) return false;
    a->region.features |= RS8_PIXEL_PROGRAM;
    if (wide) a->region.features |= RS8_PIXEL_PROGRAM20;
    a->used = (a->used + 15u) & ~15u;
    RS8Material *m = a->map.materials + (a->materials - 1);
    m->program = a->used + 1;
    m->direct_dxt5 = rs8_ps_dxt5_path(ps, !batch);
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
    if (planes) rs8_copy_planes(a, m, &batch->colors);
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

// All input has been validated before the first submission, including
// indices at the tail of the last primitive. If depth slope is enabled,
// use the post-clip triangle plane for the entire run of line faces.
static void rs8_submit_expanded(RS8Target *r, RS8Packet *q, const RS8PSState *ps, RS8PSBatch *batch)
{
#ifdef RS8_METAL
    // Try the complete ordered draw first. Keep the original split
    // fallback if it cannot fit or any face needs the CPU.
    if (batch->visible && batch->colors.used && !batch->runs &&
        !batch->skip_last && !r->counting && !r->multiple && !r->chip && !r->aa) {
        q->count = batch->visible;
        if (ps ? rs8_ps_enqueue(r, ps, batch) : rs8_fixed_planes(r, batch)) return;
    }
#endif
    r->sprite = batch->sprite;
    const uint16_t *origins = r->origins;
    RS8Output9 output = r->output;
    unsigned first = 0, run = 0, next = 0;
    while (first < batch->visible) {
        RS8PSBatch part = *batch;
        unsigned end = batch->visible;
        if (batch->runs) {
            end = batch->runs[run].end;
            r->output.slope = 0;
            r->output.bias = batch->runs[run++].bias;
        }
        // These subranges carry no color planes. Replay the exceptional
        // faces from the original batch in their original order.
        part.colors.used = 0;
        const RS8ClipBatch *colors = &batch->colors;
        // Clipped colours on a counted or multi-target draw must stay
        // together. Wireframe slope runs can still split on capacity.
        bool precise = colors->used && (r->counting || r->multiple);
        if (!precise && next < colors->used) {
            precise = colors->data[next].face == first;
            if (precise) {
                end = first + 1;
                while (end - first < colors->used - next &&
                       colors->data[next + end - first].face == end) ++end;
            } else end = colors->data[next].face;
        }
        part.position += 3*first;
        if (origins) r->origins = origins + first;
        if (ps) part.face += first;
        if (part.skip_last) part.skip_last += first;
        r->skip_last = part.skip_last;
        q->count = part.visible = end - first;
#ifdef RS8_METAL
        if (!precise && (ps ? rs8_ps_enqueue(r, ps, &part) : rs8_enqueue(r, part.position))) {
            first = end;
            continue;
        }
        rs8_stats.direct += part.visible;
        rs8_flush_draw(r);
#endif
        for (unsigned j = 0; j < part.visible; ++j) {
            r->colors = rs8_face_colors(colors, &next, first + j);
            if (part.skip_last) r->skip_last = part.skip_last + j;
            if (origins) r->origins = origins + first + j;
            rs8_raster(r, part.position + 3*j, ps, ps ? part.face + j : NULL);
        }
        r->colors = NULL;
        first = end;
    }
    r->skip_last = NULL;
    r->origins = origins;
    r->output = output;
    q->count = batch->visible;
}

static unsigned rs8_ps_draw(ND2 *d, RS8Target *r, RS8Packet *q)
{
    RS8PSDraw call;
    RS8PS20State storage;
    RS8PSState *state = &storage.base;
    bool wide = q->op == RS8_PS20_DRAW;
    memset(&storage, 0, wide ? sizeof storage : q->op == RS8_CASCADE8 ?
           __builtin_offsetof(RS8PS20State, inst) : sizeof(*state));
    unsigned fill = rs8_polygon_fill(q->primitive);
    RS8PSBatch batch = {.budget = RS8_AREA_LIMIT, .planes = r->planes,
        .slope = fill == RS8_FILL_WIRE ? rs8_float(r->output.slope) : 0.f,
        .constant = rs8_float(r->output.bias)};
    // The fixed function texture cascade and additive specular stage
    // are bypassed by pixel shaders. Fog, alpha, depth and blending remain.
    q->image = (RS8Image){0};
    bool cascade = q->op == RS8_PS_CASCADE || q->op == RS8_CASCADE6 || q->op == RS8_CASCADE8;
    if (!rs8_style_ok(q, nd2_texture_end(d)) || !nd2_request(d, &call, sizeof call) ||
        (q->style.z > 1 && call.vertex.binding.program) ||
        !(wide ? rs8_ps20_open(d, &call.pixel, &storage) : rs8_ps_open(d, &call, &storage, q->op)))
        return ND2_INVALID;
    if (q->style.z > 1 && state->program.writes_depth) return ND2_INVALID;
    rs8_ps_sampling(r, state);
    if (state->model20 == 2) q->preserve_winding |= 1;
    if (wide && r->multiple) r->multiple->mask &= storage.outputs >> 1;
    if (!cascade) q->style.specular = 0;
#ifdef RS8_METAL
    if (!r->chip && !r->planes && !r->counting && !r->multiple &&
        state->model20 != 2 && state->model20 != RS8_FIXED_WIDE &&
        !(wide && r->aa && !(r->aa & RS8_AA_CENTER)) &&
        !fill && q->primitive != RS8_POINTS && !rs8_is_line(q->primitive) && call.vertex.binding.program &&
        rs8_mesh_program(d, r, &call.vertex.triple.env.dual.model.tl, &call.vertex.binding, state)) {
        rs8_ps_count(&state->program);
        if (wide) ++rs8_stats.ps20_draws;
        return ND2_OK;
    }
#endif
    bool ok = fill || q->primitive == RS8_POINTS || rs8_is_line(q->primitive)
                  ? rs8_points(d, q, &batch, state, call.vertex.binding.program != 0, true, true)
                  : rs8_ps_geometry(d, q, &call, state, &batch, NULL);
    if (ok) {
        if (q->primitive != RS8_POINTS && (call.vertex.binding.program || (q->fvf & 14) != 4) &&
            !rs8_limit_viewport(r, &call.vertex.triple.env.dual.model.tl))
            batch.visible = 0;
#ifdef RS8_METAL
        rs8_ps_count(&state->program);
        if (wide) ++rs8_stats.ps20_draws;
        if (batch.vs20) ++rs8_stats.vs20_draws;
#endif
        rs8_submit_expanded(r, q, state, &batch);
    }
    free(batch.colors.data);
    free(batch.runs);
    free(batch.position);
    free(batch.face);
    return ok ? ND2_OK : ND2_INVALID;
}
