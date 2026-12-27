/* Glide framebuffer combine equations. Keep the colour and alpha selectors
 * independent even when only RGB reaches the framebuffer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>

typedef struct { unsigned op, factor, local, other, invert; } Combine;

enum {
    HAVE_INPUTS = 1, USE_IMAGE = 2, USE_RGB = 4, USE_ALPHA = 8, USE_DEPTH = 16,
    SRC_ZERO = 0, SRC_ONE, SRC_RGB, SRC_ALPHA, SRC_TEXTURE, SRC_TEXTURE_A,
    SRC_CONSTANT, SRC_CONSTANT_A, SRC_Z, COMPLEMENT = 16
};

// invert(clamp(f * (other - sub) + add)). Keep the difference signed.
typedef struct { unsigned f, other, sub, add, invert; } Equation;
typedef struct { Equation rgb, alpha; unsigned inputs; } Combiner;

static inline unsigned inverse_source(unsigned s)
{
    return s < 2 ? (s ^ 1) : (s ^ COMPLEMENT);
}

static inline unsigned source_inputs(unsigned s)
{
    switch (s & ~COMPLEMENT) {
    case SRC_RGB: return USE_RGB;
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
                                 unsigned inv_alpha, int use_alpha)
{
    unsigned t = SRC_TEXTURE | (inv_rgb ? COMPLEMENT : 0);
    unsigned ta = SRC_TEXTURE_A | (inv_alpha ? COMPLEMENT : 0);
    unsigned l = rgb->local == 1 ? SRC_CONSTANT : SRC_RGB;
    unsigned la = alpha->local == 2 ? SRC_Z : alpha->local == 1 ? SRC_CONSTANT_A : SRC_ALPHA;
    unsigned o = rgb->other == 2 ? SRC_CONSTANT : rgb->other == 1 ? t : SRC_RGB;
    unsigned oa = alpha->other == 2 ? SRC_CONSTANT_A : alpha->other == 1 ? ta : SRC_ALPHA;
    Combiner c;
    c.rgb = equation(rgb, l, o, la, oa, t, ta);
    c.alpha = use_alpha ? equation(alpha, la, oa, la, oa, ta, ta) : (Equation){0,0,0,SRC_ONE,0};
    c.inputs = HAVE_INPUTS | equation_inputs(c.rgb) | equation_inputs(c.alpha);
    return c;
}

// Single-stage operations. Intermediates that can be negative or involve
// two different operations must stay in a pixel program until final clamp.
enum { PROGRAM, SELECT_ARG, TIMES, PLUS, MINUS };
typedef struct { unsigned op, a, b; } FixedCombine;

static inline FixedCombine fixed_combine(Equation e)
{
    if (!e.invert && !(equation_inputs(e) & USE_DEPTH)) {
        if (!e.f) return (FixedCombine){SELECT_ARG, e.add, 0};
        if (!e.sub && !e.add && e.other) return (FixedCombine){TIMES, e.other, e.f};
        if (e.f == SRC_ONE && e.other) {
            if (!e.sub) return (FixedCombine){PLUS, e.other, e.add};
            if (!e.add) return (FixedCombine){MINUS, e.other, e.sub};
        }
    }
    return (FixedCombine){0};
}
