/* Glide 2/3 TMU state. Keep the saved-state word and its original
 * 0/1/2 modes. A six-bit signed bias has quarter-level precision.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

enum { MIP_OFF, MIP_POINT, MIP_BLEND, MIP_DITHER };

static inline unsigned glide_bias(unsigned word, float value)
{
    if (value != value) return word;
    if (value < -8.f) value = -8.f;
    if (value > 7.75f) value = 7.75f;
    int quarters = (int)(value * 4.f + (value < 0.f ? -.5f : .5f));
    return (word & ~0xfcu) | (((unsigned)quarters & 63) << 2);
}

// Preserve the original low byte in opaque saved states. The upper
// 17 bits store the independent tDetail register.
static inline unsigned glide_detail(unsigned word, int bias, unsigned scale, float maximum)
{
    if (bias < -32 || bias > 31 || scale > 7 || !(maximum >= 0.f && maximum <= 1.f)) return word;
    unsigned t = (unsigned)(maximum * 255.f) | (((unsigned)bias & 63u) << 8) | (scale << 14);
    return (word & 255u) | (t << 8);
}

static inline float glide_lod(unsigned word)
{
    int bits = (int)((word >> 2) & 63);
    return (float)(bits >= 32 ? bits - 64 : bits) * .25f;
}

static inline unsigned glide_selector(unsigned word)
{
    return (word & 3) == MIP_DITHER ? 2 : (word & 3) == MIP_POINT ? 1 : 0;
}
