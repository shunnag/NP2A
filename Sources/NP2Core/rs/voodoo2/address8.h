// Compile the same integer footprint for C and Metal. Address taps
// separately, after choosing the mip and subtracting the half texel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_ADDRESS_CODE
#define RS8_ADDRESS_CODE(...) __VA_ARGS__
#define RS8_FLOOR floorf
#else
#define RS8_FLOOR metal::floor
#endif
RS8_ADDRESS_CODE(
static inline unsigned rs8_border(unsigned u, unsigned v)
{
    return (u >> 16) | (v & 0xffff0000u);
}

// Keep parity on odd mirror repeats. For a border even a 1x1 bilinear
// footprint must be completely outside, not half on its last texel.
static inline float rs8_reduce(float x, unsigned mode)
{
    mode &= 65535u;
    if (mode == 1) return x - RS8_FLOOR(x);
    if (mode == 2) return x - 2.f * RS8_FLOOR(x * .5f);
    return x < 0.f ? -2.f : 2.f;
}

// Return -1 for a border tap only. The caller checks it before forming
// any pointer. n is the current level's extent, in [1, 2048].
static inline int rs8_wrap(int i, int n, unsigned mode)
{
    mode &= 65535u;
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
#undef RS8_FLOOR
#undef RS8_ADDRESS_CODE
