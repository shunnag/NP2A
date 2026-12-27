// D3D8/9 packed depth and stencil. Shared by CPU and Metal.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_DEPTH_CODE
#define RS8_DEPTH_CODE(...) __VA_ARGS__
#define DS_COMPARE rs8_compare
#endif
RS8_DEPTH_CODE(
static inline unsigned rs8_z24(float z)
{
    if (!(z > 0.f)) return 0;
    if (z >= 1.f) return 0xffffff;
    // Round z*(2^24-1) once. A float multiply followed by +0.5
    // skips odd codes in the upper half and can overflow at 1.0.
    float scaled = z * 16777216.f;
    unsigned whole = (unsigned)scaled;
    float delta = (scaled - (float)whole) - z;
    return whole + (delta >= .5f) - (delta < -.5f);
}

static inline unsigned rs8_stencil_op(unsigned op, unsigned old, unsigned ref)
{
    switch (op) {
    case 2: return 0;
    case 3: return ref;
    case 4: return old < 255 ? old + 1 : 255;
    case 5: return old ? old - 1 : 0;
    case 6: return old ^ 255u;
    case 7: return (old + 1) & 255u;
    case 8: return (old - 1) & 255u;
    default: return old;
    }
}

typedef struct { unsigned value, passed; } RS8DepthResult;

// Alpha test and shader discard precede every stencil update, including
// the FAIL and ZFAIL operations. The reference is the left operand.
// A zero Z comparison denotes a disabled depth buffer.
static inline RS8DepthResult rs8_test_ds(RS8Depth9 s, unsigned old, unsigned z,
                                         unsigned compare_z, unsigned write_z)
{
    unsigned mask = old & 255u;
    unsigned st = !s.func || DS_COMPARE(s.func, s.reference & s.read_mask, mask & s.read_mask);
    unsigned pass = st && (!compare_z || DS_COMPARE(compare_z, z, old >> 8));
    if (s.func) {
        unsigned op = !st ? s.fail : !pass ? s.zfail : s.pass;
        unsigned next = rs8_stencil_op(op, mask, s.reference);
        mask ^= (mask ^ next) & s.write_mask;
    }
    unsigned depth = pass && compare_z && write_z ? z : old >> 8;
    RS8DepthResult result = {(depth << 8) | mask, pass};
    return result;
}
)
#undef DS_COMPARE
#undef RS8_DEPTH_CODE
