// CPU and Metal use the same volume footprint. Filter each slice in
// linear colour, interpolate in W, then blend between the two mips.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_PIXEL_CODE(
static inline float rs8_volume_lod(PS_SHARED const RS8PSMap *m, PS_LOCAL RS8Color *g, float zx, float zy)
{
    PS_MATH
    RS8Color gradient = *g;
    if (PS_MIN_FILTER(m->stage) > 3) {
        RS8VolumeSpan span = rs8_volume_span(gradient, zx, zy, m->face[0].width, m->face[0].height,
                                              m->depth, PS_MIN_FILTER(m->stage) - 2);
        *g = span.step;
        if (span.step.w > 1.f) return span.lod;
    }
    RS8UV size = {(float)m->face[0].width, (float)m->face[0].height};
    RS8UV dx = gradient.xy * size, dy = gradient.zw * size;
    zx *= (float)m->depth;
    zy *= (float)m->depth;
    float xx = dx.x*dx.x + dx.y*dx.y + zx*zx, yy = dy.x*dy.x + dy.y*dy.y + zy*zy;
    return rs8_footprint_lod(xx > yy ? xx : yy);
}

static inline float rs8_ps_lod(PS_SHARED const RS8PSMap *m, RS8Color step, RS8Color a, RS8Color b,
                                RS8Color c, PS_LOCAL RS8Color *g)
{
    PS_MATH
    *g = rs8_quad_gradient(step, a.xy, b.xy, c.xy);
    if (rs8_mip_extent(m->sampling))
        return rs8_legacy_level(*g, m->face[0].width, m->face[0].height, !(m->sampling & RS8_FIXED_LOD));
    if (!m->depth) return rs8_gradient_lod(*g, m->face[0].width, m->face[0].height);
    float z1 = b.z - a.z, z2 = c.z - a.z;
    return rs8_volume_lod(m, g, z1 * step.x + z2 * step.y, z1 * step.z + z2 * step.w);
}

static inline RS8Color rs8_volume_level(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                         RS8UV uv, float z, unsigned level, int linear, int vs_sample)
{
    PS_MATH
    unsigned height = m->face[0].height >> level, depth = m->depth >> level;
    if (!depth) depth = 1;
    // Volume dimensions fit the ordinary pitch array, including 1x1xN.
    unsigned rows = rs8_rows(m->face[0].format, height ? height : 1);
    unsigned slice = m->face[0].pitch[level] * rows;
    float p = z * (float)depth - (linear ? .5f : 0.f);
    if (vs_sample && linear) p = rs8_five_bit_position(p);
    int index = (int)PS_FLOOR(p);
    int lo = rs8_wrap(index, (int)depth, m->address_w);
    RS8Color a = lo < 0 ? PS_RGBA(m->border) : PS_SLICE(ram + (unsigned)lo * slice, m, uv, level, linear, vs_sample);
    if (!linear) return a;
    int hi = rs8_wrap(index + 1, (int)depth, m->address_w);
    if (lo == hi) return a;
    RS8Color b = hi < 0 ? PS_RGBA(m->border) : PS_SLICE(ram + (unsigned)hi * slice, m, uv, level, linear, vs_sample);
    return a + (b - a) * (p - (float)index);
}

static inline RS8Color rs8_volume_mip(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                       RS8UV uv, float z, RS8Mip p, int vs_sample)
{
    PS_MATH
    if (PS_ABS(uv.x) >= 4096.f) uv.x = rs8_reduce(uv.x, m->stage.u);
    if (PS_ABS(uv.y) >= 4096.f) uv.y = rs8_reduce(uv.y, m->stage.v);
    if (PS_ABS(z) >= 4096.f) z = rs8_reduce(z, m->address_w);
    RS8Color a = rs8_volume_level(ram, m, uv, z, p.level, p.linear, vs_sample);
    if (p.fraction) a += (rs8_volume_level(ram, m, uv, z, p.level + 1, p.linear, vs_sample) - a) * p.fraction;
    return a;
}

// Scaling by 2^-32 alone would tie on some conversion midpoints.
// The exact denominator 2^32-1 puts each such value just above the
// midpoint. Add half a code before the single binary32 rounding for
// codes above 24 bits; all other midpoints are integer codes there.
static inline float rs8_shadow_unorm32(unsigned code)
{
    PS_MATH
    float hi = (float)(code & 0xffffff00u);
    float lo = (float)(code & 255u) + (code >= 0x1000000u ? .5f : 0.f);
    return (hi + lo) * 0x1p-32f;
}

// Direct3D 9 hardware shadow maps. A comparison returns a scalar,
// not a colour made from the stored depth and stencil bytes. Compare
// each addressed texel before doing any spatial filtering.
static inline float rs8_shadow_tap(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                    int x, int y, float reference)
{
    PS_MATH
    x = rs8_wrap(x, (int)m->face[0].width, m->stage.u);
    y = rs8_wrap(y, (int)m->face[0].height, m->stage.v);
    if (x < 0 || y < 0) {
        unsigned red = (rs8_border(m->stage.u, m->stage.v) >> 16) & 255u;
        return reference <= PS_DIVIDE((float)red, 255.f) ? 1.f : 0.f;
    }
    unsigned pitch = PS_PITCH(m->face[0]);
    unsigned base = m->face[0].offset[0] + (unsigned)y * pitch;
    unsigned format = m->face[0].format;
    int wide = rs8_shadow_wide(format);
    PS_SHARED const unsigned char *p = ram + base + (unsigned)x * (wide ? 4u : 2u);
    unsigned depth = wide ? p[1] | (p[2] << 8) | (p[3] << 16) : p[0] | (p[1] << 8);
    if (format == RS8_SHADOW32)
        return reference <= rs8_shadow_unorm32((depth << 8) | p[0]) ? 1.f : 0.f;
    // D32F has no stencil byte. Reassemble all 32 bits before
    // comparing each sample, including the low mantissa bits.
    if (format == RS8_SHADOW32F)
        return reference <= PS_FLOAT_BITS((depth << 8) | p[0]) ? 1.f : 0.f;
    if (format == RS8_SHADOW24F) {
        // Ignore the low stencil byte. Every unsigned 20e4 value
        // expands exactly to binary32, including 2^-34 subnormals.
        float z = depth < 0x100000u ? (float)depth * 0x1p-34f :
                  PS_FLOAT_BITS((depth << 3) + (112u << 23));
        return reference <= z ? 1.f : 0.f;
    }
    // D15S1 stores stencil in bit zero. Discard it at each tap
    // and compare using the full 15-bit range before filtering.
    if (format == RS8_SHADOW15)
        return reference <= PS_DIVIDE((float)(depth >> 1), 32767.f) ? 1.f : 0.f;
    return reference <= PS_DIVIDE((float)depth, wide ? 16777215.f : 65535.f) ? 1.f : 0.f;
}

static inline float rs8_shadow_at(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                   RS8UV uv, float z, int linear)
{
    PS_MATH
    if (!(PS_ABS(uv.x) <= 1.e30f && PS_ABS(uv.y) <= 1.e30f && PS_ABS(z) <= 1.e30f)) return 0.f;
    if (PS_ABS(uv.x) >= 2048.f) uv.x = rs8_reduce(uv.x, m->stage.u);
    if (PS_ABS(uv.y) >= 2048.f) uv.y = rs8_reduce(uv.y, m->stage.v);
    float u = uv.x * (float)m->face[0].width - (linear ? .5f : 0.f);
    float v = uv.y * (float)m->face[0].height - (linear ? .5f : 0.f);
    if (linear && (m->sampling & RS8_FILTER_5)) {
        u = rs8_five_bit_position(u);
        v = rs8_five_bit_position(v);
    }
    int x = (int)PS_FLOOR(u), y = (int)PS_FLOOR(v);
    float a = rs8_shadow_tap(ram, m, x, y, z);
    if (!linear) return a;
    float b = rs8_shadow_tap(ram, m, x, y+1, z);
    a += (rs8_shadow_tap(ram, m, x+1, y, z) - a) * (u - (float)x);
    b += (rs8_shadow_tap(ram, m, x+1, y+1, z) - b) * (u - (float)x);
    return a + (b - a) * (v - (float)y);
}

static inline float rs8_shadow(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                               RS8UV uv, float z, float lod, RS8Color gradient)
{
    PS_MATH
    unsigned filter = PS_MIN_FILTER(m->stage);
    if (filter > 3) {
        RS8AnisoSpan span = rs8_aniso_span(gradient, m->face[0].width, m->face[0].height, filter - 2);
        if (span.taps > 1) {
            float sum = 0.f, middle = .5f * (float)(span.taps - 1);
            for (unsigned j = 0; j < span.taps; ++j)
                sum += rs8_shadow_at(ram, m, uv + ((float)j - middle)*span.delta, z, 1);
            return PS_DIVIDE(sum, (float)span.taps);
        }
    }
    RS8Mip p = rs8_choose_mip(m->stage.u, m->stage.v, m->stage.mip, filter, m->stage.mag, 0, lod);
    return rs8_shadow_at(ram, m, uv, z, p.linear);
}

static inline RS8Color rs8_ps_filter(PS_SHARED const unsigned char *ram, PS_SHARED const RS8PSMap *m,
                                      unsigned face, RS8UV uv, float z, float lod, RS8Color gradient, float bias)
{
    PS_MATH
    if (rs8_shadow_format(m->face[0].format))
        return PS_SPLAT(rs8_shadow(ram, m, uv, z, lod + bias, gradient));
    if (!m->depth) return PS_FILTER(ram, m, face, uv, lod, gradient, bias);
    unsigned filter = PS_MIN_FILTER(m->stage);
    if (filter > 3 && gradient.w >= 2.f && gradient.w <= (float)RS8_MAX_ANISOTROPY) {
        RS8Mip p = rs8_choose_mip(m->stage.u, m->stage.v, m->stage.mip, 2, 2,
                                  m->face[0].levels - 1, lod + bias);
        unsigned taps = (unsigned)gradient.w;
        float middle = .5f * (float)(taps - 1);
        RS8Color sum = PS_SPLAT(0.f);
        for (unsigned j = 0; j < taps; ++j) {
            float t = (float)j - middle;
            sum += rs8_volume_mip(ram, m, uv + t * gradient.xy, z + t * gradient.z, p, 0);
        }
        return rs8_complete_sample(m->face[0].format, PS_DIVIDE(sum, (float)taps));
    }
    RS8Mip p = rs8_choose_mip(m->stage.u, m->stage.v, m->stage.mip, filter,
                              m->stage.mag, m->face[0].levels - 1, lod + bias);
    return rs8_complete_sample(m->face[0].format, rs8_volume_mip(ram, m, uv, z, p, 0));
}
)
#undef PS_SLICE
#undef PS_FLOOR
#undef PS_FLOAT_BITS
#undef PS_PITCH
