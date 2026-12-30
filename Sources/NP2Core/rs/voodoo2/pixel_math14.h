// ps_1_4 shares its ALU and texture filters with earlier versions.
// Save phase-one RGB before issuing any dependent reads. A texture
// instruction can overwrite the coordinates needed by the next one.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_PIXEL_CODE(
typedef struct { RS8Color r[6]; } RS8PS14Lane;

static inline int rs8_ps14_vary(PS_SHARED const RS8PSMap *m)
{
    return rs8_lod_varies(m->face[0].levels, m->stage.mip, PS_MIN_FILTER(m->stage), m->stage.mag);
}

static inline RS8Color rs8_ps14_coord(PS_SHARED const RS8PSFace *f, unsigned unit,
                                       RS8Color w, int perspective, RS8Color step, unsigned lane)
{
    PS_MATH
    RS8Color a = f->v[0].t[unit], b = f->v[1].t[unit], c = f->v[2].t[unit];
    RS8Color p = w.x * a + w.y * b + w.z * c;
    if (perspective) p = PS_DIVIDE(p, w.x + w.y + w.z);
    // A constant component is exact, even if the other components vary.
    // Rounded weights can turn 0.75 into the previous point sample on
    // a 32x18 strip. Preserve the original value without biasing edges.
    if (a.x == b.x && a.x == c.x) p.x = a.x;
    if (a.y == b.y && a.y == c.y) p.y = a.y;
    if (a.z == b.z && a.z == c.z) p.z = a.z;
    if (a.w == b.w && a.w == c.w) p.w = a.w;
    if (lane & 1) p += step.x * (b - a) + step.y * (c - a);
    if (lane == 2) p += step.z * (b - a) + step.w * (c - a);
    return p;
}

PS_COORD_TEMPLATE
static inline int rs8_ps14_address(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                     PS_COORD_SOURCE f, RS8Color weights, int perspective,
                                     RS8Color step, PS_LOCAL const RS8PS14Lane *saved,
                                     PS_LOCAL RS8Color *r, PS_LOCAL float *depth,
                                     unsigned lane, unsigned start, unsigned count, unsigned phase)
{
    PS_MATH
    for (unsigned k = start; k < start + count; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->program.inst + k;
        unsigned dst = i->dst & 255;
        if (i->op == 87) {
            RS8Color t = saved[0].r[5];
            float z = t.y == 0.f ? 1.f : t.x / t.y;
            *depth = z > 0.f ? (z < 1.f ? z : 1.f) : 0.f;
            continue;
        }
        if (i->op == 65) {
            RS8Color t = dst < 6 ? saved[0].r[dst] :
                rs8_ps14_coord(f, dst - 16, weights, perspective, step, lane);
            if (!lane && (t.x < 0 || t.y < 0 || t.z < 0)) return 0;
            continue;
        }
        PS_SHARED const RS8PSMap *s = m->map + dst;
        unsigned arg = i->src[0], reg = arg & 255, divide = arg >> 24;
        int tmu = i->op == 66 && dst < 2 && rs8_tmu_active(s->stage.color);
        int vary = i->op == 66 && (tmu || rs8_ps14_vary(s));
        // Evaluate the two adjacent lanes only when filter choice
        // depends on the footprint. Project before measuring it.
        RS8Color coord[3];
        for (unsigned j = 0; j < (vary ? 3u : 1u); ++j) {
            unsigned which = vary ? j : lane;
            RS8Color t = reg < 6 ? saved[which].r[reg] :
                rs8_ps14_coord(f, reg - 16, weights, perspective, step, which);
            if (divide) {
                float d = divide == 9 ? t.z : t.w;
                t = d != 0.f ? PS_DIVIDE(t, d) : PS_SPLAT(0.f);
                t.z = 0.f;
            } else if (((arg >> 20) & 3) == 3) t.z = t.w;
            t.w = 0.f;
            if (i->op == 64) {
                r[dst] = rs8_ps1_limit(t, m->cubes);
                break;
            }
            if (!(PS_ABS(t.x) <= 1.e30f && PS_ABS(t.y) <= 1.e30f && PS_ABS(t.z) <= 1.e30f)) {
                if (which == 0) return 0;
                t = PS_SPLAT(0.f);
            }
            coord[j] = t;
        }
        if (i->op == 66) {
            unsigned at = vary ? lane : 0;
            RS8UV uv = coord[at].xy;
            int cube = (m->cubes >> dst) & 1;
            unsigned face = cube ? rs8_ps_cube(coord[at], &uv) : 0;
            RS8Color g = PS_SPLAT(0.f);
            float lod = 0.f;
            if (vary) {
                RS8Color dx = coord[1] - coord[0], dy = coord[2] - coord[0];
                if (cube) g = rs8_cube_gradient(face, coord[at], uv, dx, dy);
                else {
                    g.xy = dx.xy;
                    g.zw = dy.xy;
                }
                lod = s->depth ? rs8_volume_lod(s, &g, dx.z, dy.z) : rs8_map_lod(s, g);
            }
            // Helper lanes lie one step across the aligned pair in X or Y.
            unsigned cell = phase ^ (lane == 2 ? 4u : lane);
            if (tmu) {
                // Only negotiated Glide draws reserve r4/r5 for these
                // per-fragment factors. Recompute them after a phase.
                RS8TmuSample sample = rs8_tmu_sample(s->stage.color, s->stage.u, s->stage.v,
                    s->stage.mip, PS_MIN_FILTER(s->stage), s->stage.mag, s->face[0].levels - 1, lod, cell);
                r[dst] = rs8_complete_sample(s->face[0].format, PS_FILTER_MIP(ram, s, uv, sample.mip));
                RS8Color factors = {sample.detail, sample.fraction, 0.f, 0.f};
                r[4+dst] = factors;
                continue;
            }
            lod = rs8_mip_lod(s->stage.v, lod, cell);
            r[dst] = rs8_ps_filter(ram, s, face, uv, coord[at].z, lod, g, 0.f);
        }
    }
    return 1;
}

static inline unsigned rs8_h5_argb(RS8Color v)
{
    PS_MATH
    v = PS_LIMIT(v, 0.f, 1.f) * 255.f + .5f;
    return ((unsigned)v.w << 24) | ((unsigned)v.x << 16) | ((unsigned)v.y << 8) | (unsigned)v.z;
}

static inline int rs8_h5_fragment(PS_SHARED const RS8PSInstruction *p, PS_LOCAL RS8Color *r,
                                   PS_LOCAL RS8Color *src)
{
    // r0/r1 are filtered texels. If requested by the TMU, r4/r5
    // contain detail and fractional LOD from the same sample.
    PS_MATH
    RS8H5Inputs s = {rs8_h5_argb(r[6]),0,0,0,(unsigned)(r[7].x * 255.f + .5f),0,0};
    for (unsigned j = 0; j < 2; ++j) {
        unsigned unit = 1 - j;
        s.texel = rs8_h5_argb(r[unit]);
        s.color = p[j].src[2];
        unsigned factors = rs8_h5_argb(r[4+unit]);
        s.detail = (factors >> 16) & 255;
        s.fraction = (factors >> 8) & 255;
        s.previous = rs8_h5_stage(p[j].src[0], p[j].src[1], s);
    }
    s.texel = s.previous;
    s.previous = s.detail = s.fraction = 0;
    s.color = p[2].src[2];
    if (p[0].dst) {
        unsigned rgb = rs8_h5_source(p[0].dst, s);
        int match = 1;
        for (unsigned i = 0; i < 24; i += 8) {
            unsigned v = (rgb >> i) & 255;
            if (v < ((p[1].dst >> i) & 255) || v > ((p[2].dst >> i) & 255)) match = 0;
        }
        if (match) return 0;
    }
    *src = PS_RGBA(rs8_h5_stage(p[2].src[0], p[2].src[1], s));
    return 1;
}

PS_COORD_TEMPLATE
static inline int rs8_ps14_fragment(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSState *m,
                                     PS_COORD_SOURCE f, RS8Color weights,
                                     PS_LOCAL RS8Color *src, RS8Color secondary,
                                     int perspective, RS8Color step, PS_LOCAL float *depth, unsigned phase)
{
    PS_MATH
    unsigned split = m->program.phase14 - 1;
    unsigned end = split + m->program.address14;
    unsigned lanes = 1;
    for (unsigned k = split; k < end; ++k) {
        PS_SHARED const RS8PSInstruction *i = m->program.inst + k;
        if (i->op == 66 && (i->src[0] & 255) < 6 && rs8_ps14_vary(m->map + (i->dst & 255)))
            lanes = 3;
    }
    RS8Color r[16];
    RS8PS14Lane saved[3];
    r[6] = PS_LIMIT(*src, 0.f, 1.f);
    r[7] = PS_LIMIT(secondary, 0.f, 1.f);
    for (unsigned j = 0; j < 8; ++j) r[8+j] = m->constants[j];
    for (unsigned lane = 0; lane < lanes; ++lane) {
        for (unsigned j = 0; j < 6; ++j) r[j] = PS_SPLAT(0.f);
        if (!rs8_ps14_address(ram, m, f, weights, perspective, step, saved, r, depth,
                              lane, 0, m->program.addressing, phase)) return 0;
        rs8_ps_arithmetic(r, m, m->program.addressing, split);
        for (unsigned j = 0; j < 6; ++j) {
            r[j].w = 0.f;
            saved[lane].r[j] = r[j];
        }
    }
    for (unsigned j = 0; j < 6; ++j) r[j] = saved[0].r[j];
    if (!rs8_ps14_address(ram, m, f, weights, perspective, step, saved, r, depth,
                          0, split, m->program.address14, phase)) return 0;
    if (m->program.count == end + 3 && m->program.inst[end].op == RS8_H5_OP)
        return rs8_h5_fragment(m->program.inst + end, r, src);
    rs8_ps_arithmetic(r, m, end, m->program.count);
    *src = PS_LIMIT(r[0], 0.f, 1.f);
    return 1;
}
)
