// Derive the long and short texture-space axes of a unit pixel.
// Shared with the Metal sampler, including its tap order and rounding.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_ANISO_CODE
#define RS8_ANISO_CODE(...) __VA_ARGS__
#define AF_MATH _Pragma("clang fp contract(off)")
#define AF_MAX fmaxf
#define AF_ABS fabsf
#define AF_SQRT sqrtf
#define AF_RECIP(x) (1.f / (x))
#define AF_SAMPLE(ram, im, s, uv, p) rs8_filter_mip(ram, im, s, uv, p)
#define AF_ARGS const uint8_t *ram, const RS8Image *im, const RS8Stage *s
#define AF_TEMPLATE
#else
#define AF_MATH
#define AF_MAX max
#define AF_ABS abs
#define AF_SQRT precise::sqrt
#define AF_RECIP gradientReciprocal
#define AF_SAMPLE(ram, im, s, uv, p) filterMip(ram, im, s, uv, p)
#define AF_ARGS device const uchar *ram, I &im, S &s
#define AF_TEMPLATE template<class I, class S>
#endif
RS8_ANISO_CODE(
typedef struct {
    RS8UV delta;
    float lod;
    unsigned taps;
} RS8AnisoSpan;

static inline unsigned rs8_aniso_count(float major, float minor, unsigned cap)
{
    AF_MATH
    float ratio = major * AF_RECIP(AF_MAX(1.f, minor));
    if (!(ratio > 1.00001f)) return 1;
    if (cap > RS8_MAX_ANISOTROPY) cap = RS8_MAX_ANISOTROPY;
    unsigned count = cap;
    if (ratio < (float)cap) {
        count = (unsigned)ratio;
        if (ratio - (float)count > .00001f) ++count;
    }
    return count;
}

// g = (du/dx, dv/dx, du/dy, dv/dy). Both columns can contribute to
// the same axis on a rotated surface. Diagonalize J J^T in texels,
// then convert the principal direction back to normalized coordinates.
static inline RS8AnisoSpan rs8_aniso_span(RS8Color g, unsigned width, unsigned height, unsigned cap)
{
    AF_MATH
    RS8AnisoSpan span = {{0.f, 0.f}, 0.f, 1};
    if (cap < 2 || !width || !height) return span;
    RS8UV size = {(float)width, (float)height};
    RS8UV x = g.xy * size, y = g.zw * size;
    float scale = AF_MAX(AF_MAX(AF_ABS(x.x), AF_ABS(x.y)), AF_MAX(AF_ABS(y.x), AF_ABS(y.y)));
    // At this limit the interval between taps cannot resolve even a
    // full repeat. Fall back to ordinary LOD on degenerate gradients.
    if (!(scale > .5f && scale < 0x1p30f)) return span;
    float inv = AF_RECIP(scale);
    x *= inv;
    y *= inv;
    float uu = x.x*x.x + y.x*y.x, vv = x.y*x.y + y.y*y.y, uv = x.x*x.y + y.x*y.y;
    float diff = uu - vv;
    float major2 = .5f * (uu + vv + AF_SQRT(diff*diff + 4.f*uv*uv));
    float root = AF_SQRT(major2);
    float major = scale * root;
    // det(J) = signed product of the two singular values. Subtracting
    // eigenvalues here would lose the short axis at grazing angles.
    float minor = scale * (AF_ABS(x.x*y.y - x.y*y.x) * AF_RECIP(root));
    unsigned count = rs8_aniso_count(major, minor, cap);
    if (count < 2) return span;
    RS8UV axis = {uu >= vv ? major2 - vv : uv, uu >= vv ? uv : major2 - uu};
    float length2 = axis.x*axis.x + axis.y*axis.y;
    if (!(length2 > 0.f)) return span;
    float stride = major * AF_RECIP((float)count);
    RS8UV texel = {AF_RECIP((float)width), AF_RECIP((float)height)};
    span.delta = axis * (stride * AF_RECIP(AF_SQRT(length2))) * texel;
    float footprint = AF_MAX(minor, stride);
    span.lod = rs8_footprint_lod(footprint * footprint);
    span.taps = count;
    return span;
}

// A volume has three texture coordinates but still just two screen axes.
// Use the 2x2 Gram matrix J^T J in texels. Its longest unit direction
// in screen space maps back through J to the full 3D sampling interval.
// Store the normalized UVW stride and tap count in the gradient slot.
// A zero count leaves ordinary sampling, including explicit LOD, alone.
typedef struct {
    RS8Color step;
    float lod;
} RS8VolumeSpan;

static inline RS8VolumeSpan rs8_volume_span(RS8Color g, float zx, float zy, unsigned width,
                                             unsigned height, unsigned depth, unsigned cap)
{
    AF_MATH
    RS8VolumeSpan span = {{0.f, 0.f, 0.f, 0.f}, 0.f};
    if (cap < 2 || !width || !height || !depth) return span;
    RS8UV size = {(float)width, (float)height};
    RS8UV x = g.xy * size, y = g.zw * size;
    float a = zx * (float)depth, b = zy * (float)depth;
    float scale = AF_MAX(AF_MAX(AF_ABS(x.x), AF_ABS(x.y)), AF_MAX(AF_ABS(y.x), AF_ABS(y.y)));
    scale = AF_MAX(scale, AF_MAX(AF_ABS(a), AF_ABS(b)));
    if (!(scale > .5f && scale < 0x1p30f)) return span;
    float inv = AF_RECIP(scale);
    x *= inv;
    y *= inv;
    a *= inv;
    b *= inv;
    float xx = x.x*x.x + x.y*x.y + a*a, yy = y.x*y.x + y.y*y.y + b*b;
    float xy = x.x*y.x + x.y*y.y + a*b, diff = xx - yy;
    float major2 = .5f * (xx + yy + AF_SQRT(diff*diff + 4.f*xy*xy));
    float root = AF_SQRT(major2), major = scale * root;
    // The length of the cross product is the product of singular values.
    float u = x.y*b - a*y.y, v = a*y.x - x.x*b, w = x.x*y.y - x.y*y.x;
    float minor = scale * (AF_SQRT(u*u + v*v + w*w) * AF_RECIP(root));
    unsigned taps = rs8_aniso_count(major, minor, cap);
    if (taps < 2) return span;
    RS8UV axis = {xx >= yy ? major2 - yy : xy, xx >= yy ? xy : major2 - xx};
    float length2 = axis.x*axis.x + axis.y*axis.y;
    if (!(length2 > 0.f)) return span;
    float step = AF_RECIP((float)taps);
    axis *= step * AF_RECIP(AF_SQRT(length2));
    span.step.xy = g.xy * axis.x + g.zw * axis.y;
    span.step.z = zx * axis.x + zy * axis.y;
    span.step.w = (float)taps;
    float footprint = AF_MAX(minor, major * step);
    span.lod = rs8_footprint_lod(footprint * footprint);
    return span;
}

AF_TEMPLATE
static inline RS8Color rs8_average_span(AF_ARGS, RS8UV uv, RS8AnisoSpan span, RS8Mip p)
{
    AF_MATH
    RS8Color sum = {0.f, 0.f, 0.f, 0.f};
    float middle = .5f * (float)(span.taps - 1);
    for (unsigned j = 0; j < span.taps; ++j) {
        RS8UV at = uv + ((float)j - middle) * span.delta;
        sum += AF_SAMPLE(ram, im, s, at, p);
    }
    return sum * AF_RECIP((float)span.taps);
}
)
#undef AF_MATH
#undef AF_MAX
#undef AF_ABS
#undef AF_SQRT
#undef AF_RECIP
#undef AF_SAMPLE
#undef AF_ARGS
#undef AF_TEMPLATE
#undef RS8_ANISO_CODE
