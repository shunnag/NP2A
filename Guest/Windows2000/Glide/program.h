/* Translate the remaining Glide combine expressions to D3D8 shader tokens.
 * The common case uses one fixed stage and never reaches this compiler.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "combine.h"

typedef struct {
    unsigned count;
    // version, key comparison and phase, texture load, dp3, two channels, end
    uint32_t code[1 + 34 + 1 + 2 + 6 + 4 + 2 * (4 + 5 + 4) + 1];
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

static inline uint32_t *emit_key(uint32_t *p, const Combiner *c)
{
    const uint32_t r0 = 0x80e40000u, r1 = r0+1, r2 = r0+2, r3 = r0+3, r4 = r0+4;
    const uint32_t rgb = 0x80070000u, one = 0xa0e40002u, zero = one+1, half_byte = 0xa0ff0004u;
    if ((c->key_source & ~COMPLEMENT) == SRC_TEXTURE) {
        *p++ = 66; *p++ = 0x800f0000u; *p++ = 0xb0e40000u; // texld r0, t0
        // Match RGB8 packing even at bilinear half-steps. Scale the
        // comparison by 1/256 so both endpoints are exact in binary32.
        *p++ = 4; *p++ = rgb+1; *p++ = r0 | (c->key_source & COMPLEMENT ? 0x06000000u : 0);
        *p++ = 0xa0e40007u; *p++ = half_byte;
        *p++ = 3; *p++ = rgb+2; *p++ = r1; *p++ = 0xa0e40005u;
        *p++ = 3; *p++ = rgb+1; *p++ = r1; *p++ = 0xa0e40006u;
    } else {
        // Colour registers are unavailable in phase one. The vertex
        // stream supplies both distances to the key's RGB8 interval.
        *p++ = 64; *p++ = rgb+2; *p++ = 0xb0e40001u; // texcrd r2.rgb, t1
        *p++ = 64; *p++ = rgb+1; *p++ = 0xb0e40002u; // texcrd r1.rgb, t2
    }
    // Each channel matches in [-0.5, +0.5). Count the channels outside
    // that interval. Kill only a three-channel match, ignoring alpha.
    *p++ = 88; *p++ = rgb+3; *p++ = r2; *p++ = zero; *p++ = one;
    *p++ = 88; *p++ = rgb+4; *p++ = r1; *p++ = one; *p++ = r3;
    *p++ = 8; *p++ = rgb+3; *p++ = r4; *p++ = one;
    *p++ = 3; *p++ = rgb+4; *p++ = r3; *p++ = half_byte;
    *p++ = 0xfffd;
    *p++ = 65; *p++ = 0x800f0004u; // texkill r4
    if ((equation_inputs(c->rgb) | equation_inputs(c->alpha)) & USE_IMAGE) {
        // Phase one alpha is not retained. Leave r0 free for the result.
        *p++ = 66; *p++ = 0x800f0000u; *p++ = 0xb0e40000u;
        *p++ = 1; *p++ = 0x800f0003u; *p++ = r0;
    }
    return p;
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
    if (c->inputs & USE_DEPTH) {
        // v1.r carries the high byte of iterated Z. Leave v1.a for fog.
        *p++ = 8; *p++ = 0x800f0001u; *p++ = 0x90e40001u; *p++ = 0xa0e40004u;
    }
    p = emit_channel(p, c->rgb, 0x80070000u, keyed);
    p = emit_channel(p, c->alpha, 0x80080000u, keyed);
    *p++ = 0xffff;
    program->count = (unsigned)(p - program->code);
}

static inline void combine_constants(float c[8][4], uint32_t color, uint32_t key)
{
    for (unsigned i = 0; i != 4; ++i) {
        unsigned shift = i == 3 ? 24 : 16 - i * 8;
        c[0][i] = ((color >> shift) & 255) * (1.f / 255.f);
        c[1][i] = 1.f - c[0][i];
        c[2][i] = 1.f;
        c[3][i] = 0.f;
        c[4][i] = i == 0 ? 1.f : i == 3 ? .5f / 256.f : 0.f;
        c[5][i] = ((key >> shift) & 255) * (1.f / 256.f);
        c[6][i] = c[5][i] + 1.f / 256.f;
        c[7][i] = 255.f / 256.f;
    }
}
