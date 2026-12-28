// ps_2_0 through ps_3_0. Share math, register access, texture projections and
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
typedef struct { RS8Color r[RS8_PS20_T]; unsigned p0, hidden, written; } RS8PS20Lane;
// Each lane keeps one bit per varying branch or call, followed by
// four independent bits for lanes that broke out of a repeat. A bit
// can be cleared only by the matching merge point.
static inline unsigned rs8_ps20_join(PS_LOCAL RS8PS20Lane *r, unsigned lanes,
                                     unsigned bit, unsigned toggle)
{
    unsigned live = 0;
    for (unsigned j = 0; j < lanes; ++j) {
        if (toggle & (1u << j)) r[j].hidden ^= bit;
        else r[j].hidden &= ~bit;
        if (!r[j].hidden) live |= 1u << j;
    }
    return live;
}
typedef struct {
    RS8Color dx, dy, sx, sy;
    RS8UV corner;
    unsigned phase;
    RS8Color origin;
    RS8Color dxy, sxy, interior;
} RS8PS20Steps;
typedef struct { RS8Color steps; RS8UV corner; int index; RS8Color interior; } RS8PS20Grid;

static inline RS8PS20Steps rs8_ps20_colors(RS8Color x, RS8Color y, RS8Color u, RS8Color v,
                                            float x1, float y1, float x2, float y2, float inverse,
                                            unsigned px, unsigned py)
{
    PS_MATH
    float a = (px & 1) ? -inverse : inverse, b = (py & 1) ? -inverse : inverse;
    RS8PS20Steps steps = {(x * y2 - y * y1) * a, (y * x1 - x * x2) * b,
                          (u * y2 - v * y1) * a, (v * x1 - u * x2) * b,
                          {0.f, 0.f}, (px & 1) | ((py & 1) << 1), PS_SPLAT(0.f),
                          PS_SPLAT(0.f), PS_SPLAT(0.f), PS_SPLAT(0.f)};
    steps.dxy = steps.dx + steps.dy;
    steps.sxy = steps.sx + steps.sy;
    return steps;
}

// With varying W the fourth helper is not the sum of two first
// differences. Keep the independent, affine fog ramp on secondary.a.
static inline void rs8_ps20_perspective(PS_LOCAL RS8PS20Steps *p, RS8Color step, int fog,
                                        RS8Color x, RS8Color y, RS8Color u, RS8Color v)
{
    PS_MATH
    p->dx = x * step.x + y * step.y;
    p->dy = x * step.z + y * step.w;
    p->dxy = x * p->corner.x + y * p->corner.y;
    RS8Color a = u * step.x + v * step.y;
    RS8Color b = u * step.z + v * step.w;
    RS8Color c = u * p->corner.x + v * p->corner.y;
    if (fog) {
        a.w = p->sx.w;
        b.w = p->sy.w;
        c.w = p->sxy.w;
    }
    p->sx = a;
    p->sy = b;
    p->sxy = c;
}

PS_COORD_TEMPLATE
static inline RS8Color rs8_ps20_coord(PS_SHARED const RS8PS20State *m, PS_COORD_SOURCE f, unsigned unit,
                                       RS8Color w, int perspective, RS8Color step, unsigned lane,
                                       RS8Color interior)
{
    // Non-centroid attributes (including the other components of a
    // packed register) use the pixel centre. Use the centre gradients
    // for helper lanes, including where a neighbour has no coverage.
    if (interior.w != 0.f) {
        unsigned mask = (m->centroid[unit >> 3] >> (4 * (unit & 7))) & 15;
        if (mask) {
            RS8Color a = rs8_ps14_coord(f, unit, interior, perspective, step, lane);
            if (mask == 15) return a;
            RS8Color b = rs8_ps14_coord(f, unit, w, perspective, step, lane);
            for (unsigned j = 0; j < 4; ++j) if (mask & (1u << j)) b[j] = a[j];
            return b;
        }
    }
    return rs8_ps14_coord(f, unit, w, perspective, step, lane);
}

PS_COORD_TEMPLATE
static inline RS8Color rs8_ps20_arg(PS_SHARED const RS8PS20State *m, PS_COORD_SOURCE f,
                                     RS8Color w, int perspective, RS8PS20Grid grid,
                                     PS_LOCAL const RS8PS20Lane *r, unsigned lane, unsigned token)
{
    unsigned n = token & 511;
    RS8Color step = grid.steps;
    if (lane == 3) step.xy = grid.corner;
    RS8Color c;
    if (m->base.model20 == 2 && n >= RS8_PS20_V) {
        if (n < RS8_PS20_C) {
            int index = (int)n - RS8_PS20_V + ((token & RS8_PS30_REL) ? grid.index : 0);
            c = (unsigned)index < RS8_PS30_INPUTS ?
                rs8_ps20_coord(m, f, (unsigned)index, w, perspective, step, lane, grid.interior) : PS_SPLAT(0.f);
        } else if (n >= RS8_PS30_POS) c = r[lane].r[RS8_PS20_V + n - RS8_PS30_POS];
        else if (n < RS8_PS20_C + RS8_PS20_CONSTANTS) c = m->constants[n - RS8_PS20_C];
        else c = m->high[n - RS8_PS20_C - RS8_PS20_CONSTANTS];
    } else c = n < RS8_PS20_T ? r[lane].r[n] : n < RS8_PS20_C ?
        rs8_ps20_coord(m, f, n - RS8_PS20_T, w, perspective, step, lane, grid.interior) : m->constants[n-RS8_PS20_C];
    unsigned sw = (token >> 16) & 255;
    if (sw != 228) {
        RS8Color t = {c[sw & 3], c[(sw >> 2) & 3], c[(sw >> 4) & 3], c[sw >> 6]};
        c = t;
    }
    unsigned mod = token >> 24;
    if (mod >= 11) c = PS20_ABS(c);
    return mod == 1 || mod == 12 ? -c : c;
}

static inline unsigned rs8_ps20_mask(unsigned dst, unsigned op, unsigned p0)
{
    unsigned pred = op >> 20, sw = pred & 7;
    if (!sw) return dst;
    if (pred & 8) p0 ^= 15;
    unsigned mask = sw == 5 ? p0 : ((p0 >> (sw - 1)) & 1) * 15;
    return dst & ~((15 ^ mask) << 16);
}

static inline unsigned rs8_ps20_compare(unsigned op, RS8Color a, RS8Color b)
{
    unsigned bits = 0;
    for (unsigned j = 0; j < 4; ++j) {
        unsigned pass = op == 1 ? a[j] > b[j] : op == 2 ? a[j] == b[j] :
                        op == 3 ? a[j] >= b[j] : op == 4 ? a[j] < b[j] :
                        op == 5 ? a[j] != b[j] : a[j] <= b[j];
        bits |= pass << j;
    }
    return bits;
}

static inline void rs8_ps20_put(PS_LOCAL RS8PS20Lane *r, unsigned dst, RS8Color v,
                                 PS_LOCAL RS8Color *extra)
{
    if (!(dst & 0xf0000u)) return;
    unsigned reg = dst & 255;
    if (reg >= RS8_PS20_T) {
        // Only lane zero writes to the additional render targets. Their
        // write-only registers are separate from the SM2 texture inputs.
        unsigned slot = reg - RS8_PS20_T;
        if (!extra || slot >= 3) return;
        r->written |= 2u << slot;
        if (dst & 0x100000u) v = PS_LIMIT(v, 0.f, 1.f);
        for (unsigned i = 0; i < 4; ++i)
            if (dst & (0x10000u << i)) extra[slot][i] = v[i];
        return;
    }
    if (reg == RS8_PS20_COLOR) r->written |= 1u;
    if (dst & 0x100000u) v = PS_LIMIT(v, 0.f, 1.f);
    for (unsigned i = 0; i < 4; ++i)
        if (dst & (0x10000u << i)) r->r[reg][i] = v[i];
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

// Project caller-provided cubemap gradients onto the face chosen by t.
// Differentiating (minor / abs(major) + 1) / 2 keeps a radial change
// from spuriously selecting a smaller mip level.
static inline RS8UV rs8_ps20_cube_step(unsigned side, RS8Color t, RS8UV uv, RS8Color d)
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

// Resolve coordinates before any write. Both texld r0,r0,sN and
// derivatives of a dependent lookup can otherwise see a newer lane.
PS_COORD_TEMPLATE
static inline void rs8_ps20_tex(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                 PS_COORD_SOURCE f, RS8Color w, int perspective, RS8PS20Grid grid,
                                 PS_LOCAL RS8PS20Lane *r, unsigned lanes, PS_SHARED const RS8PSInstruction *i,
                                 PS_LOCAL RS8Color *extra)
{
    PS_MATH
    int gradients = (i->op & 65535) == 93, level = (i->op & 65535) == 95;
    unsigned unit = gradients ? (i->dst >> 8) & 15 : i->src[1], control = (i->op >> 16) & 3;
    PS_SHARED const RS8PSMap *s = unit < 6 ? m->base.map + unit : m->extra + (unit - 6);
    int vary = !level && rs8_ps14_vary(s), cube = (m->base.cubes >> unit) & 1;
    RS8UV uv[4];
    RS8Color coord[4];
    unsigned side[4] = {0,0,0,0};
    unsigned n = !gradients && vary && lanes < 3 ? 3u : lanes;
    for (unsigned j = 0; j < n; ++j) {
        RS8Color t = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[0]);
        if (control == 1) t = t.w != 0.f ? PS_DIVIDE(t, t.w) : PS_SPLAT(0.f);
        if (!(PS_ABS(t.x) <= 1.e30f && PS_ABS(t.y) <= 1.e30f && PS_ABS(t.z) <= 1.e30f))
            t = PS_SPLAT(0.f);
        coord[j] = t;
        uv[j] = t.xy;
        if (cube) side[j] = rs8_ps_cube(t, uv + j);
    }
    for (unsigned j = 0; j < lanes; ++j) {
        if (r[j].hidden) continue;
        float lod = level && PS_ABS(coord[j].w) <= 1.e30f ? coord[j].w : 0.f;
        RS8Color g = PS_SPLAT(0.f);
        if (vary) {
            float zx, zy;
            if (gradients) {
                RS8Color dx = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[1]);
                RS8Color dy = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[2]);
                g.xy = cube ? rs8_ps20_cube_step(side[j], coord[j], uv[j], dx) : dx.xy;
                g.zw = cube ? rs8_ps20_cube_step(side[j], coord[j], uv[j], dy) : dy.xy;
                zx = dx.z;
                zy = dy.z;
            } else {
                unsigned a = lanes == 4 ? j : 0;
                g.xy = uv[a ^ 1] - uv[a];
                g.zw = uv[a ^ 2] - uv[a];
                zx = coord[a ^ 1].z - coord[a].z;
                zy = coord[a ^ 2].z - coord[a].z;
            }
            if (s->depth) lod = rs8_volume_lod(s, g, zx, zy);
            else {
                RS8UV size = {(float)s->face[0].width, (float)s->face[0].height};
                RS8UV dx = g.xy * size, dy = g.zw * size;
                float x = dx.x*dx.x + dx.y*dx.y, y = dy.x*dy.x + dy.y*dy.y;
                lod = rs8_footprint_lod(x > y ? x : y);
            }
        }
        float bias = control == 2 ? coord[j].w : 0.f;
        RS8Color c = rs8_ps_filter(ram, s, side[j], uv[j], coord[j].z, lod, g, bias);
        unsigned sw = (i->dst >> 24) ^ 0xe4;
        if (sw != 0xe4) {
            RS8Color t = {c[sw & 3], c[(sw >> 2) & 3], c[(sw >> 4) & 3], c[sw >> 6]};
            c = t;
        }
        rs8_ps20_put(r + j, rs8_ps20_mask(i->dst, i->op, r[j].p0), c, j ? 0 : extra);
    }
}

PS_COORD_TEMPLATE
static inline int rs8_ps20_shade(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                 PS_COORD_SOURCE f, RS8Color w, PS_LOCAL RS8Color *src,
                                 RS8Color secondary, int perspective, RS8Color step,
                                 PS_LOCAL float *depth, RS8PS20Steps colors, PS_LOCAL RS8Color *extra,
                                 PS_LOCAL unsigned *written, unsigned floating)
{
    PS_MATH
    RS8PS20Lane r[4];
    RS8PS20Grid grid = {step, colors.corner, 0, colors.interior};
    int sm3 = m->base.model20 == 2;
    if (sm3 && extra) for (unsigned i = 0; i < 3; ++i) extra[i] = PS_SPLAT(0.f);
    unsigned lanes = (m->helpers & RS8_PS2A_QUAD) ? 4u : m->helpers ? 3u : 1u;
    for (unsigned j = 0; j < lanes; ++j) {
        r[j].p0 = r[j].hidden = r[j].written = 0;
        for (unsigned k = 0; k < RS8_PS20_V; ++k) r[j].r[k] = PS_SPLAT(0.f);
        if (sm3) {
            // Pixel centres in D3D9 are integer locations. Keep helper
            // positions in the same 2x2 quad as the current lane.
            RS8Color p = colors.origin;
            if (j & 1) p.x += (colors.phase & 1) ? -1.f : 1.f;
            if (j & 2) p.y += (colors.phase & 2) ? -1.f : 1.f;
            r[j].r[RS8_PS20_V+1] = PS_SPLAT(p.z);
            p.z = 0.f;
            p.w = 1.f;
            r[j].r[RS8_PS20_V] = p;
            continue;
        }
        RS8Color c = *src, s = secondary;
        if (j == 1) { c += colors.dx; s += colors.sx; }
        if (j == 2) { c += colors.dy; s += colors.sy; }
        if (j == 3) { c += colors.dxy; s += colors.sxy; }
        r[j].r[RS8_PS20_V] = PS_LIMIT(c, 0.f, 1.f);
        r[j].r[RS8_PS20_V+1] = PS_LIMIT(s, 0.f, 1.f);
    }
    // Visit both paths of a divergent branch. Inactive helpers retain
    // their values until reconvergence, including across nested calls.
    unsigned live = (1u << lanes) - 1u, varying = 0;
    unsigned calls = 0, loops = 0, pc = 0, executed = 0;
    unsigned back[RS8_PS2F_CALL], left[RS8_PS2F_REP];
    int saved[RS8_PS2F_REP], increment[RS8_PS2F_REP];
    while (pc < m->base.program.count) {
        if (++executed > (sm3 ? RS8_PS30_EXEC : RS8_PS2F_EXEC)) return 0;
        PS_SHARED const RS8PSInstruction *i = m->inst + pc++;
        unsigned op = i->op & 255;
        unsigned dynamic = i->op & RS8_PS2D_VARY;
        unsigned condition = 0;
        if (op == 41 || op == 45) {
            for (unsigned j = 0; j < lanes; ++j) if (live & (1u << j)) {
                RS8Color a = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[0]);
                RS8Color b = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[1]);
                condition |= (rs8_ps20_compare(i->op >> 16, a, b) & 1) << j;
            }
        } else if (op == 96 || (dynamic && (op == 26 || op == 40))) {
            unsigned selector = i->src[0];
            for (unsigned j = 0; j < lanes; ++j) {
                unsigned b = (r[j].p0 >> ((selector & 7) - 1)) ^ (selector >> 3);
                condition |= (b & 1) << j;
            }
            condition &= live;
        }
        if (op == 25 || op == 26) {
            if (dynamic ? condition : live && i->src[0]) {
                if (calls == RS8_PS2F_CALL) return 0;
                if (dynamic) {
                    if (varying == RS8_PS2D_DEPTH) return 0;
                    live = rs8_ps20_join(r, lanes, 1u << varying++, ~condition);
                }
                back[calls++] = pc | (dynamic ? 0x80000000u : 0u);
                pc = i->dst;
            }
        } else if (op == 28) {
            if (!calls) break;
            pc = back[--calls];
            if (pc & 0x80000000u) {
                pc &= 0x7fffffffu;
                if (!varying) return 0;
                live = rs8_ps20_join(r, lanes, 1u << --varying, 0);
            }
        } else if (op == 38) {
            if (!live || !i->src[0]) pc = i->dst;
            else {
                if (loops == RS8_PS2F_REP) return 0;
                left[loops] = i->src[0];
                saved[loops] = grid.index;
                increment[loops] = 0;
                if (i->op & RS8_PS30_LOOP) {
                    grid.index = (i->op >> 16) & 255;
                    increment[loops] = ((int)(i->op >> 24) ^ 128) - 128;
                }
                ++loops;
            }
        } else if (op == 39) {
            if (!loops) return 0;
            if (live && --left[loops - 1]) {
                grid.index += increment[loops - 1];
                pc = i->dst;
            } else {
                grid.index = saved[--loops];
                live = rs8_ps20_join(r, lanes, 1u << (RS8_PS2D_DEPTH + loops), 0);
            }
        } else if (dynamic && (op == 40 || op == 41)) {
            if (varying == RS8_PS2D_DEPTH) return 0;
            live = rs8_ps20_join(r, lanes, 1u << varying++, ~condition);
        } else if (dynamic && (op == 42 || op == 43)) {
            if (!varying) return 0;
            live = rs8_ps20_join(r, lanes, 1u << (varying - 1), op == 42 ? 15u : 0u);
            if (op == 43) --varying;
        } else if (op == 40 || op == 42) {
            if (!i->src[0]) pc = i->dst;
        } else if (op == 43) {
            continue;
        } else if (op == 44 || op == 45 || op == 96) {
            if (!loops) return 0;
            unsigned leave = op == 44 ? live : condition;
            for (unsigned j = 0; j < lanes; ++j)
                if (leave & (1u << j)) r[j].hidden |= 1u << (RS8_PS2D_DEPTH + loops - 1);
            live &= ~leave;
        } else if (!live) continue;
        else if (op == 65) {
            if (!(live & 1)) continue;
            if (!(rs8_ps20_mask(i->dst, i->op, r[0].p0) & 0xf0000)) continue;
            RS8Color a = rs8_ps20_arg(m, f, w, perspective, grid, r, 0, (i->dst & 255) | 0xe40000u);
            if (a.x < 0.f || a.y < 0.f || a.z < 0.f || a.w < 0.f) return 0;
        } else if (op == 66 || op == 93 || op == 95) {
            rs8_ps20_tex(ram, m, f, w, perspective, grid, r, lanes, i, extra);
        } else if (op == 91 || op == 92) {
            // Read every source before writing. Each horizontal pair
            // shares right-minus-left and each vertical pair bottom-minus-top.
            // Relative lane zero is the current pixel, even in odd columns.
            RS8Color value[4];
            for (unsigned j = 0; j < 4; ++j)
                value[j] = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[0]);
            unsigned axis = op == 91 ? 1u : 2u;
            for (unsigned j = 0; j < 4; ++j) {
                if (r[j].hidden) continue;
                unsigned lo = (j & ~axis) | (colors.phase & axis);
                RS8Color d = value[lo ^ axis] - value[lo];
                rs8_ps20_put(r + j, rs8_ps20_mask(i->dst, i->op, r[j].p0), d, j ? 0 : extra);
            }
        } else if (!sm3 && (i->dst & 255) >= RS8_PS20_T) {
            // Extra colours are never sources or texture coordinates.
            // Capture the value now in case its source is reused later.
            unsigned slot = (i->dst & 255) - RS8_PS20_T;
            if (extra && (live & 1) && slot < 3)
                extra[slot] = rs8_ps20_arg(m, f, w, perspective, grid, r, 0, i->src[0]);
        } else for (unsigned j = 0; j < lanes; ++j) {
            if (r[j].hidden) continue;
            RS8Color a = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[0]);
            RS8Color b = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[1]);
            RS8Color v;
            if (op == 94) {
                unsigned mask = (i->dst >> 16) & 15;
                unsigned bits = rs8_ps20_compare((i->op >> 16) & 7, a, b);
                r[j].p0 = (r[j].p0 & ~mask) | (bits & mask);
                continue;
            } else if (op >= 20 && op <= 24) {
                unsigned rows = op == 24 ? 2 : op == 20 || op == 22 ? 4 : 3;
                v = PS_SPLAT(0.f);
                for (unsigned n = 0; n < rows; ++n) {
                    if (n) b = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[1] + n);
                    v[n] = rs8_ps_dot(a, b) + (op <= 21 ? a.w * b.w : 0.f);
                }
            } else {
                RS8Color c = rs8_ps20_arg(m, f, w, perspective, grid, r, j, i->src[2]);
                v = rs8_ps20_alu(op, a, b, c);
            }
            rs8_ps20_put(r + j, rs8_ps20_mask(i->dst, i->op, r[j].p0), v, j ? 0 : extra);
        }
    }
    unsigned active = sm3 ? r[0].written : m->outputs;
    if (written) *written = sm3 ? active : 15u;
    // The instruction's saturate modifier is independent of the
    // conversion to an integer colour surface. Defer that conversion
    // until each output register's actual format is known.
    if (extra) for (unsigned i = 0; i < 3; ++i)
        if (active & ~floating & (2u << i)) extra[i] = PS_LIMIT(extra[i], 0.f, 1.f);
    *src = r[0].r[RS8_PS20_COLOR];
    if (!(floating & 1)) *src = PS_LIMIT(*src, 0.f, 1.f);
    if (m->base.program.writes_depth) *depth = PS_LIMIT(r[0].r[RS8_PS20_DEPTH], 0.f, 1.f).x;
    return 1;
}

PS_COORD_TEMPLATE
static inline int rs8_ps20_fragment(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PS20State *m,
                                    PS_COORD_SOURCE f, RS8Color w, PS_LOCAL RS8Color *src,
                                    RS8Color secondary, int perspective, RS8Color step,
                                    PS_LOCAL float *depth, RS8PS20Steps colors)
{
    return rs8_ps20_shade(ram, m, f, w, src, secondary, perspective, step, depth, colors, 0, 0, 0);
}
)
#undef PS20_CALL
#undef PS20_MIN
#undef PS20_MAX
#undef PS20_ABS
#undef PS20_FLOOR
