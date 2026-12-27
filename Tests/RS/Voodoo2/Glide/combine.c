/* Evaluate the guest bytecode with the actual RS-GPU pixel pipeline and
 * compare with the Glide 2.4 colour and alpha equations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "program.h"
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#include "voodoo2/raster.h"
#pragma clang diagnostic pop
#include "voodoo2/stream.h"
#include "voodoo2/shade8.h"
#include "voodoo2/pixel_state8.h"

static double clamp(double x)
{
    return x < 0 ? 0 : x > 1 ? 1 : x;
}

static double reference(Combine c, double l, double o, double la, double oa, double t, double ta)
{
    double f[] = {0, l, oa, la, ta, t};
    double scale = f[c.factor & 7], result;
    if (c.factor & 8) scale = 1 - scale;
    switch (c.op) {
    case 0: result = 0; break;
    case 1: result = l; break;
    case 2: result = la; break;
    case 3: result = scale * o; break;
    case 4: result = scale * o + l; break;
    case 5: result = scale * o + la; break;
    case 6: result = scale * (o - l); break;
    case 7: result = scale * (o - l) + l; break;
    case 8: result = scale * (o - l) + la; break;
    case 9: result = (1 - scale) * l; break;
    case 0x10: result = la - scale * l; break;
    default: abort();
    }
    return c.invert ? 1 - clamp(result) : clamp(result);
}

static double fixed_arg_value(unsigned id, const double *values)
{
    return id & COMPLEMENT ? 1 - values[id ^ COMPLEMENT] : values[id];
}

static unsigned check(Combine rgb, Combine alpha, unsigned invert, int use_alpha, uint32_t color,
                      uint32_t texture, uint32_t vertex, uint32_t z)
{
    Combiner c = combiner(&rgb, &alpha, invert & 1, invert & 2, use_alpha);
    GlideProgram p;
    compile_combine(&p, &c);
    assert(p.code[0] == 0xffff0101 && p.code[p.count - 1] == 0xffff);
    RS8PSCode fn = {.size = p.count - 2};
    memcpy(fn.code, p.code + 1, fn.size * 4);
    RS8PSState state = {0};
    assert(rs8_ps_decode(&state.program, &fn));
    assert(state.program.samples == !!(c.inputs & USE_IMAGE));
    float constants[5][4];
    combine_constants(constants, color);
    memcpy(state.constants, constants, sizeof constants);
    state.map[0].face[0] = (RS8Image){.format=RS8_8888, .width=1, .height=1};
    assert(rs8_append_level(&state.map[0].face[0], 0, 4));
    RS8Color tc[4] = {0}, secondary = rs8_rgba((c.inputs & USE_DEPTH ? z : 0) << 16);
    RS8Color actual = rs8_rgba(vertex & ((c.inputs & USE_RGB ? 0xffffff : 0) |
                                        (c.inputs & USE_ALPHA ? 0xff000000 : 0)));
    float depth = 1;
    assert(rs8_ps_pixel((const uint8_t *)&texture, &state, tc, (RS8Color)0.f, &actual, secondary, &depth));

    RS8Color t = rs8_rgba(texture), v = rs8_rgba(vertex), k = rs8_rgba(color);
    if (invert & 1) t.xyz = 1.f - t.xyz;
    if (invert & 2) t.w = 1.f - t.w;
    double la[] = {v.w, k.w, z / 255.}, oa[] = {v.w, t.w, k.w};
    double a = la[alpha.local], b = oa[alpha.other];
    unsigned fixed = 1;
    for (int j = 0; j < 4; ++j) {
        double l[] = {v[j], k[j]}, o[] = {v[j], t[j], k[j]};
        double wanted = j == 3 ? (use_alpha ? reference(alpha, a, b, a, b, t.w, t.w) : 1.) :
                         reference(rgb, l[rgb.local], o[rgb.other], a, b, t[j], t.w);
        assert(fabs(wanted - actual[j]) < 0.000001);
        FixedCombine fast = fixed_combine(j == 3 ? c.alpha : c.rgb);
        if (fast.op == PROGRAM) { fixed = 0; continue; }
        const double values[] = {0, 1, v[j], v.w, rs8_rgba(texture)[j], rs8_rgba(texture).w, k[j], k.w};
        double x = fixed_arg_value(fast.a, values), y = fixed_arg_value(fast.b, values);
        double out = fast.op == PLUS ? x+y : fast.op == MINUS ? x-y : fast.op == TIMES ? x*y : x;
        assert(fabs(wanted - clamp(out)) < 0.000001);
    }
    return fixed;
}

static uint32_t next(void)
{
    static uint32_t n = 17;
    return n = n * 1664525u + 1013904223u;
}

int main(void)
{
    // Textured modulation with separately selected alpha, as used in GTA2.
    Combine mod = {3,1,0,1,0}, pass = {3,8,1,1,0};
    assert(check(mod, pass, 0, 1, 0x89abcdef, 0xe74411aa, 0xa060e088, 1));
    assert(combiner(&mod, &pass, 0, 0, 1).inputs == (HAVE_INPUTS | USE_RGB | USE_IMAGE));
    Combine zero = {0,5,1,1,0};
    assert(combiner(&zero, &pass, 0, 0, 0).inputs == HAVE_INPUTS);

    unsigned total = 0, fixed = 0;
    const unsigned op[] = {0,1,2,3,4,5,6,7,8,9,0x10};
    const unsigned factor[] = {0,1,2,3,4,5,8,9,10,11,12,13};
    for (unsigned i = 0; i < 11; ++i)
    for (unsigned j = 0; j < 12; ++j)
    for (unsigned l = 0; l < 6; ++l)
    for (unsigned a = 0; a < 9; ++a)
    for (unsigned flags = 0; flags < 32; ++flags) {
        Combine rgb = {op[i], factor[j], l / 3, l % 3, flags & 1};
        Combine alpha = {op[(i+j+l) % 11], factor[(j+flags) % 12], a / 3, a % 3, flags & 2};
        uint32_t constant = next(), texture = next(), vertex = next(), z = next() >> 24;
        fixed += check(rgb, alpha, flags >> 2, flags & 16, constant, texture, vertex, z);
        ++total;
    }
    printf("Glide: %u combine programs match (%u also single-stage)\n", total, fixed);
}
