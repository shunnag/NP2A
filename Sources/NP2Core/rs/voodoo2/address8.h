// Compile the same integer footprint for C and Metal. Address taps
// separately, after choosing the mip and subtracting the half texel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_ADDRESS_CODE
#define RS8_ADDRESS_CODE(...) __VA_ARGS__
#define RS8_FLOOR floorf
#define RS8_NEAREST_EVEN __builtin_roundevenf
#else
#define RS8_FLOOR metal::floor
#define RS8_NEAREST_EVEN metal::rint
#endif
RS8_ADDRESS_CODE(
// A fixed-function material or program sampler packs the target extent
// for discrete mip selection. The high bit selects five-bit weights.
// Generated sprite coordinates use the sentinel 1 and no extent.
// Targets are at most 1024 rows. The next bit distinguishes fixed
// cascades from pixel programs, which round after the sampler bias.
enum { RS8_FILTER_5 = 0x80000000u, RS8_FIXED_LOD = 0x40000000u };
static inline unsigned rs8_mip_extent(unsigned sampling)
{
    unsigned size = sampling & ~(RS8_FILTER_5 | RS8_FIXED_LOD);
    return size > 1 ? size : 0;
}

// Round in texel units at the chosen level, after the half-texel
// shift. At a carry, address the next tap using the original wrap
// mode. Negative repeats and half steps use the same rule as positives.
static inline float rs8_five_bit_position(float pos)
{
    return RS8_NEAREST_EVEN(pos * 32.f) * (1.f / 32.f);
}

static inline unsigned rs8_border(unsigned u, unsigned v)
{
    return (u >> 16) | (v & 0xffff0000u);
}

// Keep parity on odd mirror repeats. For a border even a 1x1 bilinear
// footprint must be completely outside, not half on its last texel.
static inline float rs8_reduce(float x, unsigned mode)
{
    mode &= 255u;
    if (mode == 1) return x - RS8_FLOOR(x);
    if (mode == 2) return x - 2.f * RS8_FLOOR(x * .5f);
    return x < 0.f ? -2.f : 2.f;
}

// Return -1 for a border tap only. The caller checks it before forming
// any pointer. n is the current level's extent, in [1, 4096].
static inline int rs8_wrap(int i, int n, unsigned mode)
{
    mode &= 255u;
    if (mode == 1) {
        if (!(n & (n - 1))) return i & (n - 1);
        int wrapped = i % n;
        return wrapped < 0 ? wrapped + n : wrapped;
    }
    if (mode == 3) return i < 0 ? 0 : i < n ? i : n - 1;
    if (mode == 4) return i < 0 || i >= n ? -1 : i;
    if (i < 0) i = ~i;
    if (mode == 5) return i < n ? i : n - 1;
    int period = n + n;
    i = n & (n - 1) ? i % period : i & (period - 1);
    return i < n ? i : period - i - 1;
}
)
#undef RS8_NEAREST_EVEN
#undef RS8_FLOOR
#undef RS8_ADDRESS_CODE
