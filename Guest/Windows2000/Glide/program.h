/* Translate the remaining Glide combine expressions to D3D8 shader tokens.
 * The common case uses one fixed stage and never reaches this compiler.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "combine.h"

typedef struct {
    unsigned count;
    // Version, phase and end. At most six addressing and eight
    // RGB/alpha instruction pairs per phase of a 1.4 shader.
    uint32_t code[3 + 2 * (6 * 3 + 2 * 8 * 5)];
} GlideProgram;

static inline uint32_t pixel_input(unsigned s, int keyed)
{
    uint32_t mod = (s & COMPLEMENT) ? 0x06000000u : 0;
    switch (s & ~COMPLEMENT) {
    case SRC_RGB: return 0x90e40000u | mod;       // v0
    case SRC_ALPHA: return 0x90ff0000u | mod;     // v0.a
    case SRC_TEXTURE: return (keyed ? 0x80e40003u : 0xb0e40000u) | mod; // r3 or t0
    case SRC_TEXTURE_A: return (keyed ? 0x80ff0003u : 0xb0ff0000u) | mod;
    // Use c1 for the inverse. Modifiers on constants are undefined in 1.1.
    case SRC_CONSTANT: return 0xa0e40000u | !!mod;
    case SRC_CONSTANT_A: return 0xa0ff0000u | !!mod;
    case SRC_ONE: return 0xa0e40002u;
    case SRC_Z: return 0x80e40001u | mod;         // r1
    case SRC_LIGHT: return 0x80e40004u | mod;     // r4 after key test
    default: return 0xa0e40003u;
    }
}

static inline uint32_t *emit_channel(uint32_t *p, Equation e, uint32_t dst, int keyed)
{
    const uint32_t r0 = 0x80e40000u;
    uint32_t other = pixel_input(e.other, keyed);
    if (e.sub) {
        *p++ = 3; *p++ = dst; *p++ = other; *p++ = pixel_input(e.sub, keyed); // sub
        other = r0;
    }
    if (!e.f) {
        *p++ = 1; *p++ = dst; *p++ = pixel_input(e.add, keyed); // mov
    } else {
        *p++ = e.add ? 4 : 5; // mad or mul
        *p++ = dst; *p++ = pixel_input(e.f, keyed); *p++ = other;
        if (e.add) *p++ = pixel_input(e.add, keyed);
    }
    if (e.invert) {
        *p++ = 3; *p++ = dst; *p++ = pixel_input(SRC_ONE, keyed); *p++ = r0;
    }
    return p;
}

static inline uint32_t *emit_key_test(uint32_t *p, const Combiner *c, unsigned reg, unsigned set)
{
    const uint32_t r0 = 0x80e40000u, r1 = r0+1, r2 = r0+2, r4 = r0+4, r5 = r0+5;
    const uint32_t rgb = 0x80070000u, one = 0xa0e40002u, match = 0xa0ff0005u;
    if (c->key_source == SRC_CONSTANT) {
        // Keep coverage and early Z even when every fragment reaching
        // the chroma comparator matches. c5.a carries -1/4.
        *p++ = 1; *p++ = rgb+4; *p++ = match;
        *p++ = 0xfffd;
        *p++ = 65; *p++ = 0x800f0004u;
        return p;
    }
    uint32_t high = one;
    if ((c->key_source & ~COMPLEMENT) == SRC_TEXTURE) {
        // Compare with the first representable input for each RGB8
        // step. No bias or multiplication that could round a tie away.
        uint32_t sample = r0 | reg | (c->key_source & COMPLEMENT ? 0x06000000u : 0);
        *p++ = 3; *p++ = rgb+2; *p++ = sample; *p++ = 0xa0e40005u;
        *p++ = 3; *p++ = rgb+1; *p++ = sample; *p++ = 0xa0e40006u;
        high = 0xa0e40007u;
    } else {
        // Colour registers are unavailable in phase one. The vertex
        // stream supplies both distances to the key's RGB8 interval.
        *p++ = 64; *p++ = rgb+2; *p++ = 0xb0e40000u + set;
        *p++ = 64; *p++ = rgb+1; *p++ = 0xb0e40001u + set;
    }
    // Score -1/4 inside the interval, +1 outside. The sum is negative
    // only on a three-channel match. Ignore alpha.
    *p++ = 88; *p++ = rgb+5; *p++ = r2; *p++ = match; *p++ = one;
    *p++ = 88; *p++ = rgb+4; *p++ = r1; *p++ = high; *p++ = r5;
    *p++ = 8; *p++ = rgb+4; *p++ = r4; *p++ = one;
    *p++ = 0xfffd;
    *p++ = 65; *p++ = 0x800f0004u; // texkill r4
    return p;
}

static inline uint32_t *emit_key(uint32_t *p, const Combiner *c)
{
    if ((c->key_source & ~COMPLEMENT) == SRC_TEXTURE) {
        *p++ = 66; *p++ = 0x800f0000u; *p++ = 0xb0e40000u; // texld r0, t0
    }
    p = emit_key_test(p, c, 0, 1);
    if ((equation_inputs(c->rgb) | equation_inputs(c->alpha)) & USE_IMAGE) {
        // Phase one alpha is not retained. Leave r0 free for the result.
        *p++ = 66; *p++ = 0x800f0000u; *p++ = 0xb0e40000u;
        *p++ = 1; *p++ = 0x800f0003u; *p++ = 0x80e40000u;
    }
    return p;
}

// Co-issue disjoint RGB and alpha chains. Within one stage both read
// only the previous stage and their own channel of the temporary.
// The emitters below use only MOV, SUB, MUL and MAD.
static inline uint32_t *emit_paired(uint32_t *p, const uint32_t *rgb, const uint32_t *rend,
                                  const uint32_t *alpha, const uint32_t *aend)
{
    while (rgb < rend || alpha < aend) {
        int pair = rgb < rend;
        if (pair) {
            unsigned n = *rgb == 1 ? 3 : *rgb == 4 ? 5 : 4;
            while (n--) *p++ = *rgb++;
        }
        if (alpha < aend) {
            unsigned n = *alpha == 1 ? 3 : *alpha == 4 ? 5 : 4;
            *p++ = *alpha++ | (pair ? 0x40000000u : 0);
            while (--n) *p++ = *alpha++;
        }
    }
    return p;
}

static inline void finish_combine(GlideProgram *program, uint32_t *p, const Combiner *c,
                                  int phase_shader, int paired)
{
    if (c->inputs & USE_DEPTH) {
        // v1.r carries the high byte of iterated Z. Leave v1.a for fog.
        *p++ = 8; *p++ = 0x800f0001u; *p++ = 0x90e40001u; *p++ = 0xa0e40004u;
    }
    if (paired) {
        uint32_t rgb[13], a[13]; // sub, mad, sub
        uint32_t *rend = emit_channel(rgb, c->rgb, 0x80070000u, phase_shader);
        uint32_t *aend = emit_channel(a, c->alpha, 0x80080000u, phase_shader);
        p = emit_paired(p, rgb, rend, a, aend);
    } else {
        p = emit_channel(p, c->rgb, 0x80070000u, phase_shader);
        p = emit_channel(p, c->alpha, 0x80080000u, phase_shader);
    }
    *p++ = 0xffff;
    program->count = (unsigned)(p - program->code);
}

static inline void compile_combine(GlideProgram *program, const Combiner *c)
{
    uint32_t *p = program->code;
    int keyed = c->key_source != 0;
    *p++ = keyed ? 0xffff0104u : 0xffff0101u;
    if (keyed) p = emit_key(p, c);
    else if (c->inputs & USE_IMAGE) {
        *p++ = 66; *p++ = 0xb00f0000u; // tex t0
    }
    finish_combine(program, p, c, keyed, 0);
}

// Smallest binary32 x with trunc(x * 255 + .5) >= n. At the first
// transition, the final add rounds the preceding float up to 1.0.
static inline float key_transition(unsigned n)
{
    if (!n) return 0.f;
    if (n == 1) return 0x1.0101p-9f;
    return (n - .5f) / 255.f;
}

static inline void combine_constants(float c[8][4], uint32_t color, KeyRange range)
{
    for (unsigned i = 0; i != 4; ++i) {
        unsigned shift = i == 3 ? 24 : 16 - i * 8;
        c[0][i] = ((color >> shift) & 255) * (1.f / 255.f);
        c[1][i] = 1.f - c[0][i];
        c[2][i] = 1.f;
        c[3][i] = 0.f;
        c[4][i] = i == 0 ? 1.f : 0.f;
        unsigned low = (range.low >> shift) & 255, high = (range.high >> shift) & 255;
        c[5][i] = i == 3 ? -.25f : key_transition(low);
        // ps_1_4 constants are in [-1,1]. At 255 the upper endpoint
        // itself belongs to the matching interval.
        c[6][i] = high == 255 ? 1.f : key_transition(high+1);
        c[7][i] = high == 255 ? -.25f : 1.f;
    }
}
