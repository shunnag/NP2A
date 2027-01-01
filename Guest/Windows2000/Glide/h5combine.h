// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Glide 3 COMBINE. Keep the API selectors until draw time. A change
// in the alpha equation can change the *RGB* ALOCAL and AOTHER inputs.
#pragma once
#include "tmupipe.h"
#include "../../../Sources/NP2Core/rs/voodoo2/glide_h5.h"

typedef struct {
    unsigned channel[3][2]; // TMU1, TMU0, framebuffer. Zero selects legacy.
    unsigned constant[2];   // indexed by Glide TMU number
} GlideH5;

enum {
    H5_ZERO, H5_TEX_A, H5_ALOCAL, H5_AOTHER, H5_B, H5_CONST_A, H5_CONST,
    H5_DETAIL, H5_ITA, H5_ITER, H5_LOCAL_A, H5_LOCAL, H5_FRAC,
    H5_OTHER_A, H5_OTHER, H5_TEXTURE, H5_TMU_A, H5_TMU,
    H5_ACTIVE = 0x80000000u
};

static inline unsigned h5_pack(unsigned a, unsigned ma, unsigned b, unsigned mb,
                               unsigned c, int ci, unsigned d, int di, unsigned shift, int invert)
{
    if (a > H5_TMU || b > H5_TMU || c > H5_TMU || d > H5_TMU || ma > 4 || mb > 4 || shift > 2)
        return 0;
    return H5_ACTIVE | a | (b << 5) | (c << 10) | (d << 15) | (ma << 20) | (mb << 23) |
           ((unsigned)!!ci << 26) | ((unsigned)!!di << 27) | (shift << 28) | ((unsigned)!!invert << 30);
}

static inline int h5_valid(const GlideH5 *h)
{
    for (unsigned j = 0; j < 3; ++j) for (unsigned i = 0; i < 2; ++i) {
        unsigned v = h->channel[j][i];
        if (v && v != h5_pack(v&31, (v>>20)&7, (v>>5)&31, (v>>23)&7, (v>>10)&31, (v>>26)&1,
                               (v>>15)&31, (v>>27)&1, (v>>28)&3, (v>>30)&1)) return 0;
    }
    return 1;
}

static inline int h5_active(const GlideH5 *h)
{
    for (unsigned j = 0; j < 3; ++j)
        if (h->channel[j][0] || h->channel[j][1]) return 1;
    return 0;
}

static inline unsigned h5_input(unsigned raw, int fbi)
{
    switch (raw & 31) {
    case H5_ITER: return RS8_H5_RGB;
    case H5_ITA: return RS8_H5_A;
    case H5_TEXTURE: return fbi ? RS8_H5_TEX : 0;
    case H5_TEX_A: return fbi ? RS8_H5_TEX_A : 0;
    case H5_CONST: return fbi ? RS8_H5_COLOR : 0;
    case H5_CONST_A: return fbi ? RS8_H5_COLOR_A : 0;
    case H5_TMU: return fbi ? 0 : RS8_H5_COLOR;
    case H5_TMU_A: return fbi ? 0 : RS8_H5_COLOR_A;
    case H5_LOCAL: return fbi ? 0 : RS8_H5_TEX;
    case H5_LOCAL_A: return fbi ? 0 : RS8_H5_TEX_A;
    case H5_OTHER: return fbi ? 0 : RS8_H5_OTHER;
    case H5_OTHER_A: return fbi ? 0 : RS8_H5_OTHER_A;
    case H5_DETAIL: return fbi ? 0 : RS8_H5_DETAIL;
    case H5_FRAC: return fbi ? 0 : RS8_H5_FRACTION;
    default: return 0;
    }
}

// B and the two alpha aliases are taken before function modes (even
// for ZERO). The sign and bias belong to the adder, not to the input.
static inline unsigned h5_term(unsigned raw, int fbi, unsigned b, unsigned la, unsigned oa)
{
    switch (raw & 31) {
    case H5_B: return b;
    case H5_ALOCAL: return fbi ? la : 0;
    case H5_AOTHER: return fbi ? oa : 0;
    default: return h5_input(raw, fbi);
    }
}

static inline unsigned h5_channel(unsigned word, int fbi, unsigned la, unsigned oa)
{
    unsigned a = h5_input(word, fbi), b = h5_input(word >> 5, fbi);
    return rs8_h5_channel_word(a, (word >> 20)&7, b, (word >> 23)&7,
                               h5_term(word >> 10, fbi, b, la, oa), (word >> 26)&1,
                               h5_term(word >> 15, fbi, b, la, oa), (word >> 27)&1,
                               (word >> 28)&3, (word >> 30)&1);
}

static inline unsigned h5_legacy(Equation e, int invert)
{
    // Legacy input inversion is already applied by the preceding
    // texture stage. Only the multiplier and addend can be complemented.
    return rs8_h5_channel_word(e.other, !!e.other, e.sub, e.sub ? 3 : 0,
                               e.f & ~COMPLEMENT, !!(e.f & COMPLEMENT),
                               e.add & ~COMPLEMENT, !!(e.add & COMPLEMENT), 0, !!invert ^ !!e.invert);
}

static inline unsigned h5_legacy_texture(const TexOp *t, unsigned alpha, int last)
{
    Combine op = {alpha ? t->alpha : t->rgb, alpha ? t->af : t->rf, 0, 0, 0};
    Equation e = equation(&op, RS8_H5_TEX + alpha, last ? 0 : RS8_H5_OTHER + alpha,
                          RS8_H5_TEX_A, last ? 0 : RS8_H5_OTHER_A, RS8_H5_FRACTION, RS8_H5_DETAIL);
    return h5_legacy(e, alpha ? t->inverse_alpha : t->inverse_rgb);
}

// Walk back from the requested outputs. A selector can reference the
// previous alpha without its RGB, and that alpha can depend on memory
// even when the RGB was provided entirely by a constant.
static inline unsigned h5_sources(unsigned word)
{
    unsigned mask = 1u << ((word >> 12) & 15);
    if ((word >> 16) & 7) mask |= 1u << (word & 15);
    if ((word >> 19) & 7) mask |= 1u << ((word >> 4) & 15);
    if ((word >> 16) & 63) mask |= 1u << ((word >> 8) & 15);
    return mask;
}

static inline unsigned h5_usage(unsigned mask)
{
    unsigned used = 0;
    if (mask & ((1u << RS8_H5_RGB) | (1u << RS8_H5_LIGHT))) used |= USE_RGB;
    if (mask & (1u << RS8_H5_A)) used |= USE_ALPHA;
    if (mask & (1u << RS8_H5_Z)) used |= USE_DEPTH;
    return used;
}

static inline unsigned h5_channels(unsigned mask, unsigned pair)
{
    return (mask >> pair) & (NEED_COLOR | NEED_OPACITY);
}

// Legacy two-pass trilinear selection needs the C-polarity for
// both units, including a TMU1 pass-through with no local LOD factor.
static inline unsigned h5_fraction(const RS8H5State *state, unsigned unit)
{
    for (unsigned i = 0; i < 2; ++i) {
        unsigned w = state->stage[1-unit][i];
        if (((w >> 8) & 15) == RS8_H5_FRACTION && ((w >> 16) & 63))
            return 5u | (((w >> 22) & 1) << 3);
    }
    return 0;
}

static inline unsigned h5_prepare(RS8H5State *out, TexturePipe *pipe, const GlideH5 *h,
                                  const TexOp *op, const Combine *rgb, const Combine *alpha,
                                  unsigned color, int lighting, int opacity, unsigned key, unsigned chroma)
{
    *out = (RS8H5State){0};
    *pipe = (TexturePipe){0};
    unsigned *fb = out->stage[2], cr = h->channel[2][0], ca = h->channel[2][1];
    unsigned la = ca ? h5_input(ca >> 5, 1) :
                  alpha->local == 2 ? RS8_H5_Z : alpha->local == 1 ? RS8_H5_COLOR_A : RS8_H5_A;
    unsigned oa = ca ? h5_input(ca, 1) :
                  alpha->other == 2 ? RS8_H5_COLOR_A : alpha->other == 1 ? RS8_H5_TEX_A : RS8_H5_A;
    Combiner legacy = combiner(rgb, alpha, 0, 0, opacity, lighting);
    fb[0] = cr ? h5_channel(cr, 1, la, oa) : h5_legacy(legacy.rgb, 0);
    fb[1] = ca && opacity ? h5_channel(ca, 1, la, oa) : h5_legacy(legacy.alpha, 0);
    fb[2] = color;
    unsigned mask = h5_sources(fb[0]) | h5_sources(fb[1]);
    if (chroma & CHROMA_ON) {
        KeyRange range = key_interval(key, chroma);
        unsigned other = cr ? h5_input(cr, 1) :
                         rgb->other == 2 ? RS8_H5_COLOR : rgb->other == 1 ? RS8_H5_TEX : RS8_H5_RGB;
        out->key[0] = 16 | other;
        out->key[1] = range.low;
        out->key[2] = range.high;
        mask |= 1u << other;
    }
    unsigned used = HAVE_INPUTS | h5_usage(mask);
    unsigned need = h5_channels(mask, RS8_H5_TEX);
    if (mask & (1u << RS8_H5_LIGHT)) need |= NEED_OPACITY;
    for (unsigned unit = 0; unit < 2 && need; ++unit) {
        unsigned j = 1-unit;
        mask = 0;
        for (unsigned i = 0; i < 2; ++i) if (need & (1u << i)) {
            unsigned v = h->channel[j][i];
            out->stage[j][i] = v ? h5_channel(v, 0, 0, 0) : h5_legacy_texture(op+unit, i, unit);
            mask |= h5_sources(out->stage[j][i]);
        }
        out->stage[j][2] = h->constant[unit];
        used |= h5_usage(mask);
        if (mask & ((1u << RS8_H5_DETAIL) | (1u << RS8_H5_FRACTION))) pipe->factors |= 1u << unit;
        if (h5_channels(mask, RS8_H5_TEX) || (pipe->factors & (1u << unit)))
            pipe->textures |= unit ? USE_SECOND : USE_IMAGE;
        need = h5_channels(mask, RS8_H5_OTHER);
    }
    return used | pipe->textures;
}
