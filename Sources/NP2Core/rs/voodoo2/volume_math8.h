// CPU and Metal use the same volume footprint. Filter each slice in
// linear colour, interpolate in W, then blend between the two mips.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_PIXEL_CODE(
static inline float rs8_volume_lod(PS_SHARED const RS8PSMap *m, RS8Color gradient, float zx, float zy)
{
    PS_MATH
    RS8UV size = {(float)m->face[0].width, (float)m->face[0].height};
    RS8UV dx = gradient.xy * size, dy = gradient.zw * size;
    zx *= (float)m->depth;
    zy *= (float)m->depth;
    float xx = dx.x*dx.x + dx.y*dx.y + zx*zx, yy = dy.x*dy.x + dy.y*dy.y + zy*zy;
    return rs8_footprint_lod(xx > yy ? xx : yy);
}

static inline float rs8_ps_lod(PS_SHARED const RS8PSMap *m, RS8Color step, RS8Color a, RS8Color b, RS8Color c)
{
    PS_MATH
    if (!m->depth) return rs8_quad_lod(step, a.xy, b.xy, c.xy, m->face[0].width, m->face[0].height);
    float z1 = b.z - a.z, z2 = c.z - a.z;
    return rs8_volume_lod(m, rs8_quad_gradient(step, a.xy, b.xy, c.xy),
                          z1 * step.x + z2 * step.y, z1 * step.z + z2 * step.w);
}

static inline RS8Color rs8_volume_level(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                         RS8UV uv, float z, unsigned level, int linear)
{
    PS_MATH
    unsigned height = m->face[0].height >> level, depth = m->depth >> level;
    if (!depth) depth = 1;
    // Volume dimensions fit the ordinary pitch array, including 1x1xN.
    unsigned rows = rs8_rows(m->face[0].format, height ? height : 1);
    unsigned slice = m->face[0].pitch[level] * rows;
    float p = z * (float)depth - (linear ? .5f : 0.f);
    int index = (int)PS_FLOOR(p);
    int lo = rs8_wrap(index, (int)depth, m->address_w);
    RS8Color a = lo < 0 ? PS_RGBA(m->border) : PS_SLICE(ram + (unsigned)lo * slice, m, uv, level, linear);
    if (!linear) return a;
    int hi = rs8_wrap(index + 1, (int)depth, m->address_w);
    if (lo == hi) return a;
    RS8Color b = hi < 0 ? PS_RGBA(m->border) : PS_SLICE(ram + (unsigned)hi * slice, m, uv, level, linear);
    return a + (b - a) * (p - (float)index);
}

static inline RS8Color rs8_ps_filter(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                      unsigned face, RS8UV uv, float z, float lod, RS8Color gradient, float bias)
{
    PS_MATH
    if (!m->depth) return PS_FILTER(ram, m, face, uv, lod, gradient, bias);
    if (PS_ABS(uv.x) >= 4096.f) uv.x = rs8_reduce(uv.x, m->stage.u);
    if (PS_ABS(uv.y) >= 4096.f) uv.y = rs8_reduce(uv.y, m->stage.v);
    if (PS_ABS(z) >= 4096.f) z = rs8_reduce(z, m->address_w);
    RS8Mip p = rs8_choose_mip(m->stage.u, m->stage.v, m->stage.mip, PS_MIN_FILTER(m->stage),
                              m->stage.mag, m->face[0].levels - 1, lod + bias);
    RS8Color a = rs8_volume_level(ram, m, uv, z, p.level, p.linear);
    if (p.fraction) a += (rs8_volume_level(ram, m, uv, z, p.level + 1, p.linear) - a) * p.fraction;
    return rs8_complete_sample(m->face[0].format, a);
}
)
#undef PS_SLICE
#undef PS_RGBA
#undef PS_FLOOR
