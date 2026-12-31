// Perspective derivatives for CPU rasterization and projected Metal
// faces. Native meshes use the fragment quad directly in mesh_shader8.h.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_GRADIENT
#define RS8_GRADIENT(...) __VA_ARGS__
#define GRAD_MATH _Pragma("clang fp contract(off)")
#define GRAD_MAX fmaxf
#define GRAD_MIN fminf
#define GRAD_BITS(x) __builtin_bit_cast(unsigned, x)
#define GRAD_RECIP(x) (1.f / (x))
#endif
RS8_GRADIENT(
// Match native point rasterization. The two triangles used for coverage
// must not move a sprite's centre across a texel or mip boundary.
static inline RS8UV rs8_sprite_uv(RS8UV pixel, RS8UV center, float inverse_size)
{
    GRAD_MATH
    return (pixel - center) * inverse_size + .5f;
}

static inline RS8Color rs8_sprite_gradient(float inverse_size)
{
    RS8Color g = {inverse_size, 0.f, 0.f, inverse_size};
    return g;
}

// A colour, unlike depth or the vertex fog factor, can follow the
// homogeneous texture weights. Interpolate differences from vertex 0
// so a constant component stays exact even at an 8-bit rounding edge.
static inline RS8UV rs8_color_weights(RS8Color w, RS8Color rhw)
{
    GRAD_MATH
    RS8Color t = w * rhw;
    return t.yz * GRAD_RECIP(t.x + t.y + t.z);
}

static inline RS8Color rs8_color_at(RS8UV t, RS8Color a, RS8Color b, RS8Color c)
{
    GRAD_MATH
    return a + ((b-a) * t.x + (c-a) * t.y);
}

// A repeated constant can lie one float step below the wrap. Neither
// the sum of the rounded screen weights nor a perspective divide by
// their weighted RHW is guaranteed to preserve that step. Use the
// original component independently of the varying one, before bump
// offsets and addressing, as in rs8_ps14_coord.
static inline RS8UV rs8_constant_uv(RS8UV p, RS8UV a, RS8UV b, RS8UV c)
{
    if (a.x == b.x && a.x == c.x) p.x = a.x;
    if (a.y == b.y && a.y == c.y) p.y = a.y;
    return p;
}

// An affine texture coordinate that drifts by one float step can
// switch an alpha test and all subsequent depth comparisons. Correct
// the first interpolation using its residual at each vertex. Split the
// snapped edge values at bit 16 so both pieces are exact floats, as
// in the projected Metal rasterizer. Constant inputs stay constant.
static inline RS8UV rs8_affine_uv(RS8UV value, RS8UV a, RS8UV b, RS8UV c,
                                   RS8Color hi, RS8Color lo, float inverse)
{
    GRAD_MATH
    RS8UV x = a - value, y = b - value, z = c - value;
    RS8UV coarse = x * hi.x + y * hi.y + z * hi.z;
    RS8UV tail = x * lo.x + y * lo.y + z * lo.z;
    // At a 0-to-1 midpoint, 1 - the float below 0.5 rounds to 0.5.
    // Retain the lost part before applying the residual correction.
    RS8Color e = hi + lo;
    RS8UV lost = ((a - x) - value) * e.x + ((b - y) - value) * e.y + ((c - z) - value) * e.z;
    return value + (coarse + tail + lost) * inverse;
}

// w is the screen-space barycentric vector. D = sum(w[i] * rhw[i]).
// For perspective weight b[i] = w[i] * rhw[i] / D, its finite difference
// across a pixel pair is (dw[i] * rhw[i] - b[i] * dD) / D_other.
// The two independent weights give gradients for every texture stage.
// Evaluate the neighbour on this face even if it fails coverage or depth.
static inline RS8Color rs8_quad_steps(unsigned x, unsigned y, RS8Color w, RS8Color rhw,
                                      float x1, float y1, float x2, float y2, float inverse)
{
    GRAD_MATH
    float d = w.x * rhw.x + w.y * rhw.y + w.z * rhw.z;
    float ax = y2 * inverse, bx = -y1 * inverse;
    float ay = -x2 * inverse, by = x1 * inverse;
    float dx = ax * (rhw.y - rhw.x) + bx * (rhw.z - rhw.x);
    float dy = ay * (rhw.y - rhw.x) + by * (rhw.z - rhw.x);
    float nx = d + ((x & 1) ? -dx : dx), ny = d + ((y & 1) ? -dy : dy);
    // A helper lane can lie across the projection pole. Use the local
    // derivative there instead of dividing by zero or a negative W.
    float sx = GRAD_RECIP(nx > 0.f ? nx : d), sy = GRAD_RECIP(ny > 0.f ? ny : d);
    float inv = GRAD_RECIP(d);
    float a = w.y * rhw.y * inv, b = w.z * rhw.z * inv;
    RS8Color step = {(ax * rhw.y - a * dx) * sx, (bx * rhw.z - b * dx) * sx,
                     (ay * rhw.y - a * dy) * sy, (by * rhw.z - b * dy) * sy};
    return step;
}

// Diagonally opposite helper lane for nested DSX/DSY. The two finite
// differences cannot simply be added when the denominator varies.
// w includes RHW, just as for the central texture coordinate.
static inline RS8UV rs8_quad_corner(unsigned x, unsigned y, RS8Color w, RS8Color rhw,
                                    float x1, float y1, float x2, float y2, float inverse)
{
    GRAD_MATH
    float sx = (x & 1) ? -inverse : inverse, sy = (y & 1) ? -inverse : inverse;
    float a = y2 * sx - x2 * sy, b = x1 * sy - y1 * sx;
    float d = w.x + w.y + w.z;
    float delta = a * (rhw.y - rhw.x) + b * (rhw.z - rhw.x);
    float other = d + delta;
    float q = GRAD_RECIP(other > 0.f ? other : d), inv = GRAD_RECIP(d);
    RS8UV step = {(a * rhw.y - w.y * inv * delta) * q,
                  (b * rhw.z - w.z * inv * delta) * q};
    return step;
}

// Keep both tails of half log2 until shader and sampler biases are in.
// Treat subnormal squared lengths as zero on both CPU and Metal.
// CPU log2f and Metal log2 differ by one bit on some identical inputs.
// Trilinear filtering of a bump map can amplify that in the next stage.
static inline float rs8_footprint_lod(float square)
{
    GRAD_MATH
    unsigned bits = GRAD_BITS(square);
    if (bits < 0x00800000u || bits > 0x7f800000u) return -0x1.fffffep127f;
    if (bits == 0x7f800000u) return 0x1.fffffep127f;
    if (bits == 0x3f800000u) return 0.f;
    int exponent = (int)(bits >> 23) - 127;
    float m = 1.f + (float)(bits & 0x7fffffu) * (1.f / 8388608.f);
    if (m > 1.41421356f) {
        m *= .5f;
        ++exponent;
    }
    // m is in [1/sqrt(2), sqrt(2)]. The odd series for half ln(m)
    // has |t| <= 0.172, so terms after t^9 contribute < 1e-9 to LOD.
    float t = (m - 1.f) * GRAD_RECIP(m + 1.f);
    float z = t * t;
    float p = 1.f/3.f + z * (1.f/5.f + z * (1.f/7.f + z * (1.f/9.f)));
    return .5f * exponent + (1.44269504f * t) * (1.f + z * p);
}

static inline RS8Color rs8_quad_gradient(RS8Color step, RS8UV uv0, RS8UV uv1, RS8UV uv2)
{
    GRAD_MATH
    RS8UV a = uv1 - uv0, b = uv2 - uv0;
    RS8UV dx = a * step.x + b * step.y, dy = a * step.z + b * step.w;
    RS8Color g = {dx.x, dx.y, dy.x, dy.y};
    return g;
}

// The next fixed-function stage samples a texture at (uv + M*bump).
// A displaced neighbour can create a slope or cancel the original one.
// Input gradients run left to right and top to bottom even on odd lanes.
static inline RS8Color rs8_bump_gradient(RS8Color surface, RS8Color matrix,
                                        RS8Color center, RS8Color across, RS8Color down,
                                        unsigned x, unsigned y)
{
    GRAD_MATH
    RS8UV dx = (x & 1) ? center.xy - across.xy : across.xy - center.xy;
    RS8UV dy = (y & 1) ? center.xy - down.xy : down.xy - center.xy;
    surface.xy += dx.x * matrix.xy + dx.y * matrix.zw;
    surface.zw += dy.x * matrix.xy + dy.y * matrix.zw;
    return surface;
}

static inline float rs8_gradient_lod(RS8Color g, unsigned width, unsigned height)
{
    GRAD_MATH
    RS8UV size = {(float)width, (float)height};
    RS8UV dx = g.xy * size, dy = g.zw * size;
    return rs8_footprint_lod(GRAD_MAX(dx.x*dx.x + dx.y*dx.y, dy.x*dy.x + dy.y*dy.y));
}

// The compatibility path estimates a vector length using the 2D case
// of Jack Ritter's 3D distance approximation (Graphics Gems, 1990).
// Round the mantissa to five fractional bits and use it as the fraction
// of log2. Carrying 32 into the exponent also works below level zero.
static inline float rs8_legacy_length(RS8UV v)
{
    GRAD_MATH
    float a = GRAD_MAX(v.x, -v.x), b = GRAD_MAX(v.y, -v.y);
    return GRAD_MAX(a, b) + GRAD_MIN(a, b) * (11.f / 32.f);
}

static inline float rs8_legacy_level(RS8Color g, unsigned width, unsigned height, int delayed)
{
    GRAD_MATH
    RS8UV size = {(float)width, (float)height};
    float length = GRAD_MAX(rs8_legacy_length(g.xy * size), rs8_legacy_length(g.zw * size));
    unsigned bits = GRAD_BITS(length);
    if (bits < 0x00800000u || bits > 0x7f800000u) return -0x1.fffffep127f;
    if (bits == 0x7f800000u) return 0x1.fffffep127f;
    // For ps_1_x point mip selection, round the biased value. Raising
    // the unrounded footprint by half of one step is equivalent at
    // every half-integer transition. Min and mag filters must match.
    if (delayed)
        return (float)((int)(bits >> 23) - 127) + ((float)(bits & 0x7fffffu) * 0x1p-23f + 1.f / 64.f);
    unsigned fraction = ((bits & 0x7fffffu) + 0x20000u) >> 18;
    return (float)((int)(bits >> 23) - 127) + (float)fraction * (1.f / 32.f);
}

static inline float rs8_legacy_lod(RS8Color g, unsigned width, unsigned height)
{
    return rs8_legacy_level(g, width, height, 0);
}

// Find the minimum along one axis after clipping the other to the
// target. The first and last pixel centres are 0 and extent - 1.
// Never clip to a tile or a Metal work group: every fragment of the
// triangle must use the same origin, including helper lanes.
static inline float rs8_legacy_end(RS8UV a, RS8UV b, float upper)
{
    GRAD_MATH
    if (a.y >= -.5f && a.y <= upper) return a.x;
    float bound = a.y < -.5f ? -.5f : upper;
    if ((a.y < bound && b.y < bound) || (a.y > bound && b.y > bound)) return 0x1.fffffep127f;
    return a.x + (b.x - a.x) * ((bound - a.y) * GRAD_RECIP(b.y - a.y));
}

static inline unsigned rs8_legacy_parity(RS8UV a, RS8UV b, RS8UV c, unsigned extent)
{
    GRAD_MATH
    float upper = (float)extent - .5f;
    float x = GRAD_MIN(a.x, GRAD_MIN(b.x, c.x));
    if ((a.x == x && (a.y < -.5f || a.y > upper)) ||
        (b.x == x && (b.y < -.5f || b.y > upper)) ||
        (c.x == x && (c.y < -.5f || c.y > upper))) {
        float ax = rs8_legacy_end(a, b, upper), bx = rs8_legacy_end(b, c, upper);
        float cx = rs8_legacy_end(c, a, upper), ay = rs8_legacy_end(a, c, upper);
        float by = rs8_legacy_end(b, a, upper), cy = rs8_legacy_end(c, b, upper);
        x = GRAD_MIN(GRAD_MIN(ax, GRAD_MIN(bx, cx)), GRAD_MIN(ay, GRAD_MIN(by, cy)));
    }
    if (!(x > 0.f && x < 65536.f)) return 0;
    unsigned whole = (unsigned)x;
    float tail = x - (float)whole;
    return tail == .5f ? 0 : (whole + (tail > .5f ? 1u : 0u)) & 1u;
}

static inline unsigned rs8_legacy_origin(RS8UV a, RS8UV b, RS8UV c, unsigned extent)
{
    return rs8_legacy_parity(a, b, c, extent >> 16) |
           (rs8_legacy_parity(a.yx, b.yx, c.yx, extent & 65535u) << 1);
}

// Share the top-left lane's footprint over each 2x2 group. Compute its
// weights from the snapped triangle, independently of the current lane.
// The colour and the sample location still use the original weights.
typedef struct { RS8Color weights, step; } RS8Footprint;

static inline RS8Footprint rs8_coarse_group(unsigned origin, unsigned x, unsigned y, RS8UV a, RS8Color rhw,
                                             float x1, float y1, float x2, float y2, float inverse, int affine)
{
    GRAD_MATH
    float u = (float)((int)x - (int)((x ^ origin) & 1u)) - a.x;
    float v = (float)((int)y - (int)((y ^ (origin >> 1)) & 1u)) - a.y;
    float p = (u*y2 - v*x2) * inverse, q = (v*x1 - u*y1) * inverse;
    RS8Color w = {1.f - (p + q), p, q, 0.f};
    if (affine) {
        RS8Color delta = {y2, -y1, -x2, x1};
        RS8Footprint group = {w, delta * inverse};
        return group;
    }
    // The whole group can start outside the triangle. A helper at
    // or behind the pole cannot provide a perspective derivative.
    if (!(w.x * rhw.x + w.y * rhw.y + w.z * rhw.z > 0.f)) {
        RS8Footprint group = {{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}};
        return group;
    }
    RS8Footprint group = {w * rhw, rs8_quad_steps(0, 0, w, rhw, x1, y1, x2, y2, inverse)};
    return group;
}

static inline RS8Color rs8_coarse_steps(unsigned origin, unsigned x, unsigned y, RS8UV a, RS8Color rhw,
                                         float x1, float y1, float x2, float y2, float inverse)
{
    return rs8_coarse_group(origin, x, y, a, rhw, x1, y1, x2, y2, inverse, 0).step;
}

static inline float rs8_quad_lod(RS8Color step, RS8UV a, RS8UV b, RS8UV c,
                                   unsigned width, unsigned height, int legacy)
{
    RS8Color g = rs8_quad_gradient(step, a, b, c);
    return legacy ? rs8_legacy_lod(g, width, height) : rs8_gradient_lod(g, width, height);
}
)
#undef RS8_GRADIENT
#undef GRAD_MATH
#undef GRAD_BITS
#undef GRAD_RECIP
#undef GRAD_MAX
#undef GRAD_MIN
