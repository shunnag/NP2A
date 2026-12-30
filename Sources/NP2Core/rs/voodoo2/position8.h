// Shared fixed-function transform for the CPU and the Metal vertex stage.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_CAMERA_POSITION
#define RS8_CAMERA_POSITION(...) __VA_ARGS__
#define CAMERA_VECTOR RS8Vec
#define CAMERA_ROWS const RS8Vec *
#define CAMERA_FMA __builtin_elementwise_fma
#else
#define CAMERA_VECTOR float4
#define CAMERA_ROWS constant float4 *
#define CAMERA_FMA fma
#endif

RS8_CAMERA_POSITION(
// A large translation and the products can almost cancel. Preserve
// the low part of each fused multiply-add until all three axes
// have contributed. The initial pair holds the homogeneous term.
static inline CAMERA_VECTOR rs8_position_sum(CAMERA_VECTOR p, CAMERA_ROWS m,
                                            CAMERA_VECTOR sum, CAMERA_VECTOR tail)
{
    for (unsigned i = 0; i < 3; ++i) {
        CAMERA_VECTOR coord = (CAMERA_VECTOR)p[i];
        CAMERA_VECTOR next = CAMERA_FMA(coord, m[i], sum);
        // TwoDiff(sum, next) recovers the subtraction residual even
        // when the product is larger than the running sum.
        CAMERA_VECTOR delta = sum - next;
        CAMERA_VECTOR back = sum - delta;
        CAMERA_VECTOR error = (sum - (delta + back)) + (back - next);
        tail += CAMERA_FMA(coord, m[i], delta) + error;
        sum = next;
    }
    return sum + tail;
}

static inline CAMERA_VECTOR rs8_camera_position(CAMERA_VECTOR p, CAMERA_ROWS m)
{
    return rs8_position_sum(p, m, m[3], (CAMERA_VECTOR)0.f);
}

static inline CAMERA_VECTOR rs8_clip_position(CAMERA_VECTOR p, CAMERA_ROWS m)
{
    // W is usually one. A non-affine world or view transform or
    // blended position can also deliver a non-unit W to projection.
    if (p.w == 1.f) return rs8_camera_position(p, m);
    CAMERA_VECTOR w = (CAMERA_VECTOR)p.w, sum = w * m[3];
    return rs8_position_sum(p, m, sum, CAMERA_FMA(w, m[3], -sum));
}
)
#undef CAMERA_FMA
#undef CAMERA_ROWS
#undef CAMERA_VECTOR
#undef RS8_CAMERA_POSITION
