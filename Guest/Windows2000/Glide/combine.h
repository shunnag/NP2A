/* Glide framebuffer combine equations. Keep the colour and alpha selectors
 * independent even when only RGB reaches the framebuffer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>

typedef struct { unsigned op, factor, local, other, invert; } Combine;

enum {
    HAVE_INPUTS = 1, USE_IMAGE = 2, USE_RGB = 4, USE_ALPHA = 8, USE_DEPTH = 16,
    USE_LIGHT = 64, INVERT_LIGHT = 128,
    SRC_ZERO = 0, SRC_ONE, SRC_RGB, SRC_ALPHA, SRC_TEXTURE, SRC_TEXTURE_A,
    SRC_CONSTANT, SRC_CONSTANT_A, SRC_Z, SRC_LIGHT = 13, COMPLEMENT = 32
};

// invert(clamp(f * (other - sub) + add)). Keep the difference signed.
typedef struct { unsigned f, other, sub, add, invert; } Equation;
typedef struct { Equation rgb, alpha; unsigned inputs, key_source; } Combiner;

static inline unsigned inverse_source(unsigned s)
{
    return s < 2 ? (s ^ 1) : (s ^ COMPLEMENT);
}

static inline unsigned source_inputs(unsigned s)
{
    switch (s & ~COMPLEMENT) {
    case SRC_RGB: return USE_RGB;
    case SRC_LIGHT: return USE_RGB | USE_IMAGE | USE_LIGHT;
    case SRC_ALPHA: return USE_ALPHA;
    case SRC_TEXTURE: case SRC_TEXTURE_A: return USE_IMAGE;
    case SRC_Z: return USE_DEPTH;
    default: return 0;
    }
}

static inline unsigned equation_inputs(Equation e)
{
    return source_inputs(e.f) | source_inputs(e.other) | source_inputs(e.sub) | source_inputs(e.add);
}

static inline Equation equation(const Combine *c, unsigned local, unsigned other, unsigned la,
                                unsigned oa, unsigned texture, unsigned ta)
{
    unsigned f;
    switch (c->factor & 7) {
    case 1: f = local; break;
    case 2: f = oa; break;
    case 3: f = la; break;
    case 4: f = ta; break;
    case 5: f = texture; break;
    default: f = SRC_ZERO; break;
    }
    if (c->factor & 8) f = inverse_source(f);

    unsigned sub = 0, add = 0;
    switch (c->op) {
    case 1: f = 0; add = local; break;
    case 2: f = 0; add = la; break;
    case 3: break;
    case 4: add = local; break;
    case 5: add = la; break;
    case 6: sub = local; break;
    case 7: sub = add = local; break;
    case 8: sub = local; add = la; break;
    case 9: other = 0; sub = add = local; break;
    case 0x10: other = 0; sub = local; add = la; break;
    default: f = 0; break;
    }
    // Eliminate dependencies before reading a vertex. Unused attributes
    // and even the address of the current texture can be uninitialised.
    if (!f || other == sub) f = other = sub = 0;
    if (f == SRC_ONE && sub == add) {
        add = other;
        f = other = sub = 0;
    }
    if (!f && c->invert) return (Equation){0, 0, 0, inverse_source(add), 0};
    return (Equation){f, other, sub, add, c->invert};
}

static inline Combiner combiner(const Combine *rgb, const Combine *alpha, unsigned inv_rgb,
                                 unsigned inv_alpha, int use_alpha, int texture_lighting)
{
    unsigned t = SRC_TEXTURE | (inv_rgb ? COMPLEMENT : 0);
    unsigned ta = SRC_TEXTURE_A | (inv_alpha ? COMPLEMENT : 0);
    unsigned l = texture_lighting ? SRC_LIGHT : rgb->local == 1 ? SRC_CONSTANT : SRC_RGB;
    unsigned la = alpha->local == 2 ? SRC_Z : alpha->local == 1 ? SRC_CONSTANT_A : SRC_ALPHA;
    unsigned o = rgb->other == 2 ? SRC_CONSTANT : rgb->other == 1 ? t : SRC_RGB;
    unsigned oa = alpha->other == 2 ? SRC_CONSTANT_A : alpha->other == 1 ? ta : SRC_ALPHA;
    Combiner c;
    c.rgb = equation(rgb, l, o, la, oa, t, ta);
    c.alpha = use_alpha ? equation(alpha, la, oa, la, oa, ta, ta) : (Equation){0,0,0,SRC_ONE,0};
    c.inputs = HAVE_INPUTS | equation_inputs(c.rgb) | equation_inputs(c.alpha);
    if ((c.inputs & USE_LIGHT) && inv_alpha) c.inputs |= INVERT_LIGHT;
    c.key_source = 0;
    return c;
}

// The chroma test compares the selected "other" RGB BEFORE framebuffer
// combination. A constant match discards the whole batch, including depth.
static inline void key_combine(Combiner *c, unsigned other, uint32_t constant, uint32_t key,
                               unsigned invert_rgb, int ps14)
{
    if (other == 2) {
        if (!((constant ^ key) & 0xffffffu)) c->key_source = SRC_CONSTANT;
    } else if (ps14) {
        c->key_source = other == 1 ? SRC_TEXTURE | (invert_rgb ? COMPLEMENT : 0) : SRC_RGB;
        c->inputs |= source_inputs(c->key_source);
    }
}

// Carry signed distances to the two rounding boundaries in separate
// texture coordinate sets. Scale by the inverse RHW to keep the zero
// crossings screen-linear even when a texture needs perspective.
static inline void key_bounds(float lo[3], float hi[3], uint32_t vertex, uint32_t key, float scale)
{
    for (unsigned i = 0; i < 3; ++i) {
        unsigned shift = 16 - 8*i;
        int d = (int)((vertex >> shift) & 255) - (int)((key >> shift) & 255);
        lo[i] = (d + .5f) * scale;
        hi[i] = (d - .5f) * scale;
    }
}

// Single-stage operations. Intermediates that can be negative or involve
// two different operations must stay in a pixel program until final clamp.
enum { PROGRAM, SELECT_ARG, TIMES, PLUS, MINUS };
typedef struct { unsigned op, a, b; } FixedCombine;

static inline FixedCombine fixed_combine(Equation e)
{
    if (!e.invert && !(equation_inputs(e) & (USE_DEPTH | USE_LIGHT))) {
        if (!e.f) return (FixedCombine){SELECT_ARG, e.add, 0};
        if (!e.sub && !e.add && e.other) return (FixedCombine){TIMES, e.other, e.f};
        if (e.f == SRC_ONE && e.other) {
            if (!e.sub) return (FixedCombine){PLUS, e.other, e.add};
            if (!e.add) return (FixedCombine){MINUS, e.other, e.sub};
        }
    }
    return (FixedCombine){0};
}
