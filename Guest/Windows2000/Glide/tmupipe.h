/* Two independent Glide texture units. The distant unit (1) feeds unit 0.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "program.h"

enum {
    SRC_TMU1 = SRC_Z+1, SRC_TMU1_A, SRC_UPPER, SRC_UPPER_A,
    SRC_DETAIL0 = SRC_LIGHT+1, SRC_FRACTION0, SRC_DETAIL1, SRC_FRACTION1,
    USE_SECOND = 32, USE_BOTH = USE_IMAGE | USE_SECOND,
    NEED_COLOR = 1, NEED_OPACITY = 2
};
typedef struct { uint8_t rgb, rf, alpha, af, inverse_rgb, inverse_alpha; } TexOp;
typedef struct {
    Equation high[2], low[2];
    unsigned needs_high[2], needs_low, textures, factors;
} TexturePipe;

static inline unsigned uses_pair(Equation e, unsigned source)
{
    unsigned used = 0, input[] = {e.f, e.other, e.sub, e.add};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned v = input[i] & ~COMPLEMENT;
        if (v == source) used |= NEED_COLOR;
        if (v == source+1) used |= NEED_OPACITY;
    }
    return used;
}

static inline Equation texture_eq(TexOp op, unsigned alpha, unsigned texel, unsigned incoming,
                                  unsigned a, unsigned detail)
{
    Combine stage = {alpha ? op.alpha : op.rgb, alpha ? op.af : op.rf, 0,0,0};
    // The last TMU has no incoming signal. Only RS-GPU with the TMU
    // extension can provide these factors after perspective division.
    Equation e = equation(&stage, texel+alpha, alpha ? a : incoming, texel+1, a,
                          detail ? detail+1 : 0, detail);
    if (!e.other && e.sub && !e.add) return (Equation){0};
    if (!e.other && e.sub && e.sub == e.add) {
        // local - factor * local = (1-factor) * local
        unsigned f = inverse_source(e.f);
        if (!f) return (Equation){0};
        return (Equation){f,e.sub,0,0,0};
    }
    return e;
}

// Resolve a simple pass-through or constant without reserving a register.
static inline unsigned upper_output(Equation e, unsigned channel, int invert)
{
    unsigned src = e.f ? SRC_UPPER + channel : e.add;
    return invert ? inverse_source(src) : src;
}

static inline void split_filters(TexturePipe *pipe, unsigned split)
{
    // Interpolate the resident image. Synthesizing the missing level
    // first would shift the centres used for bilinear filtering.
    if (pipe->textures & USE_IMAGE) pipe->factors |= split & 1;
    if (pipe->textures & USE_SECOND) pipe->factors |= split & 2;
}

static inline void texture_pipe(TexturePipe *out, const TexOp *op, Combiner *c, int ps14, int tmu,
                                unsigned split)
{
    if (!ps14 || !(c->inputs & USE_IMAGE) ||
        (!(split & 1) && op[0].rgb == 1 && op[0].alpha == 1 && !(c->inputs & USE_LIGHT))) {
        // No texture instructions to compile. Leave the unused equations alone.
        out->needs_low = 0;
        out->factors = 0;
        return;
    }
    TexturePipe pipe = {0};
    pipe.needs_low = uses_pair(c->rgb, SRC_TEXTURE) | uses_pair(c->alpha, SRC_TEXTURE);
    if (c->inputs & USE_LIGHT) pipe.needs_low |= NEED_OPACITY;
    if ((c->key_source & ~COMPLEMENT) == SRC_TEXTURE) pipe.needs_low |= NEED_COLOR;
    for (unsigned j = 0; j < 2; ++j)
        pipe.high[j] = texture_eq(op[1], j, SRC_TMU1, 0, 0, tmu ? SRC_DETAIL1 : 0);
    unsigned rgb = upper_output(pipe.high[0], 0, op[1].inverse_rgb);
    unsigned a = upper_output(pipe.high[1], 1, op[1].inverse_alpha);
    for (unsigned j = 0; j < 2; ++j) {
        if (!(pipe.needs_low & (1u << j))) continue;
        Equation e = texture_eq(op[0], j, SRC_TEXTURE, rgb, a, tmu ? SRC_DETAIL0 : 0);
        pipe.low[j] = e;
        pipe.needs_high[j] = uses_pair(e, SRC_UPPER);
        if (uses_pair(e, SRC_TEXTURE)) pipe.textures |= USE_IMAGE;
        if (uses_pair(e, SRC_TMU1) || pipe.needs_high[j]) pipe.textures |= USE_SECOND;
        if (uses_pair(e, SRC_DETAIL0)) pipe.factors |= 1;
    }
    for (unsigned j = 0; j < 2; ++j)
        if (((pipe.needs_high[0] | pipe.needs_high[1]) & (1u << j)) &&
            uses_pair(pipe.high[j], SRC_DETAIL1)) pipe.factors |= 2;
    if (pipe.factors & 1) pipe.textures |= USE_IMAGE;
    if (pipe.factors & 2) pipe.textures |= USE_SECOND;
    if (split) split_filters(&pipe, split);
    c->inputs = (c->inputs & ~USE_BOTH) | pipe.textures;
    *out = pipe;
}

// r0/r1 hold samples, r2 the upstream result, r3 the final texture.
// Do not saturate a subtraction that still feeds a multiply-add.
static inline uint32_t texture_input(unsigned src)
{
    unsigned s = src & ~COMPLEMENT;
    if (s < 2) return pixel_input(s, 0);
    if (s >= SRC_DETAIL0) {
        unsigned i = s - SRC_DETAIL0;
        return (i & 1 ? 0x80550004u : 0x80000004u) | (i >> 1) | (src & COMPLEMENT ? 0x06000000u : 0);
    }
    unsigned reg = s >= SRC_UPPER ? 2 : s >= SRC_TMU1 ? 1 : 0;
    int a = s == SRC_TEXTURE_A || s == SRC_TMU1_A || s == SRC_UPPER_A;
    return (a ? 0x80ff0000u : 0x80e40000u) | reg | (src & COMPLEMENT ? 0x06000000u : 0);
}

static inline uint32_t *emit_texture_eq(uint32_t *p, Equation e, unsigned target, unsigned alpha)
{
    uint32_t dst = (alpha ? 0x80080000u : 0x80070000u) | target;
    if (!e.f) {
        *p++ = 1; *p++ = dst; *p++ = texture_input(e.add);
        return p;
    }
    uint32_t other = texture_input(e.other);
    if (e.sub && !e.other) {
        // In the last unit the incoming colour is zero. MAD with
        // -local folds the subtraction into its only instruction.
        other = texture_input(e.sub) | 0x01000000u;
    } else if (e.sub) {
        *p++ = 3; *p++ = dst; *p++ = other; *p++ = texture_input(e.sub);
        other = 0x80e40000u | target;
    }
    *p++ = e.add ? 4 : 5;
    *p++ = dst | 0x00100000u; // _sat
    *p++ = texture_input(e.f); *p++ = other;
    if (e.add) *p++ = texture_input(e.add);
    return p;
}

static inline uint32_t *emit_unit(uint32_t *p, const Equation eq[2], unsigned target, unsigned channels)
{
    if (channels == (NEED_COLOR | NEED_OPACITY)) {
        uint32_t rgb[9], a[9]; // sub, mad
        uint32_t *rend = emit_texture_eq(rgb, eq[0], target, 0);
        uint32_t *aend = emit_texture_eq(a, eq[1], target, 1);
        return emit_paired(p, rgb, rend, a, aend);
    }
    if (channels & NEED_COLOR) return emit_texture_eq(p, eq[0], target, 0);
    if (channels & NEED_OPACITY) return emit_texture_eq(p, eq[1], target, 1);
    return p;
}

static inline uint32_t *emit_textures(uint32_t *p, const TexturePipe *pipe, unsigned channels)
{
    unsigned high = 0;
    // When sampling two units, supply independent S/W, T/W and 1/W
    // instead of assuming that the first unit's W applies to both.
    for (unsigned j = 0; j < 2; ++j) {
        if (!(pipe->textures & (j ? USE_SECOND : USE_IMAGE))) continue;
        if (pipe->factors & (1u << j)) {
            // Reserve r4/r5 before TEXLD, preserving the coordinate
            // swizzle in both phases. The sampler supplies .r/.g.
            *p++ = 64; *p++ = 0x80070004u + j;
            *p++ = pipe->textures & USE_SECOND ? 0xb0f40000u + j : 0xb0e40000u;
        }
        *p++ = 66; *p++ = 0x800f0000u + j;
        *p++ = pipe->textures & USE_SECOND ? 0xbaf40000u + j : 0xb0e40000u;
    }
    for (unsigned j = 0; j < 2; ++j)
        if (channels & (1u << j)) high |= pipe->needs_high[j];
    p = emit_unit(p, pipe->high, 2, high);
    return emit_unit(p, pipe->low, 3, channels);
}

// Each phase has eight arithmetic slots. The high unit takes at most
// one, the low unit two, lighting one, Z one and framebuffer combination three.
// For a texture key, do RGB before phase and sample alpha again after
// phase (only RGB survives). The key comparison fits the last five slots.
static inline void compile_textures(GlideProgram *program, const Combiner *c, const TexturePipe *pipe)
{
    if (!pipe->needs_low) {
        compile_combine(program, c);
        return;
    }
    uint32_t *p = program->code;
    *p++ = 0xffff0104u;
    unsigned channels = pipe->needs_low;
    if (c->key_source) {
        if ((c->key_source & ~COMPLEMENT) == SRC_TEXTURE) {
            p = emit_textures(p, pipe, NEED_COLOR);
            channels &= ~NEED_COLOR;
        }
        p = emit_key_test(p, c, 3, pipe->textures & USE_SECOND ? 2 : 1);
    }
    if (channels) p = emit_textures(p, pipe, channels);
    if (c->inputs & USE_LIGHT) {
        // fbzColorPath bit 7 selects local RGB with bit 7 of the final
        // texture alpha. CMP on the biased alpha includes a tie at 0.5.
        // The key test has already consumed r4, so reuse it here.
        *p++ = 88; *p++ = 0x80070004u; // cmp r4.rgb, [-]r3.a_bias, c0, v0
        *p++ = c->inputs & INVERT_LIGHT ? 0x83ff0003u : 0x82ff0003u;
        *p++ = pixel_input(SRC_CONSTANT, 1);
        *p++ = pixel_input(SRC_RGB, 1);
    }
    finish_combine(program, p, c, 1, 1);
}
