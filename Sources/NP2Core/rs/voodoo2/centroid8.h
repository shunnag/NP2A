// Multisample interpolation on the same snapped grid in Metal and C.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_SAMPLE_CODE
#define RS8_SAMPLE_CODE(...) __VA_ARGS__
#define SAMPLE_MATH _Pragma("clang fp contract(off)")
typedef float RS8Weights __attribute__((ext_vector_type(4)));
#endif
RS8_SAMPLE_CODE(
// Offset from the D3D integer pixel centre in 1/256 pixel units.
// A diagonal pair, a rotated grid and a regular 3 by 3 grid. Shared edges
// keep the top-left rule. Round thirds to the nearest 1/16 pixel (5/16).
typedef struct { int x, y; } RS8Offset;
static inline RS8Offset rs8_offset(unsigned position)
{
    const RS8Offset pattern[16] = {
        {0, 0}, {64, 64}, {-64, -64},
        {-32, -96}, {96, -32}, {-96, 32}, {32, 96},
        {-80, -80}, {0, -80}, {80, -80},
        {-80,   0}, {0,   0}, {80,   0},
        {-80,  80}, {0,  80}, {80,  80}
    };
    return pattern[position & 15];
}

// The incoming edge value is hi * 65536 + lo at the covered sample.
// Translating by at most 192/256 pixel on either axis keeps the
// correction within signed 32 bits even at opposite guard-band limits.
typedef struct { int hi, lo, dx, dy; } RS8SampleEdge;
typedef struct { float value; int outside, hi, lo; } RS8EdgeValue;
static inline RS8EdgeValue rs8_at_offset(RS8SampleEdge e, int x, int y)
{
    SAMPLE_MATH
    int correction = e.lo + e.dx * y - e.dy * x;
    int hi = e.hi + (correction >> 16), lo = correction & 65535;
    int exclusive = e.dy > 0 || (e.dy == 0 && e.dx <= 0);
    RS8EdgeValue result = {(float)hi * 65536.f + (float)lo,
                           hi < 0 || (!hi && !lo && exclusive), hi, lo};
    return result;
}

typedef struct { RS8Weights weights, high, low; } RS8Location;
static inline RS8Location rs8_at_position(RS8SampleEdge a, RS8SampleEdge b, RS8SampleEdge c,
                                         RS8Offset from, unsigned position, float inverse)
{
    SAMPLE_MATH
    RS8Offset to = rs8_offset(position);
    int x = to.x - from.x, y = to.y - from.y;
    RS8EdgeValue u = rs8_at_offset(a,x,y), v = rs8_at_offset(b,x,y), w = rs8_at_offset(c,x,y);
    RS8Weights weights = {u.value * inverse, v.value * inverse, w.value * inverse,
                          (u.outside || v.outside || w.outside) ? 0.f : 1.f};
    // Keep the split values for alpha-tested affine UVs. Rounding
    // an edge before interpolation can change the pass/fail decision.
    RS8Location out = {weights, {(float)u.hi, (float)v.hi, (float)w.hi, 0},
                                {(float)u.lo, (float)v.lo, (float)w.lo, 0}};
    return out;
}

typedef struct { RS8Weights center, interior, high, low; } RS8Interpolants;
static inline RS8Interpolants rs8_interpolants(RS8SampleEdge a, RS8SampleEdge b, RS8SampleEdge c,
                                               unsigned pass, float inverse, RS8Weights rhw)
{
    SAMPLE_MATH
    unsigned position = pass & 15, mask = (pass >> 4) & 511;
    unsigned first = position < 3 ? 1 : position < 7 ? 3 : 7;
    unsigned count = first == 1 ? 2 : first == 3 ? 4 : 9;
    RS8Offset from = rs8_offset(position);
    RS8Location p = rs8_at_position(a,b,c,from,0,inverse);
    RS8Weights w = p.weights;
    RS8Interpolants result = {w,w,p.high * 65536.f,p.low};
    // All invocations for a pixel pick the same location. With an
    // explicit mask even a fully covered pixel selects an enabled tap.
    if (!w.w || mask != (1u << count) - 1) {
        for (unsigned i=0; i<count; ++i) if (mask & (1u << i)) {
            RS8Weights t = rs8_at_position(a,b,c,from,first+i,inverse).weights;
            if (t.w) {
                result.interior = t;
                // A very narrow perspective triangle can put an
                // extrapolated centre on the wrong side of W=0.
                if (!(w.x*rhw.x + w.y*rhw.y + w.z*rhw.z > 0.f)) result.center = t;
                return result;
            }
        }
    }
    result.interior.w = 0.f;
    return result;
}
)
#undef RS8_SAMPLE_CODE
#undef SAMPLE_MATH
