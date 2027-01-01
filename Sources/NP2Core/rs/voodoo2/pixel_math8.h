// The CPU and Metal compile this same, bounded ps_1_x evaluator. Only
// storage qualifiers, vector builtins and texture reads are platform-specific.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_PIXEL_CODE
#define RS8_PIXEL_CODE(...) __VA_ARGS__
// Match Metal's explicit fp contract(off). An FMA can shift a filtered
// channel across a rounding or alpha-test boundary.
#if defined(__clang__)
#define PS_MATH _Pragma("clang fp contract(off)")
#else
#define PS_MATH
#endif
#define PS_DIRECT 0
#define PS_MIN_FILTER(t) ((t).min)
#define PS_DIVIDE(v, d) ((v) / (d))
#define PS_LOCAL
#define PS_SHARED
#define PS_SPLAT(x) ((RS8Color)(x))
#define PS_LIMIT(x, lo, hi) __builtin_elementwise_max(PS_SPLAT(lo), __builtin_elementwise_min((x), PS_SPLAT(hi)))
#define PS_ABS(x) fabsf(x)
#define PS_FILTER(ram, m, i, uv, lod, g, b) ((m)->sampling & RS8_FILTER_5 ? \
        rs8_filter_texture(ram, &(m)->face[i], &(m)->stage, uv, (lod) + (b), true) : \
        rs8_filter_grad(ram, &(m)->face[i], &(m)->stage, uv, lod, g, b))
#define PS_FILTER_MIP(ram, m, uv, p) rs8_filter_mip(ram, &(m)->face[0], &(m)->stage, uv, p)
#define PS_SLICE(ram, m, uv, level, linear, vs_sample) \
        rs8_sample_at(ram, (m)->face, &(m)->stage, uv, level, linear, vs_sample, \
                      (vs_sample) && (m)->face[0].format == RS8_CXV8U8)
#define PS_RGBA rs8_rgba
#define PS_FLOOR floorf
#define PS_PITCH(im) rs8_pitch_at(&(im), 0)
#define PS_FLOAT_BITS(word) __builtin_bit_cast(float, (word))
#endif
#include "volume_math8.h"
RS8_PIXEL_CODE(
// Check the coordinates consumed by the fetch, after swizzling and
// projection. A spare component may contain an unrelated calculation.
static inline int rs8_sample_z(PS_SHARED const RS8PSMap *s, int cube)
{
    return cube || s->depth || rs8_shadow_format(s->face[0].format);
}

static inline int rs8_sample_valid(RS8Color t, int xyz)
{
    return PS_ABS(t.x) <= 1.e30f && PS_ABS(t.y) <= 1.e30f && (!xyz || PS_ABS(t.z) <= 1.e30f);
}

static inline RS8Color rs8_ps_arg(PS_LOCAL const RS8Color *r, unsigned a)
{
    RS8Color value = r[a & 255];
    unsigned sw = (a >> 16) & 255;
    if (sw != 0xe4) {
        RS8Color b;
        b.x = value[sw & 3];
        b.y = value[(sw >> 2) & 3];
        b.z = value[(sw >> 4) & 3];
        b.w = value[(sw >> 6) & 3];
        value = b;
    }
    switch (a >> 24) {
    case 1: return -value;
    case 2: return value - .5f;
    case 3: return .5f - value;
    case 4: return 2.f * value - 1.f;
    case 5: return 1.f - 2.f * value;
    case 6: return 1.f - value;
    case 7: return 2.f * value;
    case 8: return -2.f * value;
    default: return value;
    }
}

static inline float rs8_ps_dot(RS8Color a, RS8Color b)
{
    PS_MATH
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline RS8Color rs8_ps1_limit(RS8Color v, unsigned binding)
{
    float bound = (binding & RS8_PS_RANGE_255) ? 255.f : 8.f;
    return PS_LIMIT(v, -bound, bound);
}

static inline RS8Color rs8_ps_alu(PS_LOCAL const RS8Color *r, PS_SHARED const RS8PSInstruction *i,
                                  PS_SHARED const RS8PSState *m)
{
    PS_MATH
    unsigned op = i->op & 255;
    RS8Color a = rs8_ps_arg(r, i->src[0]), v = a;
    if (op != 1) {
        RS8Color b = rs8_ps_arg(r, i->src[1]);
        switch (op) {
        case 2: v = a + b; break;
        case 3: v = a - b; break;
        case 4: v = a * b + rs8_ps_arg(r, i->src[2]); break;
        case 5: v = a * b; break;
        case 8: v = PS_SPLAT(rs8_ps_dot(a, b)); break;
        case 9: v = PS_SPLAT(rs8_ps_dot(a, b) + a.w * b.w); break;
        case 18: v = a * b + (1.f - a) * rs8_ps_arg(r, i->src[2]); break;
        case 80: {
            RS8Color c = rs8_ps_arg(r, i->src[2]);
            if (m->program.phase14) {
                v.x = a.x > .5f ? b.x : c.x;
                v.y = a.y > .5f ? b.y : c.y;
                v.z = a.z > .5f ? b.z : c.z;
                v.w = a.w > .5f ? b.w : c.w;
            } else v = a.w > .5f ? b : c;
            break;
        }
        case 88: {
            RS8Color c = rs8_ps_arg(r, i->src[2]);
            v.x = a.x >= 0.f ? b.x : c.x;
            v.y = a.y >= 0.f ? b.y : c.y;
            v.z = a.z >= 0.f ? b.z : c.z;
            v.w = a.w >= 0.f ? b.w : c.w;
            break;
        }
        case 89: {
            PS_SHARED const float *matrix = m->map[i->dst & 255].bump;
            v.x += matrix[0] * b.x + matrix[2] * b.y;
            v.y += matrix[1] * b.x + matrix[3] * b.y;
            break;
        }
        }
    }
    unsigned shift = i->dst >> 24;
    if (shift) v *= shift == 1 ? 2.f : shift == 2 ? 4.f : shift == 3 ? 8.f :
                    shift == 13 ? .125f : shift == 14 ? .25f : .5f;
    if (i->dst & 0x100000u) return PS_LIMIT(v, 0.f, 1.f);
    return rs8_ps1_limit(v, m->cubes);
}

static inline void rs8_ps_put(PS_LOCAL RS8Color *r, unsigned dst, RS8Color v)
{
    PS_LOCAL RS8Color *d = r + (dst & 255);
    if (dst & 0x10000u) d->x = v.x;
    if (dst & 0x20000u) d->y = v.y;
    if (dst & 0x40000u) d->z = v.z;
    if (dst & 0x80000u) d->w = v.w;
}

static inline void rs8_ps_arithmetic(PS_LOCAL RS8Color *r, PS_SHARED const RS8PSState *m,
                                     unsigned start, unsigned end)
{
    for (unsigned k = start; k < end; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->program.inst + k;
        RS8Color v = rs8_ps_alu(r, i, m);
        if (k + 1 < end && (i[1].op & 0x40000000u)) {
            RS8Color paired = rs8_ps_alu(r, i + 1, m);
            rs8_ps_put(r, i[1].dst, paired);
            ++k;
        }
        rs8_ps_put(r, i->dst, v);
    }
}

// Direct3D face order +X, -X, +Y, -Y, +Z, -Z. Positive V is down.
static inline unsigned rs8_ps_cube(RS8Color t, PS_LOCAL RS8UV *st)
{
    float x = PS_ABS(t.x), y = PS_ABS(t.y), z = PS_ABS(t.z);
    float major;
    unsigned face;
    if (x >= y && x >= z) {
        major = x;
        face = t.x < 0 ? 1 : 0;
        st->x = t.x < 0 ? t.z : -t.z;
        st->y = -t.y;
    } else if (y >= z) {
        major = y;
        face = t.y < 0 ? 3 : 2;
        st->x = t.x;
        st->y = t.y < 0 ? -t.z : t.z;
    } else {
        major = z;
        face = t.z < 0 ? 5 : 4;
        st->x = t.z < 0 ? -t.x : t.x;
        st->y = -t.y;
    }
    if (major > 0) *st /= major;
    *st = (*st + 1.f) * .5f;
    return face;
}

// Project both direction gradients onto the face chosen by this lane.
// Subtracting UVs on different faces would see a whole texture at a seam.
// Differentiating (minor / abs(major) + 1) / 2 keeps a radial change
// from spuriously selecting a smaller mip level.
static inline RS8UV rs8_cube_step(unsigned side, RS8Color t, RS8UV uv, RS8Color d)
{
    PS_MATH
    float major = PS_ABS(t[side >> 1]);
    RS8UV step = {0.f, 0.f};
    if (!(major > 1.e-25f)) return step;
    float sign = side & 1 ? -1.f : 1.f;
    step.x = side < 2 ? -sign * d.z : side < 4 ? d.x : sign * d.x;
    step.y = side < 2 || side >= 4 ? -d.y : sign * d.z;
    float dm = sign * d[side >> 1];
    return (step * .5f - (uv - .5f) * dm) / major;
}

static inline RS8Color rs8_cube_gradient(unsigned side, RS8Color t, RS8UV uv, RS8Color dx, RS8Color dy)
{
    RS8Color g;
    g.xy = rs8_cube_step(side, t, uv, dx);
    g.zw = rs8_cube_step(side, t, uv, dy);
    return g;
}

static inline float rs8_map_lod(PS_SHARED const RS8PSMap *m, RS8Color g)
{
    PS_MATH
    RS8UV size = {(float)m->face[0].width, (float)m->face[0].height};
    RS8UV dx = g.xy * size, dy = g.zw * size;
    float x = dx.x*dx.x + dx.y*dx.y, y = dy.x*dy.x + dy.y*dy.y;
    return rs8_footprint_lod(x > y ? x : y);
}

// Fixed stages 6 and 7 follow the same layout as the upper ps_2_0
// samplers. A dependent read from stage 5 crosses that boundary.
static inline PS_SHARED const RS8PSMap *rs8_fixed_map(PS_SHARED const RS8PSState *m, unsigned unit)
{
    return unit < 6 ? m->map + unit : ((PS_SHARED const RS8PS20State *)m)->extra + (unit - 6);
}

// A legacy tex instruction or an unmodified cascade stage samples the
// interpolated direction. Dependent instructions may replace it entirely.
static inline int rs8_direct_cube(PS_SHARED const RS8PSState *m, unsigned j)
{
    if (!(m->cubes & (1u << j))) return 0;
    if (!m->program.count)
        return !j || (rs8_fixed_map(m, j-1)->stage.color != 22 && rs8_fixed_map(m, j-1)->stage.color != 23);
    for (unsigned k = 0; k < m->program.addressing; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->program.inst + k;
        if (i->op == 66 && (i->dst & 255) == j + 2) return 1;
    }
    return 0;
}

static inline float rs8_direction_lod(PS_SHARED const RS8PSMap *m, RS8Color t, RS8Color dx, RS8Color dy,
                                       PS_LOCAL RS8Color *g)
{
    RS8UV uv;
    unsigned side = rs8_ps_cube(t, &uv);
    *g = rs8_cube_gradient(side, t, uv, dx, dy);
    return rs8_map_lod(m, *g);
}

static inline RS8Color rs8_legacy_sample(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *s,
                                         int cube, RS8Color t, float lod, RS8Color g, float light)
{
    PS_MATH
    RS8UV uv = t.xy;
    unsigned face = cube ? rs8_ps_cube(t, &uv) : 0;
    return rs8_ps_filter(ram, s, face, uv, t.z, lod, g, 0.f) * light;
}

static inline float rs8_dependent_lod(PS_SHARED const RS8PSMap *s, int cube, RS8Color t,
                                       RS8Color x, RS8Color y, PS_LOCAL RS8Color *g)
{
    PS_MATH
    RS8Color dx = x - t, dy = y - t;
    if (cube) return rs8_direction_lod(s, t, dx, dy, g);
    g->xy = dx.xy;
    g->zw = dy.xy;
    return s->depth ? rs8_volume_lod(s, g, dx.z, dy.z) : rs8_map_lod(s, *g);
}

static inline RS8Color rs8_bump_coord(PS_SHARED const RS8PSMap *s, RS8Color coordinate, RS8Color t)
{
    PS_MATH
    coordinate.x += t.x * s->bump[0] + t.y * s->bump[2];
    coordinate.y += t.x * s->bump[1] + t.y * s->bump[3];
    return coordinate;
}

// Indexed and projected draws use the same texture cascade. Stages
// 4..7 use the upper LOD vector. A bump changes only
// the next address. Sample both helper lanes with the original filter
// and measure their displaced coordinates before cube/volume filtering.
static inline int rs8_ps_cascade(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                 PS_LOCAL RS8Color *tc, RS8Color lod, PS_LOCAL const RS8Color *grad, RS8Color high,
                                 PS_LOCAL RS8Color *src, RS8Color secondary,
                                 PS_LOCAL const RS8Color *across, PS_LOCAL const RS8Color *down)
{
    PS_MATH
    RS8Color result = *src, temp = PS_SPLAT(0.f), bump_grad = PS_SPLAT(0.f);
    unsigned pre = 0;
    float light = 1.f, bump_lod = 0.f;
    int displaced = 0;
    for (unsigned j = 0; j < m->program.addressing; ++j) {
        PS_SHARED const RS8PSMap *s = rs8_fixed_map(m, j);
        int cube = m->cubes & (1u << j);
        RS8Color g = displaced ? bump_grad : grad[j];
        float level = displaced ? bump_lod : j < 4 ? lod[j] : high[j-4];
        RS8Color t = rs8_legacy_sample(ram, s, cube, tc[j], level, g, 1.f);
        t.xyz *= light;
        light = 1.f;
        displaced = 0;
        unsigned op = s->stage.color;
        if (op == 22 || op == 23) {
            tc[j+1] = rs8_bump_coord(s, tc[j+1], t);
            if (across && (m->legacy_steps & (1u << j))) {
                RS8Color x = rs8_legacy_sample(ram, s, cube, across[j], level, g, 1.f);
                RS8Color y = rs8_legacy_sample(ram, s, cube, down[j], level, g, 1.f);
                x = rs8_bump_coord(s, across[j+1], x);
                y = rs8_bump_coord(s, down[j+1], y);
                bump_lod = rs8_dependent_lod(rs8_fixed_map(m, j+1), m->cubes & (2u << j), tc[j+1], x, y, &bump_grad);
                displaced = 1;
            }
            if (op == 23) light = PS_LIMIT(t * s->bump[4] + s->bump[5], 0.f, 1.f).z;
        } else result = rs8_cascade(s->stage, m->constants[0], *src, result, t, secondary, &temp,
                                      s->face[0].levels ? pre : 0u);
        pre = rs8_premod(s->stage);
    }
    *src = result;
    return true;
}

// A dependent address may use a modified register, three matrix rows
// or a reflected eye vector. Evaluate it identically in each active lane.
typedef struct { RS8Color t[4]; } RS8LegacyCoords;
typedef struct { RS8Color r[6], normal; } RS8LegacyRegisters;

static inline RS8Color rs8_legacy_coord(PS_SHARED const RS8PSInstruction *i, PS_SHARED const RS8PSMap *s,
                                        unsigned j, unsigned row, PS_LOCAL const RS8Color *tc,
                                        PS_LOCAL const RS8Color *r, PS_LOCAL RS8Color *normal,
                                        RS8Color eye, PS_LOCAL float *light)
{
    PS_MATH
    RS8Color tex = tc[j];
    unsigned op = i->op;
    *light = 1.f;
    if (op == 64) {
        tex.w = 1.f;
        return PS_LIMIT(tex, 0.f, 1.f);
    }
    if (op == 66) return tex;
    // The decoder restricts the first source to an earlier t register.
    RS8Color arg = rs8_ps_arg(r, i->src[0]);
    if (op == 67 || op == 68) {
        tex.x += arg.x * s->bump[0] + arg.y * s->bump[2];
        tex.y += arg.x * s->bump[1] + arg.y * s->bump[3];
        if (op == 68) *light = arg.z * s->bump[4] + s->bump[5];
    } else if (op == 69) tex.xy = arg.wx;
    else if (op == 70) tex.xy = arg.yz;
    else if (op == 82) tex = arg;
    else if (op == 83 || op == 85) {
        float u = rs8_ps_dot(tex, arg);
        if (op == 85) return PS_SPLAT(u);
        tex = PS_SPLAT(0.f);
        tex.x = u;
    } else {
        (*normal)[row] = rs8_ps_dot(tex, arg);
        tex = *normal;
        if (op == 86) tex.w = 1.f;
        if (op == 76 || op == 77) {
            if (op == 77) {
                eye.x = tc[j - 2].w;
                eye.y = tc[j - 1].w;
                eye.z = tc[j].w;
                eye.w = 0.f;
            }
            float norm = rs8_ps_dot(tex, tex);
            if (norm > 1.e-20f) tex = (2.f * rs8_ps_dot(tex, eye) / norm) * tex - eye;
        }
    }
    return tex;
}

// Both the software rasterizer and native perspective varyings feed
// the same program. Texture instructions can modify later coordinates.
static inline int rs8_ps_pixel_lanes(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                               PS_LOCAL RS8Color *tc, RS8Color lod, PS_LOCAL const RS8Color *grad,
                               PS_LOCAL RS8Color *src, RS8Color secondary, PS_LOCAL float *depth,
                               PS_LOCAL const RS8LegacyCoords *adj)
{
    PS_MATH
    RS8Color r[16];
    for (unsigned j = 0; j < 6; ++j) r[j] = PS_SPLAT(0.f);
    r[6] = PS_LIMIT(*src, 0.f, 1.f);
    r[7] = PS_LIMIT(secondary, 0.f, 1.f);
    for (unsigned j = 0; j < 8; ++j) r[8 + j] = m->constants[j];
    if (PS_DIRECT) {
        // Only the Metal variant selected after rs8_ps_direct_dxt5.
        // No dependent coordinates. Retain all ALU argument modifiers,
        // masks, shifts, saturation and zero-initialised components.
        unsigned end = m->program.addressing;
        if (end == 2) {
            RS8Color kill = tc[(m->program.inst[1].dst & 255) - 2];
            if (kill.x < 0 || kill.y < 0 || kill.z < 0) return false;
        }
        RS8Color tex = tc[0];
        if (!rs8_sample_valid(tex, 0)) return false;
        r[2] = PS_FILTER(ram, m->map, 0, tex.xy, lod.x, grad[0], 0.f);
        PS_SHARED const RS8PSInstruction *i = m->program.inst + end;
        rs8_ps_put(r, i->dst, rs8_ps_alu(r, i, m));
        *src = PS_LIMIT(r[0], 0.f, 1.f);
        return true;
    }
    if (!m->program.count) {
        RS8Color high = PS_SPLAT(0.f);
        return rs8_ps_cascade(ram, m, tc, lod, grad, high, src, secondary,
                              adj ? adj[0].t : 0, adj ? adj[1].t : 0);
    }
    RS8Color normal = PS_SPLAT(0.f);
    RS8LegacyRegisters other[2];
    if (adj) for (unsigned l = 0; l < 2; ++l) {
        other[l].normal = PS_SPLAT(0.f);
        for (unsigned j = 0; j < 6; ++j) other[l].r[j] = PS_SPLAT(0.f);
    }
    unsigned row = 0;
    for (unsigned k = 0; k < m->program.addressing; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->program.inst + k;
        unsigned op = i->op, target = i->dst & 255, j = target - 2;
        if (op == 65) {
            if (tc[j].x < 0 || tc[j].y < 0 || tc[j].z < 0) return false;
            continue;
        }
        PS_SHARED const RS8PSMap *s = m->map + j;
        RS8Color eye = op == 76 ? rs8_ps_arg(r, i->src[1]) : PS_SPLAT(0.f);
        float light, factor[2];
        RS8Color tex = rs8_legacy_coord(i, s, j, row, tc, r, &normal, eye, &light);
        unsigned steps = adj ? m->legacy_steps >> k : 0;
        RS8Color at[2];
        if (steps) for (unsigned l = 0; l < 2; ++l)
            at[l] = rs8_legacy_coord(i, s, j, row, adj[l].t, other[l].r, &other[l].normal, eye, factor+l);
        if (op == 71 || op == 73) {
            ++row;
            continue;
        }
        row = 0;
        if (op == 84) {
            float z = normal.y == 0.f ? 1.f : normal.x / normal.y;
            *depth = z > 0.f ? (z < 1.f ? z : 1.f) : 0.f;
            continue;
        }
        if (op == 64 || op == 85 || op == 86) {
            r[target] = tex;
            if (steps > 1) for (unsigned l = 0; l < 2; ++l) other[l].r[target] = at[l];
            continue;
        }
        int cube = (m->cubes >> j) & 1, xyz = rs8_sample_z(s, cube);
        if (!rs8_sample_valid(tex, xyz)) return false;
        if (steps) for (unsigned l = 0; l < 2; ++l)
            if (!rs8_sample_valid(at[l], xyz)) at[l] = tex;
        RS8Color g = grad[j];
        float level = steps & 1 ? rs8_dependent_lod(s, cube, tex, at[0], at[1], &g) : lod[j];
        r[target] = rs8_legacy_sample(ram, s, cube, tex, level, g, light);
        // Skip the extra reads after the last instruction needing a footprint.
        if (steps > 1) for (unsigned l = 0; l < 2; ++l)
            other[l].r[target] = rs8_legacy_sample(ram, s, cube, at[l], level, g, factor[l]);
    }
    rs8_ps_arithmetic(r, m, m->program.addressing, m->program.count);
    *src = PS_LIMIT(r[0], 0.f, 1.f);
    return true;
}

static inline int rs8_ps_pixel(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                               PS_LOCAL RS8Color *tc, RS8Color lod, PS_LOCAL const RS8Color *grad,
                               PS_LOCAL RS8Color *src, RS8Color secondary, PS_LOCAL float *depth)
{
    return rs8_ps_pixel_lanes(ram, m, tc, lod, grad, src, secondary, depth, 0);
}

)
// A projected triangle interpolates three corners. Indexed Metal draws
// supply the corresponding quad lanes directly from the rasterizer.
#ifndef PS_COORD_SOURCE
#define PS_COORD_TEMPLATE
#define PS_COORD_SOURCE PS_SHARED const RS8PSFace *
#endif
#include "pixel_math14.h"
#include "pixel_math20.h"
#undef PS_COORD_TEMPLATE
#undef PS_COORD_SOURCE
RS8_PIXEL_CODE(
// D3DTTFF_PROJECTED belongs to the stage, independently of the RHW
// used to interpolate the original vector. Form the denominator at
// the sample. A zero divisor follows the ps_1_4 projected-read rule.
static inline RS8Color rs8_project_texture(PS_SHARED const RS8PSState *m, unsigned j,
                                           RS8Color p, unsigned count)
{
    PS_MATH
    float q = count == 4 ? p.w : count == 3 ? p.z : p.y;
    RS8Color uv = q != 0.f ? PS_DIVIDE(p, q) : PS_SPLAT(0.f);
    if (count < 4) uv.z = 0.f;
    if (count < 3) uv.y = 0.f;
    // COUNT4 divides XY by W even for 2D. Keep the projected Z
    // available to legacy instructions such as TEXKILL.
    int xyz = !(m->program.samples & (1u << j)) ||
              rs8_sample_z(rs8_fixed_map(m, j), m->cubes & (1u << j));
    if (!rs8_sample_valid(uv, xyz)) uv = PS_SPLAT(0.f);
    uv.w = 1.f;
    return uv;
}

static inline int rs8_ps_fragment_group(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                         PS_SHARED const RS8PSFace *f, RS8Color weights, RS8Color helper,
                                         PS_LOCAL RS8Color *src, RS8Color secondary,
                                         int perspective, RS8Color step, PS_LOCAL float *depth, unsigned phase)
{
    PS_MATH
    if (!PS_DIRECT && m->program.phase14 && m->program.count)
        return rs8_ps14_fragment(ram, m, f, weights, src, secondary, perspective, step, depth, phase);
    RS8Color tc[8], grad[8];
    RS8Color lod = f->lod;
    RS8Color high = PS_SPLAT(0.f);
    int wide = !PS_DIRECT && m->program.phase14;
    for (unsigned j = 0; j < (wide ? m->program.addressing : 4u); ++j) {
        tc[j] = rs8_ps14_coord(f, j, weights, perspective, step, 0);
        grad[j] = PS_SPLAT(0.f);
        unsigned count = (m->projection >> (3*j)) & 7u;
        int cube = !PS_DIRECT && rs8_direct_cube(m, j);
        if (!PS_DIRECT && (count || cube)) {
            PS_SHARED const RS8PSMap *map = rs8_fixed_map(m, j);
            if (count) tc[j] = rs8_project_texture(m, j, tc[j], count);
            // Divide the neighbours before measuring the footprint:
            // q may vary even for a triangle with constant RHW.
            if ((m->program.samples & (1u << j)) && rs8_ps14_vary(map)) {
                // Keep the sample at this pixel. In coarse mode project
                // the anchor and both neighbours of its group separately.
                int coarse = count && rs8_mip_extent(map->sampling);
                RS8Color origin = coarse ? helper : weights;
                RS8Color center = coarse ?
                    rs8_project_texture(m, j, rs8_ps14_coord(f, j, origin, perspective, step, 0), count) : tc[j];
                RS8Color dx = rs8_ps14_coord(f, j, origin, perspective, step, 1);
                RS8Color dy = rs8_ps14_coord(f, j, origin, perspective, step, 2);
                if (count) {
                    dx = rs8_project_texture(m, j, dx, count);
                    dy = rs8_project_texture(m, j, dy, count);
                }
                float level;
                if (cube)
                    level = rs8_direction_lod(map, tc[j], dx - tc[j], dy - tc[j], grad + j);
                else {
                    RS8Color axes = {1.f, 0.f, 0.f, 1.f};
                    level = rs8_ps_lod(map, axes, center, dx, dy, grad + j);
                }
                if (j < 4) lod[j] = level;
                else high[j-4] = level;
            }
            continue;
        }
        if (m->program.samples & (1u << j)) {
            PS_SHARED const RS8PSMap *map = rs8_fixed_map(m, j);
            int aniso = !PS_DIRECT && PS_MIN_FILTER(map->stage) > 3;
            if ((wide || perspective || (aniso && map->depth)) && rs8_ps14_vary(map)) {
                float level = rs8_ps_lod(map, step, f->v[0].t[j], f->v[1].t[j], f->v[2].t[j], grad + j);
                if (j < 4) lod[j] = level;
                else high[j-4] = level;
            } else if (aniso)
                grad[j] = rs8_quad_gradient(step, f->v[0].t[j].xy, f->v[1].t[j].xy, f->v[2].t[j].xy);
        }
    }
    lod.x = rs8_mip_lod(m->map[0].stage.v, lod.x, phase);
    lod.y = rs8_mip_lod(m->map[1].stage.v, lod.y, phase);
    if (wide) {
        if (!m->legacy_steps) return rs8_ps_cascade(ram, m, tc, lod, grad, high, src, secondary, 0, 0);
        RS8Color adjacent[2][8];
        for (unsigned j = 0; j < m->program.addressing; ++j) {
            if (!((m->legacy_steps | (m->legacy_steps << 1)) & (1u << j))) continue;
            unsigned count = (m->projection >> (3*j)) & 7u;
            for (unsigned l = 0; l < 2; ++l) {
                RS8Color t = rs8_ps14_coord(f, j, weights, perspective, step, l+1);
                adjacent[l][j] = count ? rs8_project_texture(m, j, t, count) : t;
            }
        }
        return rs8_ps_cascade(ram, m, tc, lod, grad, high, src, secondary, adjacent[0], adjacent[1]);
    }
    if (!PS_DIRECT && m->legacy_steps) {
        RS8LegacyCoords adj[2];
        for (unsigned j = 0; j < 4; ++j) {
            unsigned count = (m->projection >> (3*j)) & 7u;
            for (unsigned l = 0; l < 2; ++l) {
                RS8Color t = rs8_ps14_coord(f, j, weights, perspective, step, l+1);
                adj[l].t[j] = count ? rs8_project_texture(m, j, t, count) : t;
            }
        }
        return rs8_ps_pixel_lanes(ram, m, tc, lod, grad, src, secondary, depth, adj);
    }
    return rs8_ps_pixel(ram, m, tc, lod, grad, src, secondary, depth);
}

static inline int rs8_ps_fragment_at(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                      PS_SHARED const RS8PSFace *f, RS8Color weights,
                                      PS_LOCAL RS8Color *src, RS8Color secondary,
                                      int perspective, RS8Color step, PS_LOCAL float *depth, unsigned phase)
{
    return rs8_ps_fragment_group(ram, m, f, weights, weights, src, secondary, perspective, step, depth, phase);
}

static inline int rs8_ps_fragment(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                   PS_SHARED const RS8PSFace *f, RS8Color weights,
                                   PS_LOCAL RS8Color *src, RS8Color secondary)
{
    float ignored = 0.f;
    return rs8_ps_fragment_at(ram, m, f, weights, src, secondary, false, PS_SPLAT(0.f), &ignored, 0);
}
)
#undef RS8_PIXEL_CODE
#undef PS_MIN_FILTER
#undef PS_DIVIDE
#undef PS_MATH
#undef PS_DIRECT
#undef PS_LOCAL
#undef PS_SHARED
#undef PS_SPLAT
#undef PS_LIMIT
#undef PS_ABS
#undef PS_FILTER
#undef PS_FILTER_MIP
#undef PS_RGBA
