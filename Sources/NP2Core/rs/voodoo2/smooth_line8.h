// Single-sample Direct3D line antialiasing, in 1/256 pixel units.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_SMOOTH_CODE
#define RS8_SMOOTH_CODE(...) __VA_ARGS__
#define AL_MATH _Pragma("clang fp contract(off)")
#define AL_SQRT sqrtf
#define AL_FMA fmaf
#define AL_ABS fabsf
#define AL_MIN fminf
#define AL_MAX fmaxf
#define AL_INV(x) (1.f / (x))
#else
#define AL_MATH
#define AL_SQRT precise::sqrt
#define AL_FMA fma
#define AL_ABS abs
#define AL_MIN min
#define AL_MAX max
#define AL_INV gradientReciprocal
#endif
RS8_SMOOTH_CODE(
// Texture footprints and shader helpers use derivatives of the
// actual segment, not of the padded geometry. For a smooth line v2
// repeats v0. The only varying weight is v1's projection on (dx,dy).
typedef struct { float x1,y1,x2,y2,inverse; } RS8Basis;
static inline RS8Basis rs8_screen_basis(float x1, float y1, float x2, float y2,
                                         float inverse, unsigned smooth)
{
    AL_MATH
    RS8Basis b = {x1,y1,x2,y2,inverse};
    if (smooth) {
        float dx = x1 - .5f*y2, dy = y1 + .5f*x2;
        float l2 = dx*dx + dy*dy;
        b.x1 = b.y1 = 0.f;
        b.x2 = -dy;
        b.y2 = dx;
        b.inverse = l2 > 0.f ? AL_INV(l2) : 0.f;
    }
    return b;
}

static inline RS8Color rs8_affine_step(RS8Basis b)
{
    RS8Color delta = {b.y2, -b.y1, -b.x2, b.x1};
    return delta * b.inverse;
}

typedef struct { float u, alpha; } RS8SmoothLine;

// CDF of a unit pixel projected on a unit vector with absolute
// components major >= minor. The two outer ramps are quadratic.
static inline float rs8_line_cdf(float t, float major, float minor)
{
    AL_MATH
    float h = AL_ABS(t);
    float m = .5f * (major + minor) - h;
    if (m <= 0.f) return t > 0.f ? 1.f : 0.f;
    if (m >= minor || minor < 1.e-6f) return .5f + t * AL_INV(major);
    float edge = m * m * AL_INV(2.f * major * minor);
    return t < 0.f ? edge : 1.f - edge;
}

// Integral of clamp(x,0,length) d clamp(y,0,1) along one edge of
// the pixel. Clip vertically, then integrate the linear part and
// the constant tail. The directed sum gives the intersection area.
static inline float rs8_line_side(float x, float y, float u, float v, float length)
{
    AL_MATH
    float a = AL_MAX(0.f, AL_MIN(1.f, y));
    float b = AL_MAX(0.f, AL_MIN(1.f, v));
    if (a == b) return 0.f;
    if (a != y || b != v) {
        float slope = (u - x) * AL_INV(v - y);
        x += (a - y) * slope;
        u += (b - v) * slope;
    }
    float lo = AL_MIN(x, u), hi = AL_MAX(x, u);
    if (hi <= 0.f) return 0.f;
    if (lo >= length) return (b - a) * length;
    if (lo >= 0.f && hi <= length) return (b - a) * .5f * (lo + hi);
    float l = AL_MAX(0.f, lo), h = AL_MIN(length, hi);
    float area = (h - l) * .5f * (l + h) + (hi - h) * length;
    return (b - a) * area * AL_INV(hi - lo);
}

// Near a corner, both projections are partial and correlated.
// Work from the nearer endpoint to avoid subtracting large values.
static inline float rs8_line_corner(float nx, float ny, float left, float right, float cross)
{
    AL_MATH
    float x = AL_MIN(left, right), y = .5f + (left > right ? -cross : cross);
    float a = .5f * (nx + ny), b = .5f * (nx - ny);
    float l = left + right;
    return rs8_line_side(x+a,y+b,x-b,y+a,l) + rs8_line_side(x-b,y+a,x-a,y-b,l) +
           rs8_line_side(x-a,y-b,x+b,y-a,l) + rs8_line_side(x+b,y-a,x+a,y+b,l);
}

// The two triangles cover a conservative rectangle. V0 and V2
// represent the same endpoint. Rotate the half edge to recover the
// tangent offset used in setup, including its subpixel rounding.
// This also works on the other triangle, whose direction is reversed.
static inline RS8SmoothLine rs8_smooth_line(int ax, int ay, int bx, int by, int cx, int cy,
                                         int px, int py)
{
    AL_MATH
    int tx = (cy - ay) / 4, ty = (ax - cx) / 4;
    float dx = (float)(bx - ax - 2*tx), dy = (float)(by - ay - 2*ty);
    float x = (float)(px - (ax + cx) / 2 - tx);
    float y = (float)(py - (ay + cy) / 2 - ty);
    float l2 = dx * dx + dy * dy;
    RS8SmoothLine out = {0.f, 0.f};
    if (!(l2 > 0.f)) return out;
    float inv = AL_INV(AL_SQRT(l2));
    float major = AL_MAX(AL_ABS(dx), AL_ABS(dy)) * inv;
    float minor = AL_MIN(AL_ABS(dx), AL_ABS(dy)) * inv;
    float dot = x * dx + y * dy;
    // Near a long diagonal the two products can agree to almost
    // every bit. Recover the discarded part of the rounded product.
    float xy = x * dy;
    float cross = (AL_FMA(y, dx, -xy) + AL_FMA(-x, dy, xy)) * (inv / 256.f);
    float left = dot * (inv / 256.f);
    float right = ((dx - x) * dx + (dy - y) * dy) * (inv / 256.f);
    // Use the projected distribution for pixels touching parallel edges.
    float across = rs8_line_cdf(.5f - cross, major, minor) +
                   rs8_line_cdf(.5f + cross, major, minor) - 1.f;
    float along = rs8_line_cdf(left, major, minor) + rs8_line_cdf(right, major, minor) - 1.f;
    if (across > 0.f && along > 0.f) {
        float area = across * along;
        if (minor > 0.f && AL_MIN(left,right) < .5f*(major+minor))
            area = rs8_line_corner(dx*inv, dy*inv, left, right, cross);
        out.alpha = (float)(int)(AL_MIN(AL_MAX(area, 0.f), 1.f) * 256.f + .5f) / 256.f;
        out.u = AL_MIN(1.f, AL_MAX(0.f, dot * AL_INV(l2)));
    }
    return out;
}
)
#undef AL_MATH
#undef AL_SQRT
#undef AL_FMA
#undef AL_ABS
#undef AL_MIN
#undef AL_MAX
#undef AL_INV
#undef RS8_SMOOTH_CODE
