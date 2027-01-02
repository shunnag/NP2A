// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Fixed-function transform and lighting in camera space. A model draw
// supplies its entire state. No cached guest mappings or hidden transform
// registers survive the synchronous call or need a save-state extension.
#pragma once
#include "light_power8.h"
typedef RS8Color RS8Vec;
typedef struct RS8VS RS8VS;
typedef struct { RS8Vec row[4]; } RS8Matrix;
typedef struct {
    RS8Matrix world[RS8_WORLD_COUNT], camera[RS8_WORLD_COUNT], normal[RS8_WORLD_COUNT];
    bool valid[RS8_WORLD_COUNT];
} RS8Palette;
typedef struct {
    unsigned fields, count, index_format;
    RS8Palette *palette;
    RS8Matrix camera[3], normal[3], world[3];
} RS8Skin;
typedef struct {
    unsigned kind;
    RS8Vec diffuse, specular, ambient, position, direction;
    float range, falloff, a0, a1, a2, inner, outer;
} RS8Lamp;
typedef struct {
    const RS8Transform *t;
    const RS8Packet *q;
    RS8Matrix camera, projection, normal, texture[RS8_PS20_COORDS];
    RS8Vec diffuse, ambient, specular, emissive, global;
    RS8Lamp lights[RS8_LIGHTS];
    float power, fog_start, fog_end, density, z0, z1;
    unsigned tex_offset[RS8_PS20_COORDS], tex_size[RS8_PS20_COORDS];
    unsigned generate[RS8_PS20_COORDS], transform[RS8_PS20_COORDS], layers, sampled;
    uint64_t wrap;
    bool lit, normal_needed;
    unsigned char folded;
    const RS8VS *program;
    RS8Skin *skin;
    const RS8Planes9 *planes;
} RS8Context;
typedef struct {
    RS8Vec p, diffuse, secondary;
    RS8Vec uv;
    RS8UV uv2;
    unsigned outside;
    float fog;
    // User clip planes have no indexed Metal path. In their absence
    // a generated corner can reuse this slot for its coverage position.
    // A legacy vertex keeps the viewport spans here until clipping.
    union { RS8Vec against, spans, coverage; };
} RS8Clip;

static RS8Vec rs8_vector(const void *p, unsigned bytes, float w)
{
    RS8Vec v = {0, 0, 0, w};
    memcpy(&v, p, bytes);
    return v;
}

static bool rs8_finite(RS8Vec v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z) && isfinite(v.w);
}

static inline RS8Vec rs8_mul(RS8Vec v, const RS8Matrix *m)
{
    // Match the separate products and sums in Metal meshMap. Even
    // one ULP can move a corner across a subpixel rounding boundary.
#pragma clang fp contract(off)
    return v.x * m->row[0] + v.y * m->row[1] + v.z * m->row[2] + v.w * m->row[3];
}

// Compose world and view once, before sending the same camera matrix
// to the CPU rasterizer and Metal. A large world translation can erase
// a much smaller term before the camera offset cancels it. Each product
// of two binary32 inputs fits in binary64. Keep the sum there as well.
static inline RS8Vec rs8_view_row(RS8Vec v, const RS8Matrix *view)
{
    typedef double Wide __attribute__((ext_vector_type(4)));
    Wide p = v.x * __builtin_convertvector(view->row[0], Wide)
           + v.y * __builtin_convertvector(view->row[1], Wide)
           + v.z * __builtin_convertvector(view->row[2], Wide)
           + v.w * __builtin_convertvector(view->row[3], Wide);
    return __builtin_convertvector(p, RS8Vec);
}

// Direct3D software T&L folds the lower-left corner into projection,
// then multiplies world * (view * projection). For affine left factors,
// the four columns sum their rounded products in different orders.
// These orders are observable when a world translation nearly cancels
// a view translation. Do not contract the additions into FMAs.
static bool rs8_affine_matrix(const RS8Matrix *m)
{
    return m->row[0].w == 0.f && m->row[1].w == 0.f &&
           m->row[2].w == 0.f && m->row[3].w == 1.f;
}

static RS8Matrix rs8_legacy_rows(const RS8Matrix *a, const RS8Matrix *b)
{
#pragma clang fp contract(off)
    RS8Matrix result;
    for (unsigned i = 0; i < 4; ++i) {
        RS8Vec x = a->row[i].x * b->row[0];
        RS8Vec y = a->row[i].y * b->row[1];
        RS8Vec z = a->row[i].z * b->row[2];
        RS8Vec w = b->row[3];
        if (i == 0) {
            result.row[i] = (RS8Vec){x.x + z.x + y.x, y.y + z.y + x.y,
                                     x.z + z.z + y.z, x.w + z.w + y.w};
        } else if (i < 3) {
            result.row[i] = (RS8Vec){x.x + y.x + z.x, y.y + z.y + x.y,
                                     x.z + y.z + z.z, y.w + z.w + x.w};
        } else {
            result.row[i] = (RS8Vec){z.x + w.x + x.x + y.x, y.y + w.y + z.y + x.y,
                                     y.z + z.z + x.z + w.z, y.w + w.w + x.w + z.w};
        }
    }
    return result;
}

static unsigned rs8_legacy_matrix(RS8Context *c, const RS8Matrix *world, const RS8Matrix *view)
{
    if (!rs8_affine_matrix(world) || !rs8_affine_matrix(view)) return 0;
    RS8Matrix shifted = c->projection;
    for (unsigned i = 0; i < 4; ++i) shifted.row[i].xy += shifted.row[i].ww;
    RS8Matrix vp = rs8_legacy_rows(view, &shifted);
    RS8Matrix wvp = rs8_legacy_rows(world, &vp);
    for (unsigned i = 0; i < 4; ++i) if (!rs8_finite(wvp.row[i])) return 0;
    bool scale = c->q->viewport_order == RS8_SCALE_MATRIX;
    if (scale) {
        const RS8Transform *t = c->t;
        for (unsigned i = 0; i < 4; ++i) {
            wvp.row[i].x *= .5f * t->width;
            wvp.row[i].y *= -.5f * t->height;
            if (!rs8_finite(wvp.row[i])) return 0;
        }
    }
    c->projection = wvp;
    return scale ? RS8_FOLD_SCALE : RS8_FOLD_SHIFT;
}

static inline float rs8_dot(RS8Vec a, RS8Vec b)
{
    // Keep all three products rounded as in Metal vsDot. Contraction
    // in this helper is independent of the setting in its callers.
#pragma clang fp contract(off)
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static RS8Vec rs8_unit(RS8Vec v)
{
    float d = rs8_dot(v, v);
    return d > 0 && isfinite(d) ? v * (1.f / sqrtf(d)) : (RS8Vec)0.f;
}

static inline RS8Vec rs8_cross(RS8Vec a, RS8Vec b)
{
    return a.yzxw * b.zxyw - a.zxyw * b.yzxw;
}

static bool rs8_viewport(RS8Context *c, const RS8Transform *t, const RS8Packet *q)
{
    c->t = t;
    c->q = q;
    if (!t->width || !t->height || t->width > q->width || t->height > q->height ||
        t->x > q->width - t->width || t->y > q->height - t->height) return false;
    c->z0 = rs8_float(t->near_z);
    c->z1 = rs8_float(t->far_z);
    if (!(c->z0 >= 0 && c->z0 <= 1 && c->z1 >= 0 && c->z1 <= 1)) return false;
    return true;
}

// XY clipping retains an apron outside the viewport. As on the indexed
// Metal path, restrict writes to the intersection with the guest scissor.
// Call only after validation of the viewport, never for screen-space XYZRHW.
static bool rs8_limit_viewport(RS8Target *r, const RS8Transform *t)
{
    if (t->width == r->q->width && t->height == r->q->height) return true;
    RS8Rect s = r->scissor;
    unsigned right = t->x + t->width, bottom = t->y + t->height;
    if (s.left < t->x) s.left = t->x;
    if (s.top < t->y) s.top = t->y;
    if (!s.right || s.right > right) s.right = right;
    if (!s.bottom || s.bottom > bottom) s.bottom = bottom;
    r->scissor = s;
    return s.left < s.right && s.top < s.bottom;
}

// World 0 travels with the base packet. Snapshot additional matrices
// before any worker starts. The XPDM context is kernel memory, just
// like VS constants, so use bounded ND2 requests rather than stream reads.
static bool rs8_read_worlds(ND2 *d, unsigned address, RS8Matrix *dst, unsigned n)
{
    enum { CHUNK = ND2_PAGE / sizeof(RS8Matrix) };
    if (!address || !n || n > RS8_WORLD_COUNT - 1 || n * sizeof(*dst) - 1 > UINT32_MAX - address)
        return false;
    ND2 cmd = *d;
    for (unsigned i = 0; i < n; i += CHUNK) {
        unsigned count = n - i < CHUNK ? n - i : CHUNK;
        cmd.state.address = address + i * sizeof(*dst);
        if (!nd2_request(&cmd, dst + i, count * sizeof(*dst))) return false;
    }
    return true;
}

static bool rs8_skin_open(ND2 *d, RS8Context *c, RS8Skin *skin, const RS8Packet *q)
{
    unsigned fields = rs8_beta_slots(q->fvf);
    if (!fields) return true;
    unsigned format = rs8_index_format(q->fvf);
    bool indexed = (q->weights & RS8_INDEXED_WEIGHTS) != 0;
    unsigned weights = q->weights & ~RS8_INDEXED_WEIGHTS;
    if (!d || !d->gpu || weights > 3 || weights > fields - !!format ||
        (indexed && (!format || weights + 1 != fields))) return false;
    skin->fields = fields;
    skin->count = weights;
    skin->index_format = format;
    skin->palette = NULL;
    if (indexed) {
        RS8Palette *p = malloc(sizeof(*p));
        if (!p || !rs8_read_worlds(d, q->extra_world, p->world + 1, RS8_WORLD_COUNT - 1)) {
            free(p);
            return false;
        }
        skin->palette = p;
    } else if (weights) {
        if (!rs8_read_worlds(d, q->extra_world, skin->camera, weights)) return false;
        if (c->planes) memcpy(skin->world, skin->camera, sizeof(RS8Matrix) * weights);
    }
    c->skin = skin;
    return true;
}

static bool rs8_normal_matrix(RS8Matrix *dst, const RS8Matrix *camera)
{
    // Inverse transpose of the world-view linear part. Translating a
    // normal or multiplying directly by a non-uniform scale is wrong.
    const RS8Vec *r = camera->row;
    RS8Vec *a = dst->row;
    a[0] = rs8_cross(r[1], r[2]);
    a[1] = rs8_cross(r[2], r[0]);
    a[2] = rs8_cross(r[0], r[1]);
    float determinant = rs8_dot(r[0], a[0]);
    if (!isfinite(determinant) || fabsf(determinant) < 1.e-30f) return false;
    for (unsigned i = 0; i < 3; ++i) a[i] *= 1.f / determinant;
    a[3] = (RS8Vec)0.f;
    return true;
}

// Longer fixed cascades share the pixel shader layout with no code.
static inline bool rs8_fixed_inputs(const RS8PSState *ps)
{
    return !ps || !ps->program.count;
}

// Zero components denote the fixed-function default UV, never a read
// at offset zero. Pixel shaders still require their declared inputs.
static bool rs8_stream_coord(RS8Context *c, unsigned i, unsigned coord, unsigned sets,
                             const unsigned offsets[9], bool fixed)
{
    if (coord >= sets) {
        if (!fixed || coord >= 8) return false;
        c->tex_offset[i] = c->tex_size[i] = 0;
    } else {
        c->tex_offset[i] = offsets[coord];
        c->tex_size[i] = offsets[coord + 1] - offsets[coord];
    }
    return true;
}

static bool rs8_camera_stages(RS8Context *c, const RS8Transform *t, const RS8Packet *q,
                              const RS8Second *next, const RS8Second *third,
                              const RS8Second *fourth, unsigned coords, const RS8PSState *ps)
{
    if (!rs8_viewport(c, t, q) || t->count > RS8_LIGHTS || t->fog_mode > 3 ||
        t->diffuse > 2 || t->specular > 2 || t->ambient_source > 2 || t->emissive > 2) return false;
    RS8Matrix world, view;
    memcpy(&world, t->world, 64);
    memcpy(&view, t->view, 64);
    memcpy(&c->projection, t->projection, 64);
    RS8Palette *palette = c->skin ? c->skin->palette : NULL;
    for (unsigned i = 0; i < 4; ++i) {
        if (!rs8_finite(c->projection.row[i])) return false;
        if (!palette) {
            c->camera.row[i] = rs8_view_row(world.row[i], &view);
            if (!rs8_finite(c->camera.row[i])) return false;
        }
    }
    unsigned sets = (q->fvf >> 8) & 15;
    unsigned fields = c->skin ? c->skin->fields : 0;
    c->folded = 0;
    if (rs8_legacy_profile && rs8_four_bit_grid && !fields && !c->planes &&
        q->primitive >= RS8_SINGLE && q->primitive <= RS8_FAN)
        c->folded = rs8_legacy_matrix(c, &world, &view);
    unsigned position = fields ? (4 + 2*fields) | c->skin->index_format : 2;
    if (sets > 8 || (q->fvf & 0xf00fu) != position ||
        (sets < 8 && (q->fvf >> (16 + sets * 2)))) return false;
    unsigned stride = 12 + !!(q->fvf & 16) * 12 + !!(q->fvf & 32) * 4 + !!(q->fvf & 64) * 4 + !!(q->fvf & 128) * 4;
    stride += fields * 4;
    unsigned offsets[9] = {stride};
    for (unsigned i = 0; i < sets; ++i) {
        unsigned dim = ((q->fvf >> (16 + 2 * i)) + 1) % 4 + 1;
        stride += 4 * dim;
        offsets[i + 1] = stride;
    }
    if (q->stride != stride || stride > RS8_MAX_STRIDE) return false;

    c->lit = t->lighting && (q->fvf & 16);
    c->normal_needed = c->lit;
    if (third && !next) return false;
    bool extended = ps && ps->program.phase14;
    const RS8PS20State *wide = ps && ps->model20 ? (const RS8PS20State *)ps : NULL;
    c->layers = wide ? RS8_PS20_COORDS : extended ? RS8_PS14_SAMPLERS :
                fourth ? 4 : third ? 3 : next ? 2 : !!q->image.levels;
    c->sampled = 0;
    for (unsigned i = 0; i < c->layers; ++i) {
        const RS8Second *extra = i == 3 ? fourth : i == 2 ? third : next;
        if (fourth ? !(coords & (1u << i)) : !(i ? extra->layer.image.levels : q->image.levels)) continue;
        c->sampled |= 1u << i;
        unsigned coord = i >= 4 ? rs8_ps_map(ps, i)->stage.coord : i ? extra->layer.stage.coord : q->style.stage.coord;
        unsigned gen = rs8_coord_index(coord) >> 16, matrix = i >= 6 ? wide->transform[i-6] :
            i >= 4 ? ps->transform[i-4] : i ? extra->transform : t->transform;
        // The transform uses the component count. For ps_1_4 and
        // ps_2_0, only a shader instruction may request a divide.
        if (fourth) matrix &= ~0x100u;
        coord &= 65535;
        if (gen > 3 || (fourth ? matrix > 4 : (matrix && matrix != 2))) return false;
        if (!gen) {
            if (!rs8_stream_coord(c, i, coord, sets, offsets, rs8_fixed_inputs(ps))) return false;
        } else if (gen != 2) {
            if (!(q->fvf & 16)) return false;
            c->normal_needed = true;
        }
        c->generate[i] = gen;
        c->transform[i] = matrix;
        if (matrix) memcpy(&c->texture[i], i >= 6 ? wide->texture[i-6] :
                           i >= 4 ? ps->texture[i-4] : i ? extra->texture : t->texture, 64);
    }
    if (palette) {
        // Unused entries can be singular or stale, including world 0.
        // Reject an invalid transform only if a vertex selects it.
        palette->world[0] = world;
        for (unsigned m = 0; m < RS8_WORLD_COUNT; ++m) {
            RS8Matrix *matrix = palette->camera + m;
            bool ok = true;
            for (unsigned i = 0; i < 4; ++i) {
                matrix->row[i] = rs8_view_row(palette->world[m].row[i], &view);
                if (!rs8_finite(matrix->row[i])) ok = false;
            }
            palette->valid[m] = ok && (!c->normal_needed || rs8_normal_matrix(palette->normal + m, matrix));
        }
    } else if (c->normal_needed && !rs8_normal_matrix(&c->normal, &c->camera)) return false;
    if (c->skin && !palette) {
        for (unsigned m = 0; m < c->skin->count; ++m) {
            RS8Matrix *matrix = c->skin->camera + m;
            for (unsigned i = 0; i < 4; ++i) {
                matrix->row[i] = rs8_view_row(matrix->row[i], &view);
                if (!rs8_finite(matrix->row[i])) return false;
            }
            if (c->normal_needed && !rs8_normal_matrix(c->skin->normal+m, matrix)) return false;
        }
    }
    if (q->style.fog && !(q->style.fog & RS8_FOG_PIXEL) && t->fog_mode) {
        c->fog_start = rs8_float(t->fog_start);
        c->fog_end = rs8_float(t->fog_end);
        c->density = rs8_float(t->density);
        if (!isfinite(c->fog_start) || !isfinite(c->fog_end) || !isfinite(c->density)) return false;
    }
    if (!c->lit) return true;
    c->diffuse = rs8_vector(t->surface.diffuse, 16, 0);
    c->specular = rs8_vector(t->surface.specular, 16, 0);
    c->ambient = rs8_vector(t->surface.ambient, 16, 0);
    c->emissive = rs8_vector(t->surface.emissive, 16, 0);
    c->power = rs8_float(t->surface.power);
    c->global = rs8_rgba(t->ambient);
    if (!rs8_finite(c->diffuse) || !rs8_finite(c->specular) || !rs8_finite(c->ambient) ||
        !rs8_finite(c->emissive) || !isfinite(c->power) || c->power < 0) return false;
    for (unsigned i = 0; i < t->count; ++i) {
        const RS8Light *l = t->lights + i;
        RS8Lamp *s = c->lights + i;
        if (l->kind < 1 || l->kind > 3) return false;
        s->kind = l->kind;
        s->diffuse = rs8_vector(l->diffuse, 16, 0);
        s->specular = rs8_vector(l->specular, 16, 0);
        s->ambient = rs8_vector(l->ambient, 16, 0);
        if (!rs8_finite(s->diffuse) || !rs8_finite(s->specular) || !rs8_finite(s->ambient)) return false;
        if (s->kind != 1) {
            s->direction = -rs8_unit(rs8_view_row(rs8_vector(l->direction, 12, 0), &view));
        }
        if (s->kind == 3) continue;
        s->position = rs8_view_row(rs8_vector(l->position, 12, 1), &view);
        s->range = rs8_float(l->range);
        s->a0 = rs8_float(l->attenuation[0]);
        s->a1 = rs8_float(l->attenuation[1]);
        s->a2 = rs8_float(l->attenuation[2]);
        if (!rs8_finite(s->position) || !isfinite(s->range) || !isfinite(s->a0) ||
            !isfinite(s->a1) || !isfinite(s->a2) || s->range < 0) return false;
        if (s->kind == 2) {
            s->inner = cosf(.5f * rs8_float(l->theta));
            s->outer = cosf(.5f * rs8_float(l->phi));
            s->falloff = rs8_float(l->falloff);
            if (!isfinite(s->inner) || !isfinite(s->outer) || !isfinite(s->falloff) ||
                s->falloff < 0 || s->inner < s->outer) return false;
        }
    }
    return true;
}

static RS8Vec rs8_source_color(const RS8Context *c, unsigned which, RS8Vec surface, RS8Vec a, RS8Vec b)
{
    if (c->t->color_vertex) {
        if (which == 1 && (c->q->fvf & 64)) return a;
        if (which == 2 && (c->q->fvf & 128)) return b;
    }
    return surface;
}

static void rs8_light(const RS8Context *c, RS8Clip *out, RS8Vec pos, RS8Vec normal)
{
#pragma clang fp contract(off)
    const RS8Transform *t = c->t;
    RS8Vec a = out->diffuse, b = out->secondary;
    RS8Vec kd = rs8_source_color(c, t->diffuse, c->diffuse, a, b);
    RS8Vec ks = rs8_source_color(c, t->specular, c->specular, a, b);
    RS8Vec ka = rs8_source_color(c, t->ambient_source, c->ambient, a, b);
    RS8Vec ke = rs8_source_color(c, t->emissive, c->emissive, a, b);
    RS8Vec diffuse = ke + ka * c->global, specular = (RS8Vec)0.f;
    RS8Vec eye = t->local_viewer ? -rs8_unit(pos) : (RS8Vec){0,0,-1,0};
    for (unsigned i = 0; i < t->count; ++i) {
        const RS8Lamp *s = c->lights + i;
        float weight = 1;
        RS8Vec direction;
        if (s->kind == 3) direction = s->direction;
        else {
            direction = s->position - pos;
            float square = rs8_dot(direction, direction);
            float distance = sqrtf(square);
            if (distance > s->range) continue;
            float attenuation = s->a0 + distance * s->a1 + square * s->a2;
            if (!(attenuation > 0)) continue;
            weight = 1.f / attenuation;
            if (distance > 0) direction *= 1.f / distance;
            if (s->kind == 2) {
                float angle = rs8_dot(direction, s->direction);
                if (angle < s->outer) continue;
                if (angle < s->inner)
                    weight *= rs8_light_power((angle - s->outer) / (s->inner - s->outer), s->falloff);
            }
        }
        float nl = fmaxf(rs8_dot(normal, direction), 0.f);
        diffuse += weight * (ka * s->ambient + nl * kd * s->diffuse);
        if (c->q->style.specular && nl > 0) {
            float nh = fmaxf(0, rs8_dot(normal, rs8_unit(direction + eye)));
            specular += weight * rs8_light_power(nh, c->power) * ks * s->specular;
        }
    }
    diffuse.w = kd.w;
    specular.w = 1;
    out->diffuse = rs8_normalize(diffuse);
    out->secondary = rs8_normalize(specular);
}

static unsigned rs8_outside_xy(RS8Vec p, float w)
{
    return (p.x < -w) | ((p.x > w) << 1) | ((p.y < -w) << 2) | ((p.y > w) << 3);
}

enum { RS8_CLIP_EYE = 1u << 6 };

static unsigned rs8_outside(RS8Vec p)
{
    return rs8_outside_xy(p, p.w) | ((p.z < 0) << 4) | ((p.z > p.w) << 5) | (p.w < 1.e-12f ? RS8_CLIP_EYE : 0);
}

// The seven ordinary clip bits are intersected across the corners.
// A non-finite shader position invalidates any primitive that refers to it.
enum { RS8_CLIP_NONFINITE = 1u << 7, RS8_CUT_COVERAGE = 1u << 23,
       RS8_EDGE_SHIFT = 24, RS8_EDGE_MASK = 7u << RS8_EDGE_SHIFT };
// Quantize generated vertex colours once, before clipping, as on a
// byte-colour vertex output. Subsequent intersections still interpolate
// between the endpoints. All 256 input D3DCOLOR values are fixed points.
static inline RS8Color rs8_vertex_bytes(RS8Color c)
{
    RS8Lanes bytes = __builtin_convertvector(rs8_normalize(c) * 255.f, RS8Lanes);
    return __builtin_convertvector(bytes, RS8Color) * (1.f / 255.f);
}

#include "vertex_program8.h"

static bool rs8_camera(RS8Context *c, const RS8Transform *t, const RS8Packet *q,
                       const RS8Second *next, const RS8Second *third)
{
    return rs8_camera_stages(c, t, q, next, third, NULL, 0, NULL);
}

#include "position8.h"

static inline RS8Vec rs8_model_map(RS8Vec p, const RS8Matrix *m)
{
    // World positions have implicit W=1. Normals are directions.
    return p.w == 1.f ? rs8_camera_position(p, m->row) : rs8_mul(p, m);
}

// A vertex provides n explicit weights for n+1 world matrices.
// Only the last coefficient is implicit. Normals are blended with
// their respective inverse transposes, then optionally normalized.
static inline RS8Vec rs8_weighted_matrices(const RS8Skin *skin, const uint8_t *src, RS8Vec v,
                                          const RS8Matrix *base, const RS8Matrix *more)
{
    // In indexed mode more points to the entire palette. NT5 software
    // T&L reads both UBYTE4 and D3DCOLOR indices low byte first.
    // Vertex shader colour inputs still use normalized RGBA.
    // The non-indexed path keeps matrix 0 in base and 1..3 in more.
    unsigned char index[4] = {0,0,1,2};
    if (skin && skin->palette) {
        memcpy(index, src + 8 + 4*skin->fields, 4);
        for (unsigned j = 0; j <= skin->count; ++j)
            if (!skin->palette->valid[index[j]]) return (RS8Vec)NAN;
        base = more + index[0];
    }
    RS8Vec out = rs8_model_map(v, base);
    if (!skin || !skin->count) return out;
    float weights[3];
    memcpy(weights, src + 12, sizeof(float) * skin->count);
    out *= weights[0];
    float remaining = 1.f - weights[0];
    for (unsigned i = 1; i < skin->count; ++i) {
        out += rs8_model_map(v, &more[index[i]]) * weights[i];
        remaining -= weights[i];
    }
    return out + rs8_model_map(v, &more[index[skin->count]]) * remaining;
}

static inline RS8Vec rs8_weighted(const RS8Context *c, const uint8_t *src, RS8Vec v, bool normal)
{
    const RS8Skin *s = c->skin;
    const RS8Matrix *base = normal ? &c->normal : &c->camera;
    if (!s) return rs8_model_map(v, base);
    const RS8Matrix *more = s->palette ? (normal ? s->palette->normal : s->palette->camera) :
                                        (normal ? s->normal : s->camera);
    return rs8_weighted_matrices(s, src, v, base, more);
}

enum { RS8_USER_BIT = 8, RS8_USER_BITS = ((1u << RS8_USER_PLANES) - 1) << RS8_USER_BIT };

// Use double for signed distances: finite float coefficients and
// positions can still overflow a float product or a cross-edge span.
static double rs8_user_distance(RS8Vec v, RS8Vec equation)
{
    return (double)v.x * equation.x + (double)v.y * equation.y +
           (double)v.z * equation.z + (double)v.w * equation.w;
}

static bool rs8_user_vertex(const RS8Context *c, const uint8_t *src, RS8Clip *v, bool program)
{
    if (v->outside & RS8_CLIP_NONFINITE) return true;
    // A vertex program supplies clip coordinates directly. The fixed
    // pipeline uses world coordinates, including the implicit last
    // skin weight. No inverse view or projection matrix is required.
    if (program) v->against = v->p;
    else {
        RS8Matrix world;
        memcpy(&world, c->t->world, sizeof world);
        const RS8Skin *s = c->skin;
        const RS8Matrix *more = s ? (s->palette ? s->palette->world : s->world) : NULL;
        v->against = rs8_weighted_matrices(s, src, rs8_vector(src, 12, 1), &world, more);
        if (!rs8_finite(v->against)) return false;
    }
    for (unsigned active = c->planes->mask; active; active &= active - 1) {
        unsigned j = __builtin_ctz(active);
        if (rs8_user_distance(v->against, rs8_vector(c->planes->equation[j], 16, 0)) < 0)
            v->outside |= 1u << (RS8_USER_BIT + j);
    }
    return true;
}

static bool rs8_attributes(const RS8Context *c, const uint8_t *src, RS8Clip *o, RS8PSUV *tex)
{
    const RS8Packet *q = c->q;
    const RS8Transform *t = c->t;
    RS8Vec input = rs8_vector(src, 12, 1);
    RS8Vec pos = rs8_weighted(c, src, input, false);
    if (c->folded) {
        o->spans = rs8_legacy_spans(input, c->projection.row);
        o->p = o->spans;
        if (c->folded == RS8_FOLD_SCALE) {
            o->p.x *= 2.f / t->width;
            o->p.y *= -2.f / t->height;
        }
        o->p.xy -= o->p.ww;
    } else o->p = rs8_clip_position(pos, c->projection.row);
    if (!rs8_finite(pos) || !rs8_finite(o->p)) return false;
    o->outside = rs8_outside(o->p);
    RS8Vec normal = (RS8Vec)0.f;
    const uint8_t *arg = src + 12 + (c->skin ? 4*c->skin->fields : 0);
    if (q->fvf & 16) {
        if (c->normal_needed) {
            normal = rs8_weighted(c, src, rs8_vector(arg, 12, 0), true);
            if (!rs8_finite(normal)) return false;
            if (t->normalize) normal = rs8_unit(normal);
        }
        arg += 12;
    }
    if (q->fvf & 32) arg += 4;
    unsigned diffuse = 0xffffffffu, secondary = 0xffffffffu;
    if (q->fvf & 64) {
        memcpy(&diffuse, arg, 4);
        arg += 4;
    }
    if (q->fvf & 128) memcpy(&secondary, arg, 4);
    o->diffuse = rs8_rgba(diffuse);
    o->secondary = rs8_rgba(secondary);
    o->fog = 0.f;
    if (c->lit) rs8_light(c, o, pos, normal);
    if (q->style.fog && !(q->style.fog & RS8_FOG_PIXEL) && t->fog_mode) {
        float d = t->range_fog ? sqrtf(rs8_dot(pos, pos)) : fabsf(pos.z);
        float fog;
        if (t->fog_mode == 3) {
            float range = c->fog_end - c->fog_start;
            fog = range ? (c->fog_end - d) / range : d < c->fog_end;
        } else {
            float x = d * c->density;
            fog = rs8_fog_exp(t->fog_mode == 2 ? x*x : x);
        }
        if (q->style.fog == RS8_FOG_FACTOR) {
            if (!isfinite(fog)) return false;
            o->fog = fog;
        } else o->secondary.w = fminf(1, fmaxf(0, fog));
    }
    if (rs8_legacy_profile) {
        if (c->lit) o->diffuse = rs8_vertex_bytes(o->diffuse);
        if (c->lit || (rs8_vertex_fog(q->style.fog) && t->fog_mode))
            o->secondary = rs8_vertex_bytes(o->secondary);
    }
    o->uv = (RS8Vec)0.f;
    o->uv2 = (RS8UV)0.f;
    for (unsigned i = 0; i < c->layers; ++i) {
        if (!(c->sampled & (1u << i))) continue;
        RS8Vec uv;
        if (!c->generate[i] && !c->tex_size[i]) {
            uv = (RS8Vec){0,0,1,0}; // Same transform input as an explicit FLOAT2 zero.
        } else if (!c->generate[i]) {
            uv = rs8_vector(src + c->tex_offset[i], c->tex_size[i], 0);
            if (c->tex_size[i] < 16) uv[c->tex_size[i] / 4] = 1;
        } else {
            if (c->generate[i] == 1) uv = normal;
            else if (c->generate[i] == 2) uv = pos;
            else {
                RS8Vec incident = rs8_unit(pos);
                uv = incident - (2.f * rs8_dot(incident, normal)) * normal;
            }
            uv.w = 1.f;
        }
        if (c->transform[i]) uv = rs8_mul(uv, &c->texture[i]);
        if (tex) tex->t[i] = uv;
        else if (i == 2) o->uv2 = uv.xy;
        else if (i == 1) o->uv.zw = uv.xy;
        else o->uv.xy = uv.xy;
    }
    return true;
}

static bool rs8_transform(const RS8Context *c, const uint8_t *src, RS8Clip *o)
{
    return rs8_attributes(c, src, o, NULL);
}

// Clip before the perspective divide. Keep the original provoking
// vertex even if that vertex itself was clipped away.
// Keep trivial rejection and point visibility at the original frustum.
// For a crossing triangle, clipping at the viewport generates extra
// rounded vertices and can move the depth plane by hundreds of D24 steps.
// Indexed draws on Apple silicon measured a quarter viewport on each
// side, including off-centre viewports. Z and the eye plane never expand.
static const float rs8_guard = 1.5f;

// With clipping enabled D3D8 and D3D9 software draws normalize the
// lower-left span before scaling it. Without clipping the matrix has
// already applied the viewport scale. Keep meshSnapXY in sync.
static inline float rs8_legacy_viewport(float span, float w, float inv_w, float scale, float base)
{
#pragma clang fp contract(off)
    float r = rs8_legacy_reciprocal(w, inv_w);
    return (base + 1.e-6f) + (span * r) * scale;
}

static inline float rs8_legacy_axis(const RS8Context *c, const RS8Clip *v, unsigned axis,
                                      float inv_w, float scale, float base)
{
    float span = c->folded ? v->spans[axis] : v->p[axis] + v->p.w;
    if (c->folded == RS8_FOLD_SCALE) scale = 1.f;
    return rs8_legacy_viewport(span, v->p.w, inv_w, scale, base);
}

// Only for uncut triangles, after choosing the mip group's origin
// from unmodified window coordinates. Keep shared vertex caches intact.
static inline void rs8_legacy_positions(const RS8Context *c, const RS8Clip *clip, RS8Vertex *v)
{
    if (!rs8_legacy_profile || !rs8_four_bit_grid) return;
    const RS8Transform *t = c->t;
    float sx = .5f * t->width, sy = -.5f * t->height;
    for (unsigned i = 0; i < 3; ++i) {
        RS8Vec p = clip[i].p;
        float inv_w = 1.f / p.w;
        v[i].x = rs8_legacy_axis(c, clip + i, 0, inv_w, sx, t->x);
        v[i].y = rs8_legacy_axis(c, clip + i, 1, inv_w, sy, t->y + t->height);
        if (c->folded) {
            v[i].z = rs8_legacy_depth(p.z, p.w, inv_w, c->z0, c->z1);
            if (c->q->style.fog != RS8_FOG_FACTOR) {
                v[i].far_z = c->q->style.z == 1 && c->z0 == 0.f && c->z1 == 1.f && v[i].z >= .5f
                           ? rs8_legacy_distance(p.z, p.w, inv_w) : 0.f;
            }
        }
    }
}

// Match meshCoverage before generating intersections. Uncut triangles
// already round to the selected grid in the CPU rasterizer. User planes
// have no indexed Metal path and must see the original clip position.
static void rs8_coverage_vertex(RS8Clip *v, const RS8Context *c, bool four_bits)
{
    const RS8Transform *t = c->t;
    RS8Vec p = v->p;
    if (!(p.w >= 1.e-12f && p.w < 1.e18f && p.z >= 0 && p.z <= p.w)) return;
    // The edge runs between two snapped endpoints, even when one is
    // clipped by the guard band. Stay in rs8_screen_position's range
    // and preserve the set of cuts selected before snapping.
    unsigned outside = rs8_outside_xy(p, rs8_guard * p.w);
    if (outside && !(rs8_legacy_profile && four_bits)) return;
    RS8Vec adjusted = p;
    float rw = 1.f / p.w;
    for (unsigned i = 0; i < 2; ++i) {
        float scale = i ? -.5f * t->height : .5f * t->width;
        float center = i ? t->y - scale : t->x + scale;
        float xy = fmaf(p[i] * rw, scale, center);
        if (outside && !(fabsf(xy) <= 8192.f)) return;
        RS8MeshGrid grid = rs8_raster_grid(four_bits);
        float sample = rs8_legacy_profile && four_bits ?
                       rs8_legacy_axis(c, v, i, rw, scale, center - scale) : xy;
        float d = rs8_snap_xy(sample, grid) * grid.inverse - xy;
        float shift = d - fminf(grid.tolerance, fmaxf(-grid.tolerance, d));
        adjusted[i] = fmaf(shift * (1.f / scale), p.w, p[i]);
    }
    if (!outside || rs8_outside_xy(adjusted, rs8_guard * p.w) == outside)
        v->p = adjusted;
}

static unsigned rs8_prepare_clip(const RS8Context *c, RS8Clip *v, unsigned mask, bool four_bits)
{
    if (mask & 15u) {
        mask &= ~15u;
        for (unsigned i = 0; i < 3; ++i)
            mask |= rs8_outside_xy(v[i].p, rs8_guard * v[i].p.w);
    }
    if (mask && !c->planes)
        for (unsigned i = 0; i < 3; ++i) rs8_coverage_vertex(v + i, c, four_bits);
    return mask;
}

static inline float rs8_clip_distance(RS8Vec v, unsigned plane)
{
    switch (plane) {
    case 0: return rs8_guard * v.w + v.x;
    case 1: return rs8_guard * v.w - v.x;
    case 2: return rs8_guard * v.w + v.y;
    case 3: return rs8_guard * v.w - v.y;
    case 4: return v.z;
    case 5: return v.w - v.z;
    default: return v.w - 1.e-12f;
    }
}

// Only use the clipper's rounding for the raster grid. Keep positions
// used to interpolate attributes and depth independent of this estimate.
#include "coverage8.h"

// Reuse the application-plane slot while clipping without user planes.
// The source is needed only until the surviving grid corners are known.
static RS8CutSource rs8_begin_cut(RS8Clip *v, unsigned count)
{
    RS8CutSource s = {v[0].p, v[1].p, v[count-1].p};
    for (unsigned i = 0; i < count; ++i) v[i].coverage = rs8_cut_basis(i);
    return s;
}

static inline void rs8_end_cut(RS8Clip *v, const RS8CutSource *s)
{
    if (!s || !(v->outside & RS8_CUT_COVERAGE)) return;
    RS8Vec p = rs8_cut_position(*s, v->coverage);
    if (p.w >= 1.e-12f && p.w < 1.e18f && fabsf(p.x) <= 1.51f*p.w && fabsf(p.y) <= 1.51f*p.w)
        v->coverage = p;
    else v->outside &= ~RS8_CUT_COVERAGE;
}

// The measured guard cuts run in the order +Y, -Y, +X, -X.
// A single edge can cross opposing planes (including behind the eye).
static inline unsigned rs8_clip_plane(unsigned mask)
{
    return mask & 15u ? 31u - __builtin_clz(mask & 15u) : __builtin_ctz(mask);
}

// A convex clipped polygon gains at most one corner per plane.
enum { RS8_CLIP_MAX = 3 + 7 + RS8_USER_PLANES };
static unsigned rs8_clip_attributes(const RS8Clip *v, unsigned count, RS8Clip *out, unsigned plane,
                                     const RS8PSUV *before, RS8PSUV *after, const RS8Planes9 *planes,
                                     const RS8CutSource *source)
{
    RS8Vec distances = source ? rs8_cut_distances(*source, plane) : (RS8Vec)0.f;
    const RS8Clip *a = v + count - 1;
    bool user = plane >= RS8_USER_BIT;
    RS8Vec eq = user ? rs8_vector(planes->equation[plane - RS8_USER_BIT], 16, 0) : (RS8Vec)0.f;
    double da = user ? rs8_user_distance(a->against, eq) : rs8_clip_distance(a->p, plane);
    unsigned n = 0;
    for (unsigned i = 0; i < count; ++i) {
        const RS8Clip *b = v + i;
        double db = user ? rs8_user_distance(b->against, eq) : rs8_clip_distance(b->p, plane);
        if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
            if (n == RS8_CLIP_MAX) return RS8_CLIP_MAX + 1;
            // Shared edges must generate bit-identical corners even
            // when adjacent faces traverse the edge in opposite orders.
            // Starting at a distant inside vertex can round the
            // parameter to 1 and cancel W entirely. Use the outside
            // endpoint if both its distance and |W| are smaller.
            // This includes points behind the eye. Keep the inside
            // endpoint on ties.
            const RS8Clip *in = da > 0 ? a : b, *outward = da > 0 ? b : a;
            double inside = da > 0 ? da : db, outside = da > 0 ? -db : -da;
            bool reverse = inside > outside && fabsf(outward->p.w) < in->p.w;
            const RS8Clip *from = reverse ? outward : in, *to = reverse ? in : outward;
            double d = reverse ? outside : inside;
            float k = user ? (float)(d / (inside + outside)) : (float)d / ((float)inside + (float)outside);
            RS8Clip *p = out + n++;
            p->p = from->p + (to->p - from->p) * k;
            if (source) p->coverage = rs8_cut_weights(from->coverage, to->coverage, distances);
            bool cut = source && p->coverage.w >= 0.f;
            // World positions may be large even inside the viewport.
            // Interpolate before narrowing so opposite signs cannot
            // overflow the edge used for a subsequent plane.
            if (planes) {
                for (unsigned j = 0; j < 4; ++j) {
                    double start = from->against[j];
                    p->against[j] = (float)(start + ((double)to->against[j] - start) * k);
                }
            }
            p->diffuse = from->diffuse + (to->diffuse - from->diffuse) * k;
            p->secondary = from->secondary + (to->secondary - from->secondary) * k;
            p->fog = from->fog + (to->fog - from->fog) * k;
            p->uv = from->uv + (to->uv - from->uv) * k;
            p->uv2 = from->uv2 + (to->uv2 - from->uv2) * k;
            if (before) for (unsigned j = 0; j < RS8_PS30_INPUTS; ++j) {
                RS8Vec uv = before[from - v].t[j];
                after[n - 1].t[j] = uv + (before[to - v].t[j] - uv) * k;
            }
            // An intersection belongs only to original edges common
            // to both vertices. Ordinary triangles carry no edge tags.
            p->outside = ((a->outside & b->outside) & RS8_EDGE_MASK) | (cut ? RS8_CUT_COVERAGE : 0);
        }
        if (db >= 0) {
            if (n == RS8_CLIP_MAX) return RS8_CLIP_MAX + 1;
            if (before) after[n] = before[i];
            out[n++] = *b;
        }
        a = b;
        da = db;
    }
    return n;
}

// On indexed Metal draws the choice of diagonals becomes visible after
// snapping the intersections. Order the three original clip positions
// before any cuts, using homogeneous X and Y (no division by W).
static bool rs8_clip_before(RS8Vec a, RS8Vec b)
{
    if (fabsf(a.y) != fabsf(b.y)) return fabsf(a.y) > fabsf(b.y);
    if (a.y != b.y) return a.y < b.y;
    if (fabsf(a.x) != fabsf(b.x)) return fabsf(a.x) > fabsf(b.x);
    return a.x < b.x;
}

typedef struct {
    unsigned side, split;
    bool reverse, uniform;
} RS8Polygon;

// Up to five corners form a fan about 0. On the measured GPU, a
// hexagon starts with 123, 013 and a heptagon with 123, 134, 014.
// Both finish with two triangles about 0. Restore the input winding
// for culling and stencil without changing the selected diagonals.
static inline void rs8_polygon_triangle(const RS8Polygon *p, unsigned i, unsigned index[3])
{
    unsigned first = i < p->split;
    index[0] = first;
    index[1 + p->reverse] = i == p->split ? 1 : i - 1 + first;
    index[2 - p->reverse] = i + first;
}

// Screen-linear values at an intersection satisfy
// C = ((1-t)*Wa*Ca + t*Wb*Cb) / W. Carry W*C through every plane, even
// through intermediate W=0. Perspective colors, like texture coordinates,
// already follow the homogeneous edge parameter. Fog stays screen-linear.
static void rs8_clip_weight(RS8Clip *p, float weight, const RS8Packet *q)
{
    if (!q || q->style.shade != RS8_SHADE_PERSPECTIVE) {
        p->diffuse *= weight;
        p->secondary *= weight;
    } else if (q->style.fog == 1) p->secondary.w *= weight;
    p->fog *= weight;
}

static bool rs8_vertex_colors(RS8Clip *v, unsigned count)
{
    // Match the original vertex output of meshAttributes. Rounding
    // a newly clipped corner instead changes the interpolation plane.
    bool uniform = true;
    uint32_t color = 0, second = 0;
    for (unsigned k = 0; k < count; ++k) {
        uint32_t d = rs8_pack(v[k].diffuse), s = rs8_pack(v[k].secondary);
        if (k && (d != color || s != second)) uniform = false;
        color = d;
        second = s;
        v[k].diffuse = rs8_rgba(d);
        v[k].secondary = rs8_rgba(s);
    }
    return uniform;
}

static unsigned rs8_clip_polygon(RS8Clip v[2][RS8_CLIP_MAX], RS8PSUV uv[2][RS8_CLIP_MAX],
                                 unsigned mask, RS8Polygon *poly, const RS8Context *ctx)
{
    const RS8Packet *q = ctx ? ctx->q : NULL;
    const RS8Planes9 *user = ctx ? ctx->planes : NULL;
    unsigned src = 0, count = 3;
    bool xy = mask && mask < 16;
    *poly = (RS8Polygon){0};
    if (xy) {
        unsigned start = 0;
        for (unsigned i = 1; i < 3; ++i)
            if (rs8_clip_before(v[0][i].p, v[0][start].p)) start = i;
        poly->reverse = rs8_clip_before(v[0][(start+2)%3].p, v[0][(start+1)%3].p);
        // The caller saved the provoking vertex before clipping.
        if (start || poly->reverse) {
            for (unsigned i = 0; i < 3; ++i) {
                unsigned k = (start + (poly->reverse ? 2*i : i)) % 3;
                v[1][i] = v[0][k];
                if (uv) uv[1][i] = uv[0][k];
            }
            src = 1;
        }
    }
    RS8CutSource corners;
    const RS8CutSource *source = NULL;
    if (!user && mask) {
        corners = rs8_begin_cut(v[src], 3);
        source = &corners;
    }
    // A constant input must remain constant through both W divisions
    // and the pixel interpolation. Check the three original corners,
    // never the rounded colours after clipping a shallow gradient.
    RS8Vec diffuse = {0}, secondary = {0};
    if (q) {
        poly->uniform = rs8_vertex_colors(v[src], 3);
        diffuse = v[src][0].diffuse;
        secondary = v[src][0].secondary;
    }
    for (unsigned i = 0; i < 3; ++i)
        rs8_clip_weight(&v[src][i], v[src][i].p.w, q);
    while (mask && count >= 3) {
        unsigned plane = rs8_clip_plane(mask);
        mask &= ~(1u << plane);
        count = rs8_clip_attributes(v[src], count, v[src ^ 1], plane,
                                    uv ? uv[src] : NULL, uv ? uv[src ^ 1] : NULL, user, source);
        if (count > RS8_CLIP_MAX) return count;
        src ^= 1;
    }
    if (count < 3) return 0;
    for (unsigned i = 0; i < count; ++i) {
        RS8Clip *p = &v[src][i];
        if (!(p->p.w > 0)) return RS8_CLIP_MAX + 1;
        rs8_end_cut(p, source);
        rs8_clip_weight(p, 1.f / p->p.w, q);
        if (poly->uniform) {
            p->diffuse = diffuse;
            p->secondary = secondary;
        }
    }
    poly->side = src;
    if (xy && count >= 6) poly->split = count - 3;
    return count;
}

static bool rs8_project(const RS8Context *c, const RS8Clip *p, const RS8Clip *first, RS8Vertex *v)
{
    if (!(p->p.w > 0) || !rs8_finite(p->p)) return false;
    const RS8Transform *t = c->t;
    float rw = 1.f / p->p.w;
    if (!(rw > 1.e-18f && rw <= 1.e18f)) return false;
    RS8Vec ndc = p->p * rw;
    // Keep Z/W for the finite test and for distant depth planes.
    ndc.z = p->p.z / p->p.w;
    if (!rs8_finite(ndc) || fabsf(ndc.x) > rs8_guard + .01f || fabsf(ndc.y) > rs8_guard + .01f)
        return false;
    float half_w = .5f * t->width, half_h = .5f * t->height;
    // Match the Direct3D 9 software vertex stage before rasterization.
    // Guard-band intersections are generated here, after the shader,
    // and still need the bounded Metal coverage adjustment below.
    if (!(p->outside & RS8_CUT_COVERAGE) && c->program && c->program->extended &&
        c->program->extended->program.extended == RS8_VS30_MODE) {
        v->x = rs8_legacy_axis(c, p, 0, rw, half_w, t->x);
        v->y = rs8_legacy_axis(c, p, 1, rw, -half_h, t->y + t->height);
        v->z = rs8_legacy_depth(fmaxf(0.f, p->p.z), p->p.w, rw, c->z0, c->z1);
        v->rw = rs8_legacy_reciprocal(p->p.w, rw);
    } else {
        // Coverage uses the rounded reciprocal and one viewport rounding.
        // For D24 a second rounding in Z can move a depth comparison.
        v->x = fmaf(ndc.x, half_w, t->x + half_w);
        v->y = fmaf(-ndc.y, half_h, t->y + half_h);
        v->z = fmaf(c->z1 - c->z0, fmaxf(0.f, fminf(1.f, ndc.z)), c->z0);
        v->rw = c->sampled || c->q->style.shade == RS8_SHADE_PERSPECTIVE
             || rs8_eye_fog(c->q->style.fog) ? rw : 1.f;
    }
    if (p->outside & RS8_CUT_COVERAGE) {
        // The Metal viewport starts at a half pixel. Bound the adjustment
        // in case two very large coordinates nearly cancel.
        float inv = rs8_coverage_reciprocal(p->coverage.w);
        float x = rs8_coverage_product(rs8_coverage_product(p->coverage.x, inv), half_w);
        float y = rs8_coverage_product(rs8_coverage_product(p->coverage.y, inv), -half_h);
        x += t->x + half_w + .5f;
        y += t->y + half_h + .5f;
        if (fabsf(x - .5f - v->x) <= 1.f/256.f && fabsf(y - .5f - v->y) <= 1.f/256.f) {
            v->x = roundf(x * 256.f) * (1.f/256.f) - .5f;
            v->y = roundf(y * 256.f) * (1.f/256.f) - .5f;
        }
    }
    v->u = p->uv.x;
    v->v = p->uv.y;
    v->u1 = p->uv.z;
    v->v1 = p->uv.w;
    v->u2 = p->uv2.x;
    v->v2 = p->uv2.y;
    const RS8Clip *attr = c->q->style.shade == 1 ? first : p;
    v->diffuse = rs8_pack(attr->diffuse);
    // Flat diffuse and specular colours come from the original
    // triangle. The fog factor still belongs to the clipped corner.
    RS8Vec secondary = attr->secondary;
    if (c->q->style.fog == 1) secondary.w = p->secondary.w;
    v->fog = p->fog;
    if (!isfinite(v->fog)) return false;
    if (c->q->style.fog != RS8_FOG_FACTOR) {
        // Keep the low bits of distant Z before rounding Z/W. A later
        // subtraction from the rounded viewport value cannot recover them.
        v->far_z = c->q->style.z == 1 && c->z0 == 0.f && c->z1 == 1.f && ndc.z >= .5f
                     ? fmaxf(0.f, (p->p.w - p->p.z) / p->p.w) : 0.f;
    }
    v->secondary = rs8_pack(secondary);
    return true;
}

// Most faces fit in RS8Vertex. Keep interpolated clip colours in a
// sparse array. Rounding a new corner to RGBA8 moves the colour or
// vertex fog ramp for an entire triangle, even for positive W.
typedef struct {
    const RS8Planes9 *planes;
    RS8ClipColors *data;
    unsigned used, capacity;
    bool fixed, pregrid;
    uint16_t *origins; // part of the vertex allocation
} RS8ClipBatch;

static bool rs8_save_colors(RS8ClipBatch *b, unsigned face, const RS8Style *s,
                            const RS8Clip *first, const RS8Clip *v, const unsigned *index)
{
    if (b->used == b->capacity) {
        if (b->fixed || b->capacity >= 65536) return false;
        unsigned n = b->capacity ? b->capacity * 2 : 8;
        RS8ClipColors *p = realloc(b->data, n * sizeof *p);
        if (!p) return false;
        b->data = p;
        b->capacity = n;
    }
    RS8ClipColors *colors = b->data + b->used++;
    colors->face = face;
    for (unsigned k = 0; k < 3; ++k) {
        const RS8Clip *p = v + index[k];
        const RS8Clip *attr = s->shade == 1 ? first : p;
        colors->diffuse[k] = attr->diffuse;
        colors->secondary[k] = attr->secondary;
        if (s->fog == 1) colors->secondary[k].w = p->secondary.w;
        if (!rs8_finite(colors->diffuse[k]) || !rs8_finite(colors->secondary[k])) return false;
    }
    return true;
}

static const RS8ClipColors *rs8_face_colors(const RS8ClipBatch *b, unsigned *next, unsigned face)
{
    if (*next == b->used || b->data[*next].face != face) return NULL;
    return &b->data[(*next)++];
}

// Staging runs on the only CPU allowed to read guest memory. Helpers
// see immutable host data and write disjoint spans in primitive order.
// If clipping grows a span, retry serially with the normal growable buffer.
enum { RS8_AREA_LIMIT = 128 * 1024 * 1024 };
typedef struct {
    const RS8Context *ctx;
    const uint8_t *ix, *source;
    RS8Vertex *out;
    uint16_t *origins;
    RS8ClipBatch *clipped;
    unsigned start, end, written, cost, capacity;
} RS8Span;

// A conservative box (or area estimate) is normally sufficient. If it
// would reject the draw, count the covered centres on the existing
// snapped grid instead. Never rescan a prefix already accounted for.
static bool rs8_span_recount(const RS8Packet *q, const RS8Vertex *v, unsigned count,
                             unsigned *next, unsigned *remaining)
{
    if ((q->preserve_winding & 2) || rs8_is_line(q->primitive)) return false;
    for (unsigned i = *next; i < count; ++i) {
        V2Point grid[3];
        int top = (int)q->height, bottom = 0;
        for (unsigned k = 0; k < 3; ++k) {
            const RS8Vertex *p = v + 3 * i + k;
            grid[k] = (V2Point){(int)(p->x * RS8_GRID), (int)(p->y * RS8_GRID)};
            int y = grid[k].y;
            if (y / RS8_GRID < top) top = y / RS8_GRID;
            if ((y + RS8_GRID - 1) / RS8_GRID > bottom) bottom = (y + RS8_GRID - 1) / RS8_GRID;
        }
        if (v2_side(grid[0], grid[1], grid[2]) < 0) {
            V2Point tmp = grid[1];
            grid[1] = grid[2];
            grid[2] = tmp;
        }
        if (top < 0) top = 0;
        if (bottom > (int)q->height) bottom = (int)q->height;
        for (int y = top; y < bottom; ++y) {
            unsigned x0 = 0, x1 = q->width;
            if (!v2_span_grid(grid, (V2Point){0, y * RS8_GRID}, RS8_GRID, &x0, &x1)) continue;
            if (x1 - x0 > *remaining) return false;
            *remaining -= x1 - x0;
        }
    }
    *next = count;
    return true;
}

static void rs8_wrap_clip(unsigned mask, RS8Clip *v)
{
    // The first two layers occupy xy and zw of the same vector.
    unsigned axes = (mask & 3) | ((mask >> 2) & 12);
    for (unsigned i = 0; i < 4; ++i) {
        if (!(axes & (1u << i))) continue;
        RS8Vec p = rs8_unwrap(v[0].uv[i], v[1].uv[i], v[2].uv[i]);
        for (unsigned k = 0; k < 3; ++k) v[k].uv[i] = p[k];
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (!(mask & (0x100u << i))) continue;
        RS8Vec p = rs8_unwrap(v[0].uv2[i], v[1].uv2[i], v[2].uv2[i]);
        for (unsigned k = 0; k < 3; ++k) v[k].uv2[i] = p[k];
    }
}

static bool rs8_project_span(RS8Span *span, ND2 *d)
{
    const RS8Context *ctx = span->ctx;
    const RS8Packet *q = ctx->q;
    const uint8_t *ix = span->ix;
    RS8Vertex *vertices = span->out;
    enum { CACHE = 256 };
    unsigned keys[CACHE] = {0};
    RS8Clip cache[CACHE];
    // Projection and color packing are shared by adjacent indexed
    // triangles only when clipping has not created new vertices.
    // Keep separate tags: two corners can collide in the clip cache.
    unsigned ready[CACHE] = {0};
    RS8Vertex screen[CACHE];
    bool reuse = !ctx->wrap && q->style.shade != 1 && (ix || q->primitive != RS8_SINGLE);
    RS8Reader reader = {.d = d};
    // Reserve one box so the face which crosses the limit is fully
    // validated and snapped before rechecking its actual coverage.
    const unsigned reserve = q->width * q->height;
    unsigned next = 0, remaining = RS8_AREA_LIMIT;
    unsigned budget = RS8_AREA_LIMIT + reserve, visible = 0, capacity = span->end - span->start;
    if (span->capacity) capacity = span->capacity;
    const unsigned available = q->bytes / q->stride;
    for (unsigned j = span->start; j < span->end; ++j) {
        RS8Clip temp[2][RS8_CLIP_MAX];
        unsigned corner[3], mask = 0, reject = 127 | RS8_USER_BITS;
        for (unsigned i = 0; i < 3; ++i) {
            unsigned index = rs8_vertex_index(q, ix, j, i);
            // Validate before using index + 1 as a cache tag. A
            // negative bias can make an invalid index equal UINT_MAX.
            if (index >= available) goto bad;
            corner[i] = index;
            unsigned slot = index & (CACHE - 1);
            RS8Clip *v = cache + slot;
            if (keys[slot] != index + 1) {
                uint8_t split[RS8_MAX_STRIDE];
                const uint8_t *src;
                if (span->source) {
                    src = span->source + index * q->stride;
                } else if (!rs8_source(q, &reader, index, &src, split)) goto bad;
                if (ctx->program) {
                    if (!rs8_vs_run(ctx->program, src, v, q->style.fog)) goto bad;
                } else if (!rs8_transform(ctx, src, v)) goto bad;
                if (ctx->planes && !rs8_user_vertex(ctx, src, v, ctx->program != NULL)) goto bad;
                keys[slot] = index + 1;
            }
            mask |= v->outside;
            reject &= v->outside;
            temp[0][i] = *v;
        }
        if (reject || (mask & RS8_CLIP_NONFINITE)) continue;
        if (ctx->wrap) rs8_wrap_clip((unsigned)ctx->wrap, temp[0]);
        mask = rs8_prepare_clip(ctx, temp[0], mask, rs8_four_bit_grid);
        if (reuse && !mask && visible < capacity) {
            RS8Vertex *v = vertices + 3 * visible;
            for (unsigned i = 0; i < 3; ++i) {
                unsigned slot = corner[i] & (CACHE - 1);
                if (ready[slot] != corner[i] + 1) {
                    if (!rs8_project(ctx, temp[0] + i, temp[0], screen + slot)) goto bad;
                    ready[slot] = corner[i] + 1;
                }
                v[i] = screen[slot];
            }
            bool keep;
            if (span->origins) span->origins[visible] = rs8_projected_origin(q, v);
            rs8_legacy_positions(ctx, temp[0], v);
            if (!rs8_face(q, v, &budget, &keep)) goto bad;
            visible += keep;
            if (budget < reserve) {
                if (!rs8_span_recount(q, vertices, visible, &next, &remaining)) goto bad;
                budget = remaining + reserve;
            }
            continue;
        }
        bool precise = mask && span->clipped;
        RS8Clip first = temp[0][0];
        if (precise && q->style.shade == 1) rs8_vertex_colors(&first, 1);
        RS8Polygon shape = {0};
        unsigned count = mask ? rs8_clip_polygon(temp, NULL, mask, &shape, ctx) : 3;
        if (count > RS8_CLIP_MAX) goto bad;
        if (count < 3) continue;
        RS8Vertex poly[RS8_CLIP_MAX];
        for (unsigned i = 0; i < count; ++i)
            if (!rs8_project(ctx, temp[shape.side] + i, &first, poly + i)) goto bad;
        for (unsigned i = 2; i < count; ++i) {
            if (visible == capacity) {
                if (span->source || capacity >= 65536) goto bad;
                capacity = capacity > 32768 ? 65536 : capacity * 2;
                RS8Vertex *more = rs8_vertex_storage(vertices, visible, capacity,
                                                     span->origins ? &span->origins : NULL, 0);
                if (!more) goto bad;
                span->out = vertices = more;
            }
            RS8Vertex *v = vertices + 3 * visible;
            unsigned index[3];
            rs8_polygon_triangle(&shape, i, index);
            for (unsigned k = 0; k < 3; ++k) v[k] = poly[index[k]];
            bool keep;
            if (span->origins) span->origins[visible] = mask ? 0 : rs8_projected_origin(q, v);
            if (!mask) rs8_legacy_positions(ctx, temp[0], v);
            if (!rs8_order_corners(q, v, &budget, &keep, NULL, index, rs8_four_bit_grid && !mask)) goto bad;
            if (keep && precise && !shape.uniform) {
                // Parallel spans have no private storage. Retry serially
                // just as for a span which grew beyond its output slice.
                if (span->source && !span->capacity) goto bad;
                if (!rs8_save_colors(span->clipped, visible, &q->style, &first,
                                      temp[shape.side], index)) goto bad;
            }
            visible += keep;
            if (budget < reserve) {
                if (!rs8_span_recount(q, vertices, visible, &next, &remaining)) goto bad;
                budget = remaining + reserve;
            }
        }
    }
    span->written = visible;
    span->cost = RS8_AREA_LIMIT + reserve - budget;
    return true;
bad:
    return false;
}

#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <fenv.h>
typedef struct {
    RS8Span span[6];
    fenv_t env;
} RS8Team;

static void rs8_span_worker(void *opaque, size_t i)
{
    RS8Team *team = opaque;
    RS8Span *s = &team->span[i];
    fenv_t saved;
    fegetenv(&saved);
    fesetenv(&team->env);
    if (!rs8_project_span(s, NULL)) s->out = NULL;
    fesetenv(&saved);
}

static bool rs8_distribute(RS8Span *all, ND2 *d)
{
    const RS8Packet *q = all->ctx->q;
    // Sparse draws and small batches cost less with the page reader.
    if (q->count < 4096 || q->bytes > 2 * 1024 * 1024 || q->bytes / q->stride > q->count * 2)
        return false;
    uint8_t *snapshot = malloc(q->bytes);
    if (!snapshot) return false;
    // guest_page is a non-faulting, read-only translation. An unused
    // hole may be unmapped, so a failed staging read must fall back.
    if (!rs8_copy_vertices(d, snapshot, q, 0, q->bytes)) {
        free(snapshot);
        return false;
    }
    RS8Team team;
    unsigned n = q->count / 2048;
    const unsigned max = sizeof team.span / sizeof team.span[0];
    if (n > max) n = max;
    fegetenv(&team.env);
    for (unsigned i = 0; i < n; ++i) {
        RS8Span *s = &team.span[i];
        *s = *all;
        s->start = i * q->count / n;
        s->end = (i + 1) * q->count / n;
        s->source = snapshot;
        s->out += s->start * 3;
        if (s->origins) s->origins += s->start;
    }
    dispatch_apply_f(n, DISPATCH_APPLY_AUTO, &team, rs8_span_worker);
    free(snapshot);
    unsigned count = 0, budget = RS8_AREA_LIMIT;
    for (unsigned i = 0; i < n; ++i) {
        const RS8Span *s = &team.span[i];
        if (!s->out || s->cost > budget) return false;
        budget -= s->cost;
        if (count != s->start) {
            memmove(all->out + count * 3, s->out, s->written * 3 * sizeof(*s->out));
            if (s->origins) memmove(all->origins + count, s->origins, s->written * sizeof(*s->origins));
        }
        count += s->written;
    }
    all->written = count;
    return true;
}
#endif

static RS8Vertex *rs8_transform_batch(ND2 *d, RS8Packet *q, const RS8Transform *t,
                                     const RS8Second *next, const RS8Second *third,
                                     const RS8VS *program, RS8ClipBatch *clipped)
{
    RS8Context ctx = {.planes = clipped ? clipped->planes : NULL};
    RS8Skin skin;
    skin.palette = NULL;
    unsigned size;
    if (!rs8_input(d, q, q->stride, &size)) return NULL;
    if (program) {
        if (!rs8_viewport(&ctx, t, q)) return NULL;
        ctx.program = program;
        ctx.sampled = q->image.levels || (next && next->layer.image.levels) ||
                      (third && third->layer.image.levels);
    } else if (!rs8_skin_open(d, &ctx, &skin, q) ||
               !rs8_camera(&ctx, t, q, next, third)) {
        free(skin.palette);
        return NULL;
    }
    ctx.wrap = rs8_wrap_layers(q, next ? &next->layer : NULL, third ? &third->layer : NULL);
    // Lit vertices generate their own secondary color even when
    // there was none in the input stream.
    if (!program && !ctx.lit && !(q->fvf & 128)) q->style.specular = 0;
    uint8_t *ix = size ? malloc(size) : NULL;
    if (size && (!ix || !rs8_read(d, ix, q->indices, size))) {
        free(skin.palette);
        free(ix);
        return NULL;
    }
    RS8Span all = {.ctx = &ctx, .ix = ix, .end = q->count, .clipped = clipped};
    all.out = rs8_vertex_storage(NULL, 0, q->count, clipped && clipped->pregrid ? &all.origins : NULL, 0);
    if (all.out) {
        bool projected = false;
#if defined(__APPLE__)
        projected = rs8_distribute(&all, d);
#endif
        if (!projected && !rs8_project_span(&all, d)) {
            free(all.out);
            all.out = NULL;
        }
    }
    free(ix);
    if (skin.palette) free(skin.palette);
    if (all.out) {
        q->count = all.written;
        if (clipped) clipped->origins = all.origins;
    }
    return all.out;
}

static RS8Vertex *rs8_model_vertices(ND2 *d, RS8Packet *q, const RS8Transform *t,
                                     const RS8Second *next, const RS8Second *third, RS8ClipBatch *clipped)
{
    return rs8_transform_batch(d, q, t, next, third, NULL, clipped);
}

static RS8Vertex *rs8_vs_vertices(ND2 *d, RS8Packet *q, const RS8VSDraw *state, bool *vs20,
                                  RS8ClipBatch *clipped)
{
    RS8VS program;
    RS8VS20 extra;
    if (!rs8_vs_open(d, &state->binding, q->stride, &program, &extra)) return NULL;
    if (vs20) *vs20 = program.extended != NULL;
    const RS8Dual *data = &state->triple.env.dual;
    return rs8_transform_batch(d, q, &data->model.tl,
                               state->binding.layers >= 2 ? &data->second : NULL,
                               state->binding.layers >= 3 ? &state->triple.third : NULL, &program, clipped);
}
