/* Compare the two-TMU shader against the equations in the public Glide
 * reference. Sample two independent 32-bit colour streams.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "tmupipe.h"

static RS8Color texture_reference(TexOp op, RS8Color local, RS8Color incoming,
                                  double detail, double fraction)
{
    RS8Color out;
    for (unsigned i = 0; i < 4; ++i) {
        Combine e = i == 3 ? (Combine){op.alpha, op.af, 0, 0, op.inverse_alpha} :
                             (Combine){op.rgb, op.rf, 0, 0, op.inverse_rgb};
        out[i] = (float)reference(e, local[i], incoming[i], local.w, incoming.w, fraction, detail);
    }
    return out;
}

static unsigned test_pipe(const TexOp op[2], unsigned seed, unsigned key_test, int full, int light, int tmu)
{
    // Different W and different coordinates. Sample texel 0 of the first
    // image and texel 1 of the second image with a perspective divide.
    uint32_t ram[4] = {seed, ~seed, seed << 16, seed * 23u + 71u};
    RS8Color up = texture_reference(op[1], rs8_rgba(ram[3]), (RS8Color)0.f,
                                    tmu ? 79./255. : 0., tmu ? 192./255. : 0.);
    RS8Color expected = texture_reference(op[0], rs8_rgba(ram[0]), up,
                                          tmu ? 128./255. : 0., tmu ? 64./255. : 0.);
    const uint32_t vertex = 0x905597be;
    RS8Color v = rs8_rgba(vertex);
    uint32_t key = key_test > 2 ? vertex : rs8_pack(expected);
    if (key_test && !(key_test & 1)) key ^= 1;
    Combine rgb = {3,8,0,1,0}, alpha = rgb;
    if (light && !full) {
        // The local colour alone still needs the TMU alpha. The high
        // bit overrides the selected local colour in both directions.
        rgb = (Combine){1, 0, seed & 1, 1, 0};
        for (unsigned j = 0; j < 3; ++j) expected[j] = expected.w >= .5f ? 0 : v[j];
        expected.w = 1.f;
    } else if (full) {
        // Both final channels subtract, multiply-add and invert. Alpha
        // gets its local value from Z, sampled from specular red.
        rgb = (Combine){8,5,key_test > 2,key_test > 2 ? 0 : 1,1};
        alpha = (Combine){7,3,2,1,1};
        int constant = light ? expected.w >= .5f : rgb.local != 0;
        for (unsigned j = 0; j < 3; ++j)
            expected[j] = (float)reference(rgb, constant ? 0 : v[j], rgb.other ? expected[j] : v[j],
                                           .5, expected.w, expected[j], expected.w);
        expected.w = (float)reference(alpha, .5, expected.w, .5, expected.w, expected.w, expected.w);
    }
    Combiner c = combiner(&rgb, &alpha, op[0].inverse_rgb, op[0].inverse_alpha, !light || full, light);
    if (light) assert((c.inputs & USE_LIGHT) && !fixed_combine(c.rgb).op);
    // Keep blue exact. Expand red and green on alternating seeds so
    // that a one-bit blue change remains outside the selected box.
    KeyRange range = key_interval(key, seed & 1 ? ((key ^ 0xffff00u) << 8) | RANGE_ON : KEY_ON);
    if (key_test) key_combine(&c, rgb.other, 0, range, op[0].inverse_rgb, 1);
    TexturePipe pipe;
        unsigned split = tmu ? seed >> 30 : 0;
    texture_pipe(&pipe, op, &c, 1, tmu, split);
    if ((split & 1) && (c.inputs & USE_IMAGE)) assert(pipe.factors & 1);
    if ((split & 2) && (c.inputs & USE_SECOND)) assert(pipe.factors & 2);
    if (light && !full) assert(pipe.needs_low == NEED_OPACITY);
    if (!pipe.needs_low) return 0;
    GlideProgram p;
    compile_textures(&p, &c, &pipe);
    assert(p.count <= sizeof p.code / sizeof *p.code && p.code[p.count-1] == 0xffff);
    RS8PS14Code fn = {.size = p.count - 1};
    memcpy(fn.code, p.code, fn.size * 4);
    RS8PSState state = {0};
    assert(rs8_ps14_decode(&state.program, &fn));
    assert(state.program.samples == (!!(c.inputs & USE_IMAGE) | (c.inputs & USE_SECOND ? 2u : 0u)));
    float constants[8][4];
    combine_constants(constants, 0, range);
    memcpy(state.constants, constants, sizeof constants);
    for (unsigned j = 0; j < 2; ++j) {
        RS8Image *image = state.map[j].face;
        *image = (RS8Image){.format=RS8_8888, .width=2, .height=1};
        assert(rs8_append_level(image, 8*j, 8));
    }
    RS8PSFace face = {0};
    face.v[0].t[0] = (RS8Color){.125f,.25f,0.f,.5f};
    face.v[0].t[1] = (RS8Color){.1875f,.125f,0.f,.25f};
    RS8Color step = (RS8Color)0.f;
    if (tmu) {
        if (!(c.inputs & USE_SECOND)) face.v[0].t[0] *= 2.f;
        for (unsigned j = 0; j < 2; ++j) {
            RS8Color uv = face.v[0].t[j];
            face.v[1].t[j] = face.v[2].t[j] = uv;
            face.v[1].t[j].x += .5f * uv.w;
            RS8Stage *s = &state.map[j].stage;
            s->u = 1;
            s->v = 1 | RS8_MIP_FLOOR;
            s->mip = 2;
            rs8_set_levels(s, j ? 0x3f400000 : 0x3e800000, 0);
            s->color = rs8_tmu_word((j ? 79 : 128) | (9 << 8) | (7 << 14), 7, 3, 0);
            assert(rs8_append_level(state.map[j].face, 8*j, 4));
        }
        step = (RS8Color){1,0,0,1};
    }
    if (key_test > 2) {
        unsigned offset = c.inputs & USE_SECOND ? 2 : 1;
        float lo[3], hi[3];
        key_bounds(lo, hi, vertex, range, 1.f / 256.f);
        memcpy(&face.v[0].t[offset], lo, sizeof lo);
        memcpy(&face.v[0].t[offset+1], hi, sizeof hi);
    }
    float z = .5f;
    RS8Color actual = v;
    int passed = rs8_ps14_fragment((const uint8_t *)ram, &state, &face, (RS8Color){1,0,0,0},
                                   &actual, (RS8Color).5f, 1, step, &z, 0);
    assert(passed == !(key_test & 1));
    if (passed) for (unsigned j = 0; j < 4; ++j)
        assert(fabsf(actual[j] - expected[j]) < .000001f);
    return 1;
}

static void test_textures(void)
{
    // Check both sides of every RGB8 step directly against RS-GPU's
    // packing operation, including the first positive transition.
    for (unsigned k = 1; k < 256; ++k) {
        float edge = key_transition(k);
        float below = __builtin_nextafterf(edge, 0.f);
        assert((rs8_pack((RS8Color)edge) & 255) == k);
        assert((rs8_pack((RS8Color)below) & 255) == k-1);
    }
    const unsigned ops[] = {0,1,2,3,4,5,6,7,8,9,16};
    const unsigned factors[] = {0,1,2,3,8,9,10,11};
    unsigned total = 0;
    for (unsigned i = 0; i < 11; ++i)
    for (unsigned f = 0; f < 8; ++f)
    for (unsigned a = 0; a < 11; ++a)
    for (unsigned j = 0; j < 11; ++j)
    for (unsigned flags = 0; flags < 16; ++flags) {
        TexOp stage[2] = {
            {ops[i],factors[f],ops[a],factors[(flags+f)%8],flags&1,flags&2},
            {ops[j],factors[(f+a)%8],ops[(i+j)%11],factors[(f+j)%8],flags&4,flags&8}
        };
        total += test_pipe(stage, next(), 0, 0, 0, 0);
        total += test_pipe(stage, next(), (i+f+a+j+flags)%5, 1, 0, 0);
        total += test_pipe(stage, next(), (i+f+a+j+flags)%5, 1, 1, 0);
    }
    unsigned dynamic = 0;
    const unsigned weights[] = {4,5,12,13};
    for (unsigned a = 0; a < 11; ++a)
    for (unsigned b = 0; b < 11; ++b)
    for (unsigned i = 0; i < 16; ++i)
    for (unsigned j = 0; j < 16; ++j) {
        TexOp stages[2] = {
            {ops[a],weights[i&3],ops[b],weights[i>>2],j&1,j&2},
            {ops[b],weights[j&3],ops[a],weights[j>>2],i&1,i&2}
        };
        dynamic += test_pipe(stages, next(), 0, 0, 0, 1);
        dynamic += test_pipe(stages, next(), (i+j)%5, 1, i&1, 1);
    }
    printf("Glide: %u detail and LOD fraction pipelines including chroma and alpha lighting OK\n", dynamic);
    TexOp modulate[] = {{3,1,3,1,0,0},{1,0,1,0,0,0}};
    for (unsigned i = 0; i < 256; ++i)
        total += test_pipe(modulate, next(), 1+i%2, 0, 0, 0);
    for (unsigned i = 0; i < 256; ++i) for (unsigned flags = 0; flags < 4; ++flags) {
        TexOp single[] = {{1,0,1,0,0,flags&1},{0}};
        total += test_pipe(single, (i << 24) | (flags >> 1), 0, 0, 1, 0);
    }
    TexOp saturated[] = {{8,2,7,3,1,1},{16,1,9,3,1,1}};
    for (unsigned i = 0; i < 4096; ++i)
        total += test_pipe(saturated, next(), i%5, 1, 0, 0);
    printf("Glide: %u texture pipelines, independent W, keyed modulation and texture alpha lighting OK\n", total);
}
