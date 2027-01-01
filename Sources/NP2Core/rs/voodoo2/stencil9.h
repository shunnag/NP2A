// Packed stencil and depth tests shared by CPU, Metal and Glide LFB.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_DEPTH_CODE(
static inline unsigned rs8_stencil_op(unsigned op, unsigned old, unsigned ref, unsigned limit)
{
    switch (op) {
    case 2: return 0;
    case 3: return ref;
    case 4: return old < limit ? old + 1 : limit;
    case 5: return old ? old - 1 : 0;
    case 6: return old ^ limit;
    case 7: return (old + 1) & limit;
    case 8: return (old - 1) & limit;
    default: return old;
    }
}

// Glide reports Z failures independently of stencil rejection.
typedef struct { unsigned value, passed, stencil_passed; } RS8DepthResult;

// Tag the validated per-draw copy only. A one-bit write mask on D24S8
// still has eight-bit arithmetic, even with stencil testing disabled.
enum { RS8_STENCIL1 = 0x53310000u };
static inline unsigned rs8_is_s1(RS8Depth9 s)
{
    return (s.write_mask & ~1u) == RS8_STENCIL1;
}

// Internal tag, never accepted as a guest stencil mask. D32F has no
// stencil bits. Transfer the IEEE word unchanged through the D24S8 plane.
enum { RS8_FLOAT_Z = 0x5a333246u };
static inline unsigned rs8_is_float_z(RS8Depth9 s)
{
    return s.write_mask == RS8_FLOAT_Z;
}

enum { RS8_UNORM_Z = 0x5a333255u };
static inline unsigned rs8_is_z32u(RS8Depth9 s)
{
    return s.write_mask == RS8_UNORM_Z;
}

// Internal format tag. Preserve all eight bits of the write mask.
enum { RS8_Z20E4 = 0x46323400u };
static inline unsigned rs8_is_z20e4(RS8Depth9 s)
{
    return (s.write_mask & ~255u) == RS8_Z20E4;
}

// A lock can expose arbitrary float bits. Depth produced by the
// rasterizer is finite, nonnegative and clamped. Compare its bits in
// unsigned order, preserving subnormals and treating -0 as +0.
static inline unsigned rs8_compare_float_z(unsigned op, unsigned z, unsigned old)
{
    if (old <= 0x7f800000u) return DS_COMPARE(op, z, old);
    if ((old & 0x7fffffffu) > 0x7f800000u) return op == 6 || op == 8;
    if (old == 0x80000000u) return DS_COMPARE(op, z, 0u);
    return DS_COMPARE(op, 1u, 0u);
}

static inline RS8Depth9 rs8_stencil_side(RS8Depth9 s, unsigned back)
{
    if (back && s.d24s8 > 1) {
        s.func = (s.d24s8 >> 4) & 15;
        s.fail = (s.d24s8 >> 8) & 15;
        s.zfail = (s.d24s8 >> 12) & 15;
        s.pass = s.d24s8 >> 16;
    }
    if (s.d24s8) s.d24s8 = 1;
    return s;
}

// Alpha test and shader discard precede every stencil update, including
// the FAIL and ZFAIL operations. The reference is the left operand.
// A zero Z comparison denotes a disabled depth buffer.
// Compare-to-bias uses a constant reference and writes the interpolant.
static inline RS8DepthResult rs8_test_ds_ref(RS8Depth9 s, unsigned old, unsigned z, unsigned ref_z,
                                             unsigned compare_z, unsigned write_z)
{
    if (rs8_is_float_z(s) || rs8_is_z32u(s)) {
        unsigned pass = !compare_z || (rs8_is_z32u(s) ? DS_COMPARE(compare_z, ref_z, old) :
                                                       rs8_compare_float_z(compare_z, ref_z, old));
        RS8DepthResult result = {pass && compare_z && write_z ? z : old, pass, 1};
        return result;
    }
    unsigned narrow = rs8_is_s1(s);
    unsigned shift = narrow ? 1u : 8u;
    unsigned mask = old & (narrow ? 1u : 255u);
    unsigned st = !s.func || DS_COMPARE(s.func, s.reference & s.read_mask, mask & s.read_mask);
    unsigned pass = st && (!compare_z || DS_COMPARE(compare_z, ref_z, old >> shift));
    if (s.func) {
        unsigned op = !st ? s.fail : !pass ? s.zfail : s.pass;
        // The validated D24X4S4 mask carries a format tag above the
        // low byte. Keep X out of arithmetic, including DECRSAT at zero.
        unsigned limit = narrow ? 1u : s.write_mask > 255u && !rs8_is_z20e4(s) ? 15u : 255u;
        unsigned next = rs8_stencil_op(op, mask & limit, s.reference, limit);
        mask ^= (mask ^ next) & (s.write_mask & limit);
    }
    unsigned depth = pass && compare_z && write_z ? z : old >> shift;
    RS8DepthResult result = {(depth << shift) | mask, pass, st};
    return result;
}

static inline RS8DepthResult rs8_test_ds(RS8Depth9 s, unsigned old, unsigned z,
                                         unsigned compare_z, unsigned write_z)
{
    return rs8_test_ds_ref(s, old, z, z, compare_z, write_z);
}
)
