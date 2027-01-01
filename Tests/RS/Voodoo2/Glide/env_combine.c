// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Minimal declarations for testing the state translation without the
// optional MesaFX archive. The Win32 build uses Mesa's own headers.
#include <assert.h>
#include <stdio.h>
#include "h5combine.h"

typedef unsigned GLenum;
enum {
    GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
    GL_TEXTURE, GL_CONSTANT_ARB, GL_PRIMARY_COLOR_ARB, GL_PREVIOUS_ARB,
    GL_REPLACE, GL_MODULATE, GL_ADD, GL_ADD_SIGNED_ARB, GL_SUBTRACT_ARB,
    GL_INTERPOLATE_ARB, GL_COMBINE_ARB,
    GR_CMBX_LOCAL_TEXTURE_ALPHA = H5_LOCAL_A, GR_CMBX_LOCAL_TEXTURE_RGB = H5_LOCAL,
    GR_CMBX_TMU_CALPHA = H5_TMU_A, GR_CMBX_TMU_CCOLOR = H5_TMU,
    GR_CMBX_ITALPHA = H5_ITA, GR_CMBX_ITRGB = H5_ITER, GR_CMBX_B = H5_B,
    GR_CMBX_OTHER_TEXTURE_ALPHA = H5_OTHER_A, GR_CMBX_OTHER_TEXTURE_RGB = H5_OTHER,
    GR_FUNC_MODE_X = 1, GR_FUNC_MODE_ONE_MINUS_X, GR_FUNC_MODE_NEGATIVE_X, GR_FUNC_MODE_X_MINUS_HALF
};
struct gl_tex_env_combine_state {
    GLenum ModeRGB, ModeA, SourceRGB[3], SourceA[3], OperandRGB[3], OperandA[3];
    unsigned ScaleShiftRGB, ScaleShiftA;
};
struct gl_texture_unit {
    unsigned _ReallyEnabled, EnvMode;
    struct gl_tex_env_combine_state Combine;
};
#include "../../../../Guest/Windows2000/OpenGL/env_combine.h"

static unsigned encode(RSEnv r)
{
    unsigned raw = h5_pack(r.a, r.ma, r.b, r.mb, r.c, r.ci, r.d, r.di, r.shift, r.invert);
    assert(raw);
    return h5_channel(raw, 0, 0, 0);
}

static int expected(unsigned op, int a, int b, int t, unsigned shift, unsigned mask)
{
    // An inverted second endpoint may require evaluating the same
    // interpolation with exchanged endpoints. Account for the H5
    // multiplier's extra low bit and the final (post-clamp) inversion.
    if (mask & 1) a = 255-a;
    if (mask & 2) b = 255-b;
    if (mask & 4) t = 255-t;
    int v;
    switch (op) {
    case GL_REPLACE: v = a; break;
    case GL_MODULATE: v = a * (b+1) / 256; break;
    case GL_ADD: v = a+b; break;
    case GL_ADD_SIGNED_ARB: v = a+b-128; break;
    case GL_SUBTRACT_ARB: v = a-b; break;
    default:
        if ((mask & 3) == 2) v = (a*t + b*(256-t))/256;
        else v = (a*(t+1) + b*(255-t) + ((mask & 3) == 3 ? 255 : 0))/256;
        break;
    }
    v *= 1 << shift;
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

int main(void)
{
    unsigned checked = 0, fallback = 0;
    static const unsigned values[] = {0,1,63,127,128,192,254,255};
    for (unsigned op = GL_REPLACE; op <= GL_INTERPOLATE_ARB; ++op)
    for (unsigned shift = 0; shift <= 2; ++shift)
    for (unsigned inv = 0; inv < 8; ++inv)
    for (unsigned scalar = 0; scalar < 2; ++scalar)
    for (unsigned first = 0; first < 2; ++first) {
        unsigned args[] = {GL_TEXTURE, GL_CONSTANT_ARB, GL_PREVIOUS_ARB}, operands[3];
        for (unsigned n = 0; n < 3; ++n)
            operands[n] = (scalar ? GL_SRC_ALPHA : GL_SRC_COLOR) + ((inv >> n) & 1);
        RSEnv r;
        int ok = rs_env_channel(&r,op,args,operands,shift,first);
        int span = (op == GL_ADD_SIGNED_ARB && (inv & 3) == 3) ||
                   (op == GL_SUBTRACT_ARB && (inv & 3) == 2 && shift) ||
                   (op == GL_INTERPOLATE_ARB && (inv & 3) == 3 && shift);
        assert(ok == !span);
        if (!ok) { ++fallback; continue; }
        unsigned word = encode(r);
        for (unsigned i = 0; i < 512; ++i) {
            unsigned a = values[i&7], b = values[(i >> 3)&7], t = values[i >> 6];
            unsigned lane = scalar ? 24 : 0;
            RS8H5Inputs s = {.texel=a<<lane, .color=b<<lane, .previous=(first ? 0 : t<<lane),
                              .iterated=(first ? t<<lane : 0)};
            unsigned v = (rs8_h5_channel(word, s, scalar) >> lane) & 255;
            assert(v == (unsigned)expected(op, a, b, t, shift, inv));
            ++checked;
        }
    }
    struct gl_texture_unit u = {._ReallyEnabled=1, .EnvMode=GL_COMBINE_ARB,
        .Combine={.ModeRGB=GL_REPLACE, .ModeA=GL_ADD, .SourceRGB={GL_TEXTURE},
                  .SourceA={GL_TEXTURE,GL_CONSTANT_ARB}, .OperandA={GL_SRC_ALPHA,GL_SRC_ALPHA}}};
    assert(rs_env_supported(&u));
    u.Combine.ModeA = 0xffff;
    assert(!rs_env_supported(&u));
    u._ReallyEnabled = 0;
    assert(rs_env_supported(&u));
    printf("OpenGL COMBINE: %u channel results and %u explicit span selections OK\n", checked, fallback);
    return 0;
}
