/* Fog table generators for both Windows Glide ABIs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "layout.h"

// These are table bytes, not framebuffer colors. Truncate after
// scaling, as in the original Glide utilities.
static inline uint8_t fog_byte(float fraction)
{
    if (!(fraction > 0)) return 0;
    return fraction >= 1 ? 255 : (uint8_t)(fraction * 255.f);
}

static inline void fog_linear(uint8_t *out, float start, float stop)
{
    if (!out || !(stop > start)) return;
    for (unsigned i = 0; i < 64; ++i)
        out[i] = fog_byte((fog_w(i) - start) / (stop - start));
}

// Compute 1 - exp(-x) once per table entry. The Win32 DLLs are
// freestanding. Evaluate the series on [0, 1/8] and double the
// argument with f(2x) = f(x) * (2 - f(x)). This avoids subtracting
// nearly equal values when the density is very small.
static inline double fog_coverage(double x, int squared)
{
    if (squared) x *= x;
    if (x >= 38) return 1;
    unsigned halves = 0;
    while (x > .125) {
        x *= .5;
        ++halves;
    }
    double f = 1;
    for (unsigned i = 10; i > 1; --i) f = 1 - f * x / i;
    f *= x;
    for (unsigned i = 0; i < halves; ++i) f *= 2 - f;
    return f;
}

static inline void fog_exp(uint8_t *out, float density, int squared)
{
    if (!out || !(density >= 0)) return;
    // Normalize at the last representable distance, not at infinity.
    double last = fog_coverage((double)density * fog_w(63), squared);
    for (unsigned i = 0; i < 64; ++i) {
        double value = fog_coverage((double)density * fog_w(i), squared);
        out[i] = last > 0 ? fog_byte((float)(value / last)) : 0;
    }
}
