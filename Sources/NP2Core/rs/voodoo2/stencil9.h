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
    unsigned mask = old & 255u;
    unsigned st = !s.func || DS_COMPARE(s.func, s.reference & s.read_mask, mask & s.read_mask);
    unsigned pass = st && (!compare_z || DS_COMPARE(compare_z, ref_z, old >> 8));
    if (s.func) {
        unsigned op = !st ? s.fail : !pass ? s.zfail : s.pass;
        // The validated D24X4S4 mask carries a format tag above the
        // low byte. Keep X out of arithmetic, including DECRSAT at zero.
        unsigned limit = s.write_mask > 255u ? 15u : 255u;
        unsigned next = rs8_stencil_op(op, mask & limit, s.reference, limit);
        mask ^= (mask ^ next) & (s.write_mask & limit);
    }
    unsigned depth = pass && compare_z && write_z ? z : old >> 8;
    RS8DepthResult result = {(depth << 8) | mask, pass, st};
    return result;
}

static inline RS8DepthResult rs8_test_ds(RS8Depth9 s, unsigned old, unsigned z,
                                         unsigned compare_z, unsigned write_z)
{
    return rs8_test_ds_ref(s, old, z, z, compare_z, write_z);
}
)
