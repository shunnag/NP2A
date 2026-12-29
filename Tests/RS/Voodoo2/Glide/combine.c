/* Evaluate the guest bytecode with the actual RS-GPU pixel pipeline and
 * compare with the Glide 2.4 colour and alpha equations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "program.h"
#include "texchroma.h"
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

static int run_key(const Combiner *c, RS8PSState *state, uint32_t texture, const RS8PSFace *face,
                   RS8Color weights, RS8Color *pixel, RS8Color secondary)
{
    GlideProgram p;
    compile_combine(&p, c);
    assert(p.code[0] == RS8_PS14 && p.code[p.count - 1] == 0xffff);
    RS8PS14Code fn = {.size = p.count - 1};
    memcpy(fn.code, p.code, fn.size * 4);
    assert(rs8_ps14_decode(&state->program, &fn));
    assert(state->program.samples == !!(c->inputs & USE_IMAGE));
    float depth = .25f;
    int pass = rs8_ps14_fragment((const uint8_t *)&texture, state, face, weights, pixel,
                                  secondary, 1, (RS8Color)0.f, &depth, 0);
    assert(depth == .25f);
    return pass;
}

static void verify_keys(Combiner c, unsigned other, unsigned invert, uint32_t vertex, uint32_t color,
                        uint32_t texture, RS8PSState *state, RS8Color secondary, RS8Color expected)
{
    uint32_t selected[] = {vertex, invert ? ~texture : texture, color};
    for (unsigned pass = 0; pass <= 1; ++pass) {
        uint32_t key = selected[other] ^ 0xff000000u ^ (pass << (8 * (vertex % 3)));
        Combiner keyed = c;
        // In range mode the two unrelated channels can be reversed.
        // Keep the tested component exact to distinguish its neighbour.
        uint32_t other_end = key ^ (0xffffffu & ~(255u << (8 * (vertex % 3))));
        KeyRange range = key_interval(key, vertex & 1 ? (other_end << 8) | RANGE_ON : KEY_ON);
        key_combine(&keyed, other, color, range, invert, 1);
        if (other == 2) {
            assert(keyed.key_source == (pass ? 0 : SRC_CONSTANT));
            continue;
        }
        float constants[8][4], lo[3], hi[3];
        combine_constants(constants, color, range);
        memcpy(state->constants, constants, sizeof constants);
        key_bounds(lo, hi, vertex, range, 1.f / 256.f);
        RS8PSFace face = {0};
        face.v[0].t[1] = (RS8Color){lo[0],lo[1],lo[2],1};
        face.v[0].t[2] = (RS8Color){hi[0],hi[1],hi[2],1};
        RS8Color pixel = rs8_rgba(vertex);
        assert(run_key(&keyed, state, texture, &face, (RS8Color){1,0,0,0}, &pixel, secondary) == (int)pass);
        if (pass)
            for (unsigned j = 0; j < 4; ++j) assert(fabsf(pixel[j] - expected[j]) < .000001f);
    }
}

static void key_filter(void)
{
    // For a half-texel mix the binary32 result can lie on either side of a
    // rounding boundary. Key exactly the RGB8 value used by RS-GPU, after
    // optional inversion. Also keep both neighbouring colours visible.
    unsigned incorrect = 0, cases = 0;
    for (unsigned invert = 0; invert < 2; ++invert) {
        Combine copy = {3,8,0,1,0};
        Combiner c = combiner(&copy, &copy, invert, 0, 0, 0);
        key_combine(&c, 1, 0, (KeyRange){0}, invert, 1);
        GlideProgram p;
        compile_combine(&p, &c);
        RS8PS14Code fn = {.size = p.count - 1};
        memcpy(fn.code, p.code, fn.size * 4);
        RS8PSState state = {0};
        assert(rs8_ps14_decode(&state.program, &fn));
        RS8PSMap *map = state.map;
        map->face[0] = (RS8Image){.format=RS8_8888, .width=2, .height=1};
        assert(rs8_append_level(map->face, 0, 8));
        map->stage.mag = 2;
        for (unsigned channel = 0; channel < 3; ++channel)
        for (unsigned k = 0; k < 255; ++k)
        for (int step = -1; step <= 1; ++step) {
            unsigned shift = 8 * channel;
            uint32_t pixel[] = {k << shift, (k+1) << shift};
            const uint8_t *ram = (const uint8_t *)pixel;
            RS8PSFace face = {0};
            RS8Color uv = {.5f + step * .0001f, .5f, 0, 1};
            face.v[0].t[0] = uv;
            RS8Color texel = rs8_sample(ram, map->face, &map->stage, uv.xy, 0, true);
            uint32_t rgb = rs8_pack(invert ? 1.f - texel : texel) & 0xffffffu;
            for (int delta = -1; delta <= 1; ++delta) {
                int byte = (int)((rgb >> shift) & 255) + delta;
                if (byte < 0 || byte > 255) continue;
                uint32_t key = (rgb & ~(255u << shift)) | ((unsigned)byte << shift);
                float constants[8][4], depth = 0;
                for (unsigned i = 0; i < 3; ++i) {
                    // Test the old single key, then this endpoint and
                    // pure black or white. Include both ends of each box.
                    KeyRange range = key_interval(key, !i ? KEY_ON : (i == 1 ? 0u : 0xffffff00u) | RANGE_ON);
                    int keep = i == 1 ? delta < 0 : i == 2 ? delta > 0 : delta != 0;
                    combine_constants(constants, 0, range);
                    memcpy(state.constants, constants, sizeof constants);
                    RS8Color actual = (RS8Color)1.f;
                    int pass = rs8_ps14_fragment(ram, &state, &face, (RS8Color){1,0,0,0}, &actual,
                                                  (RS8Color)0.f, 0, (RS8Color)0.f, &depth, 0);
                    if (pass != keep) ++incorrect;
                    if (pass) assert((rs8_pack(actual) & 0xffffffu) == rgb);
                    ++cases;
                }
            }
        }
    }
    if (incorrect) fprintf(stderr, "Filtered key: %u / %u incorrect\n", incorrect, cases);
    if (incorrect) exit(1);
    printf("Glide: %u filtered keys, neighbours and RGB8 ties OK\n", cases);
}

static void key_ramp(void)
{
    Combine copy = {1,0,0,0,0};
    Combiner c = combiner(&copy, &copy, 0, 0, 0, 0);
    key_combine(&c, 0, 0, (KeyRange){0}, 0, 0);
    assert(!c.key_source); // 1.1 guest
    key_combine(&c, 0, 0, (KeyRange){0}, 0, 1);
    RS8PSState state = {0};
    float constants[8][4];
    combine_constants(constants, 0, (KeyRange){0});
    memcpy(state.constants, constants, sizeof constants);
    // Change RHW by 4096x across a screen-linear two-byte ramp. The first
    // quarter must disappear for every channel, including the exact tie at .5.
    for (unsigned channel = 0; channel < 3; ++channel) {
        RS8PSFace face = {0};
        for (unsigned j = 0; j < 2; ++j) {
            float lo[3], hi[3];
            key_bounds(lo, hi, (2*j) << (8*channel), (KeyRange){0}, j ? 1.f / 1048576.f : 1.f / 256.f);
            face.v[j].t[1] = (RS8Color){lo[0], lo[1], lo[2], 1};
            face.v[j].t[2] = (RS8Color){hi[0], hi[1], hi[2], 1};
        }
        for (unsigned x = 0; x <= 256; ++x) {
            RS8Color weights = {256-x, x*4096, 0, 0}, pixel = (RS8Color)0.f;
            assert(run_key(&c, &state, 0, &face, weights, &pixel, pixel) == (x >= 64));
        }
    }
}

static unsigned check(Combine rgb, Combine alpha, unsigned invert, int use_alpha, uint32_t color,
                      uint32_t texture, uint32_t vertex, uint32_t z)
{
    Combiner c = combiner(&rgb, &alpha, invert & 1, invert & 2, use_alpha, 0);
    GlideProgram p;
    compile_combine(&p, &c);
    assert(p.code[0] == 0xffff0101 && p.code[p.count - 1] == 0xffff);
    RS8PSCode fn = {.size = p.count - 2};
    memcpy(fn.code, p.code + 1, fn.size * 4);
    RS8PSState state = {0};
    assert(rs8_ps_decode(&state.program, &fn));
    assert(state.program.samples == !!(c.inputs & USE_IMAGE));
    float constants[8][4];
    combine_constants(constants, color, (KeyRange){0});
    memcpy(state.constants, constants, sizeof constants);
    state.map[0].face[0] = (RS8Image){.format=RS8_8888, .width=1, .height=1};
    assert(rs8_append_level(&state.map[0].face[0], 0, 4));
    RS8Color tc[4] = {0}, secondary = rs8_rgba((c.inputs & USE_DEPTH ? z : 0) << 16);
    RS8Color actual = rs8_rgba(vertex & ((c.inputs & USE_RGB ? 0xffffff : 0) |
                                        (c.inputs & USE_ALPHA ? 0xff000000 : 0)));
    float depth = 1;
    const RS8Color grad[4] = {0};
    assert(rs8_ps_pixel((const uint8_t *)&texture, &state, tc, (RS8Color)0.f, grad, &actual, secondary, &depth));
    verify_keys(c, rgb.other, invert & 1, vertex, color, texture, &state, secondary, actual);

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

#include "test-textures.inc"

static void texture_keys(void)
{
    // Reverse red and green independently of blue and ignore both alphas.
    const uint32_t first[] = {0x11608020, 0x11208060, 0x60802011, 0x20806011};
    const uint32_t second[] = {0x99202080, 0x99802020, 0x20208099, 0x80202099};
    for (unsigned order = 0; order < 4; ++order) {
        KeyRange range = tex_chroma_range(order, first[order], second[order]);
        assert(range.low == 0x202020 && range.high == 0x608080);
        assert(tex_chroma_valid((TexChroma){range, 1}));
        assert(!tex_chroma_valid((TexChroma){range, 2}));
        assert(!tex_chroma_valid((TexChroma){{range.high, range.low}, 0}));
        assert(!tex_chroma_valid((TexChroma){{range.low, range.high | 0x1000000u}, 1}));
        for (unsigned channel = 0; channel < 4; ++channel) {
            for (unsigned n = 0; n < 256; ++n) {
                uint32_t color = (0x44444444u & ~(255u << (8*channel))) | (n << (8*channel));
                int match = channel == 3 || (n >= 32 && n <= (channel == 2 ? 96 : 128));
                assert(tex_chroma_sample(range, color) == (match ? 0 : color));
            }
        }
    }
    unsigned formats[] = {RGB565, ARGB1555, ARGB4444};
    unsigned modes[] = {V2_565, V2_1555, V2_4444};
    for (unsigned f = 0; f < 3; ++f) for (unsigned n = 0; n < 65536; ++n) {
        uint32_t color = tex_chroma_argb16(formats[f], (uint16_t)n);
        assert(color == v2_argb(modes[f], n));
        KeyRange exact = tex_chroma_range(0, color ^ 0xff000000u, color);
        assert(tex_chroma_sample(exact, color) == 0);
        assert(tex_chroma_sample(exact, color ^ 1) == (color ^ 1));
    }
    puts("Glide TEXCHROMA: 196608 packed texels, 4096 channel and byte-order checks OK");
}

int main(void)
{
    texture_keys();
    test_textures();
    key_ramp();
    key_filter();
    // Textured modulation with separately selected alpha, as used in GTA2.
    Combine mod = {3,1,0,1,0}, pass = {3,8,1,1,0};
    assert(check(mod, pass, 0, 1, 0x89abcdef, 0xe74411aa, 0xa060e088, 1));
    assert(combiner(&mod, &pass, 0, 0, 1, 0).inputs == (HAVE_INPUTS | USE_RGB | USE_IMAGE));
    Combine zero = {0,5,1,1,0};
    assert(combiner(&zero, &pass, 0, 0, 0, 0).inputs == HAVE_INPUTS);
    // Enabling the override must not bind a texture for a dead local RGB.
    assert(combiner(&zero, &pass, 0, 1, 0, 1).inputs == HAVE_INPUTS);
    assert(combiner(&pass, &pass, 0, 1, 0, 1).inputs == (HAVE_INPUTS | USE_IMAGE));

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
    printf("Glide: %u combine programs match (%u also single-stage), %u key tests and RGB ramps OK\n",
           total, fixed, 2*total);
}
