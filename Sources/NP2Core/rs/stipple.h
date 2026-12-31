// 3dfx Voodoo2 spec 1.16, fbzMode bits 2 and 12. Screen coordinates
// select one bit in pattern mode. Rotation uses pixel pipeline order.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#if defined(V2_STIPPLE_CODE) || !defined(V2_STIPPLE_H)
#ifndef V2_STIPPLE_CODE
#define V2_STIPPLE_H
#include <stdint.h>
#include <stdbool.h>
#define V2_STIPPLE_CODE(...) __VA_ARGS__
#define V2_STIPPLE_CPU
#endif

V2_STIPPLE_CODE(
static inline unsigned v2_stipple_bit(unsigned x, unsigned y)
{
    return ((y & 3) << 3) | (7 - (x & 7));
}
)
#undef V2_STIPPLE_CODE

#ifdef V2_STIPPLE_CPU
#undef V2_STIPPLE_CPU
static inline uint32_t v2_stipple_advance(uint32_t word, unsigned pixels)
{
    unsigned bits = pixels & 31;
    return bits ? (word << bits) | (word >> (32 - bits)) : word;
}

// Pixel X=0 selects the high bit of the low byte on row 0.
// Rotate reads bit 31 before advancing one bit.
static inline bool v2_stipple_pass(uint32_t *word, bool rotate, unsigned x, unsigned y)
{
    unsigned bit = rotate ? 31 : v2_stipple_bit(x, y);
    bool pass = (*word >> bit) & 1u;
    if (rotate) *word = v2_stipple_advance(*word, 1);
    return pass;
}

enum { ND2_STIPPLE_PATTERN = 1, ND2_STIPPLE_ROTATE = 2, ND2_STIPPLE_TRACK = 3 };
typedef struct { uint32_t mode, word; } ND2Stipple;
static inline bool nd2_stipple_valid(uint32_t mode)
{
    return mode >= ND2_STIPPLE_PATTERN && mode <= ND2_STIPPLE_TRACK;
}

// In disabled mode Glide clears both bits of fbzMode. A programmed
// word keeps rotating, but the common case can advance a whole batch
// at once. An application that never programs the word has no state.
static inline void nd2_stipple_track(ND2Stipple *s, unsigned n)
{
    if (s && s->mode == ND2_STIPPLE_TRACK) s->word = v2_stipple_advance(s->word, n);
}
#endif
#endif
