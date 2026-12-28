// ps_2_0 and ps_2_b. Share math, register access, masks, texture projections and
// dependent reads between the scalar fallback and Metal. The sampler
// number, coordinate number and destination are independent.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef PS20_CALL
#define PS20_CALL(op) op##f
#define PS20_MIN __builtin_elementwise_min
#define PS20_MAX __builtin_elementwise_max
#define PS20_ABS __builtin_elementwise_abs
#define PS20_FLOOR __builtin_elementwise_floor
#endif
RS8_PIXEL_CODE(
typedef struct { RS8Color r[RS8_PS20_T]; } RS8PS20Lane;
typedef struct { RS8Color dx, dy, sx, sy; } RS8PS20Steps;

static inline RS8PS20Steps rs8_ps20_colors(RS8Color x, RS8Color y, RS8Color u, RS8Color v,
                                            float x1, float y1, float x2, float y2, float inverse,
                                            unsigned px, unsigned py)
{
    PS_MATH
    float a = (px & 1) ? -inverse : inverse, b = (py & 1) ? -inverse : inverse;
    RS8PS20Steps steps = {(x * y2 - y * y1) * a, (y * x1 - x * x2) * b,
                          (u * y2 - v * y1) * a, (v * x1 - u * x2) * b};
    return steps;
}

PS_COORD_TEMPLATE
static inline RS8Color rs8_ps20_arg(PS_SHARED const RS8PS20State *m, PS_COORD_SOURCE f,
                                     RS8Color w, int perspective, RS8Color step,
                                     PS_LOCAL const RS8PS20Lane *r, unsigned lane, unsigned token)
{
    unsigned n = token & 255;
    RS8Color c = n < RS8_PS20_T ? r[lane].r[n] : n < RS8_PS20_C ?
        rs8_ps14_coord(f, n - RS8_PS20_T, w, perspective, step, lane) : m->constants[n-RS8_PS20_C];
    unsigned sw = (token >> 16) & 255;
    if (sw != 228) {
        RS8Color t = {c[sw & 3], c[(sw >> 2) & 3], c[(sw >> 4) & 3], c[sw >> 6]};
        c = t;
    }
    return token & 0x01000000u ? -c : c;
}

static inline void rs8_ps20_put(PS_LOCAL RS8PS20Lane *r, unsigned dst, RS8Color v)
{
    if (dst & 0x100000u) v = PS_LIMIT(v, 0.f, 1.f);
    for (unsigned i = 0; i < 4; ++i)
        if (dst & (0x10000u << i)) r->r[dst & 255][i] = v[i];
}

static inline RS8Color rs8_ps20_alu(unsigned op, RS8Color a, RS8Color b, RS8Color c)
{
    PS_MATH
    const float largest = 0x1.fffffep127f;
    switch (op) {
    case 1: return a;
    case 2: return a + b;
    case 3: return a - b;
    case 4: return a * b + c;
    case 5: return a * b;
    case 6: return PS_SPLAT(a.x == 0.f ? largest : 1.f / a.x);
    case 7: return PS_SPLAT(a.x == 0.f ? largest : 1.f / PS20_CALL(sqrt)(PS_ABS(a.x)));
    case 8: return PS_SPLAT(rs8_ps_dot(a, b));
    case 9: return PS_SPLAT(rs8_ps_dot(a, b) + a.w*b.w);
    case 10: return PS20_MIN(a, b);
    case 11: return PS20_MAX(a, b);
    case 14: return PS_SPLAT(PS20_CALL(exp2)(a.x));
    case 15: return PS_SPLAT(a.x == 0.f ? -largest : PS20_CALL(log2)(PS_ABS(a.x)));
    case 18: return a * b + (1.f - a) * c;
    case 19: return a - PS20_FLOOR(a);
    case 32: return PS_SPLAT(PS20_CALL(pow)(PS_ABS(a.x), b.x));
    case 33: return a.yzxw*b.zxyw - a.zxyw*b.yzxw;
    case 35: return PS20_ABS(a);
    case 36: {
        float norm = rs8_ps_dot(a, a);
        return a * (norm == 0.f ? largest : 1.f / PS20_CALL(sqrt)(norm));
    }
    case 37: {
        RS8Color t = {PS20_CALL(cos)(a.x), PS20_CALL(sin)(a.x), 0.f, 0.f};
        return t;
    }
    case 88:
        for (unsigned j = 0; j < 4; ++j) a[j] = a[j] >= 0.f ? b[j] : c[j];
        return a;
    case 90: return PS_SPLAT(a.x*b.x + a.y*b.y + c.x);
    default: return PS_SPLAT(0.f);
    }
}

// Read all lanes before updating any destination, including texld r0,r0,sN.
// When no later dependent read needs a footprint, evaluate the adjacent
// coordinates for mip selection without executing adjacent shaders.
PS_COORD_TEMPLATE
static inline void rs8_ps20_tex(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                 PS_COORD_SOURCE f, RS8Color w, int perspective, RS8Color step,
                                 PS_LOCAL RS8PS20Lane *r, unsigned lanes, PS_SHARED const RS8PSInstruction *i)
{
    PS_MATH
    unsigned unit = i->src[1], control = i->op >> 16;
    PS_SHARED const RS8PSMap *s = unit < 6 ? m->base.map + unit : m->extra + (unit - 6);
    int vary = rs8_ps14_vary(s);
    RS8UV uv[3];
    float z[3];
    unsigned side[3] = {0,0,0};
    float bias[3] = {0.f,0.f,0.f};
    for (unsigned j = 0; j < (vary ? 3u : lanes); ++j) {
        RS8Color t = rs8_ps20_arg(m, f, w, perspective, step, r, j, i->src[0]);
        if (control == 1) t = t.w != 0.f ? PS_DIVIDE(t, t.w) : PS_SPLAT(0.f);
        if (control == 2) bias[j] = t.w;
        if (!(PS_ABS(t.x) <= 1.e30f && PS_ABS(t.y) <= 1.e30f && PS_ABS(t.z) <= 1.e30f))
            t = PS_SPLAT(0.f);
        uv[j] = t.xy;
        z[j] = t.z;
        if (m->base.cubes & (1u << unit)) side[j] = rs8_ps_cube(t, uv + j);
    }
    float lod = 0.f;
    RS8Color g = PS_SPLAT(0.f);
    if (vary) {
        RS8UV size = {(float)s->face[0].width, (float)s->face[0].height};
        RS8UV dx = (uv[1] - uv[0]) * size, dy = (uv[2] - uv[0]) * size;
        float x = dx.x*dx.x + dx.y*dx.y, y = dy.x*dy.x + dy.y*dy.y, square = x > y ? x : y;
        // TEXLDB adds the bias before clamping, including magnification.
        lod = rs8_footprint_lod(square);
        if (s->depth || PS_MIN_FILTER(s->stage) > 3) {
            g.xy = uv[1] - uv[0];
            g.zw = uv[2] - uv[0];
            if (s->depth) lod = rs8_volume_lod(s, g, z[1]-z[0], z[2]-z[0]);
        }
    }
    for (unsigned j = 0; j < lanes; ++j)
        rs8_ps20_put(r + j, i->dst, rs8_ps_filter(ram, s, side[j], uv[j], z[j], lod, g, bias[j]));
}

PS_COORD_TEMPLATE
static inline int rs8_ps20_shade(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                 PS_COORD_SOURCE f, RS8Color w, PS_LOCAL RS8Color *src,
                                 RS8Color secondary, int perspective, RS8Color step,
                                 PS_LOCAL float *depth, RS8PS20Steps colors, PS_LOCAL RS8Color *extra)
{
    PS_MATH
    RS8PS20Lane r[3];
    unsigned lanes = m->helpers ? 3u : 1u;
    for (unsigned j = 0; j < lanes; ++j) {
        for (unsigned k = 0; k < RS8_PS20_V; ++k) r[j].r[k] = PS_SPLAT(0.f);
        RS8Color c = *src, s = secondary;
        if (j == 1) { c += colors.dx; s += colors.sx; }
        if (j == 2) { c += colors.dy; s += colors.sy; }
        r[j].r[RS8_PS20_V] = PS_LIMIT(c, 0.f, 1.f);
        r[j].r[RS8_PS20_V+1] = PS_LIMIT(s, 0.f, 1.f);
    }
    for (unsigned k = 0; k < m->base.program.count; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->inst + k;
        unsigned op = i->op & 65535;
        if (op == 65) {
            RS8Color a = rs8_ps20_arg(m, f, w, perspective, step, r, 0, (i->dst & 255) | 0xe40000u);
            if (a.x < 0.f || a.y < 0.f || a.z < 0.f || a.w < 0.f) return 0;
        } else if (op == 66) {
            rs8_ps20_tex(ram, m, f, w, perspective, step, r, lanes, i);
        } else if ((i->dst & 255) >= RS8_PS20_T) {
            // Extra colours are never sources or texture coordinates.
            // Capture the value now in case its source is reused later.
            unsigned slot = (i->dst & 255) - RS8_PS20_T;
            if (extra && slot < 3)
                extra[slot] = PS_LIMIT(rs8_ps20_arg(m, f, w, perspective, step, r, 0, i->src[0]), 0.f, 1.f);
        } else for (unsigned j = 0; j < lanes; ++j) {
            RS8Color a = rs8_ps20_arg(m, f, w, perspective, step, r, j, i->src[0]);
            RS8Color b = rs8_ps20_arg(m, f, w, perspective, step, r, j, i->src[1]);
            RS8Color v;
            if (op >= 20 && op <= 24) {
                unsigned rows = op == 24 ? 2 : op == 20 || op == 22 ? 4 : 3;
                v = PS_SPLAT(0.f);
                for (unsigned n = 0; n < rows; ++n) {
                    if (n) b = rs8_ps20_arg(m, f, w, perspective, step, r, j, i->src[1] + n);
                    v[n] = rs8_ps_dot(a, b) + (op <= 21 ? a.w * b.w : 0.f);
                }
            } else {
                RS8Color c = rs8_ps20_arg(m, f, w, perspective, step, r, j, i->src[2]);
                v = rs8_ps20_alu(op, a, b, c);
            }
            rs8_ps20_put(r + j, i->dst, v);
        }
    }
    *src = PS_LIMIT(r[0].r[RS8_PS20_COLOR], 0.f, 1.f);
    if (m->base.program.writes_depth) *depth = PS_LIMIT(r[0].r[RS8_PS20_DEPTH], 0.f, 1.f).x;
    return 1;
}

PS_COORD_TEMPLATE
static inline int rs8_ps20_fragment(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                    PS_COORD_SOURCE f, RS8Color w, PS_LOCAL RS8Color *src,
                                    RS8Color secondary, int perspective, RS8Color step,
                                    PS_LOCAL float *depth, RS8PS20Steps colors)
{
    return rs8_ps20_shade(ram, m, f, w, src, secondary, perspective, step, depth, colors, 0);
}
)
#undef PS20_CALL
#undef PS20_MIN
#undef PS20_MAX
#undef PS20_ABS
#undef PS20_FLOOR
