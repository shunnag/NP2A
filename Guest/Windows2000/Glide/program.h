/* Translate the remaining Glide combine expressions to D3D8 shader tokens.
 * The common case uses one fixed stage and never reaches this compiler.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "combine.h"

typedef struct {
    unsigned count;
    // version, tex, dp3, up to three instructions per channel, end
    uint32_t code[1 + 2 + 4 + 2 * (4 + 5 + 4) + 1];
} GlideProgram;

static inline uint32_t pixel_input(unsigned s)
{
    uint32_t mod = (s & COMPLEMENT) ? 0x06000000u : 0;
    switch (s & ~COMPLEMENT) {
    case SRC_RGB: return 0x90e40000u | mod;       // v0
    case SRC_ALPHA: return 0x90ff0000u | mod;     // v0.a
    case SRC_TEXTURE: return 0xb0e40000u | mod;   // t0
    case SRC_TEXTURE_A: return 0xb0ff0000u | mod;
    // Use c1 for the inverse. Modifiers on constants are undefined in 1.1.
    case SRC_CONSTANT: return 0xa0e40000u | !!mod;
    case SRC_CONSTANT_A: return 0xa0ff0000u | !!mod;
    case SRC_ONE: return 0xa0e40002u;
    case SRC_Z: return 0x80e40001u | mod;         // r1
    default: return 0xa0e40003u;
    }
}

static inline uint32_t *emit_channel(uint32_t *p, Equation e, uint32_t dst)
{
    const uint32_t r0 = 0x80e40000u;
    uint32_t other = pixel_input(e.other);
    if (e.sub) {
        *p++ = 3; *p++ = dst; *p++ = other; *p++ = pixel_input(e.sub); // sub
        other = r0;
    }
    if (!e.f) {
        *p++ = 1; *p++ = dst; *p++ = pixel_input(e.add); // mov
    } else {
        *p++ = e.add ? 4 : 5; // mad or mul
        *p++ = dst; *p++ = pixel_input(e.f); *p++ = other;
        if (e.add) *p++ = pixel_input(e.add);
    }
    if (e.invert) {
        *p++ = 3; *p++ = dst; *p++ = pixel_input(SRC_ONE); *p++ = r0;
    }
    return p;
}

static inline void compile_combine(GlideProgram *program, const Combiner *c)
{
    uint32_t *p = program->code;
    *p++ = 0xffff0101u;
    if (c->inputs & USE_IMAGE) {
        *p++ = 66; *p++ = 0xb00f0000u; // tex t0
    }
    if (c->inputs & USE_DEPTH) {
        // v1.r carries the high byte of iterated Z. Leave v1.a for fog.
        *p++ = 8; *p++ = 0x800f0001u; *p++ = 0x90e40001u; *p++ = 0xa0e40004u;
    }
    p = emit_channel(p, c->rgb, 0x80070000u);
    p = emit_channel(p, c->alpha, 0x80080000u);
    *p++ = 0xffff;
    program->count = (unsigned)(p - program->code);
}

static inline void combine_constants(float c[5][4], uint32_t color)
{
    for (unsigned i = 0; i != 4; ++i) {
        unsigned shift = i == 3 ? 24 : 16 - i * 8;
        c[0][i] = ((color >> shift) & 255) * (1.f / 255.f);
        c[1][i] = 1.f - c[0][i];
        c[2][i] = 1.f;
        c[3][i] = 0.f;
        c[4][i] = i == 0 ? 1.f : 0.f;
    }
}
