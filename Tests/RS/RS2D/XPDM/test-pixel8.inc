// Shader Model 1 register files, pairing and dependent reads, plus
// an end-to-end cubemap lookup through the guest-address interface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "test-pixel14.inc"
#include "test-cube-lod.inc"
#include "test-volume-span.inc"

static void test_volume_span8(void)
{
    // Both screen derivatives contribute to the same axis. A single
    // derivative would give four taps rather than five.
    RS8VolumeSpan span = rs8_volume_span((RS8Color){0},3.f/16,4.f/16,16,16,16,16);
    assert(span.step.w == 5 && fabsf(span.step.z - 1.f/16) < 1.e-6f && fabsf(span.lod) < 1.e-5f);
    // A full-rank rotated footprint with orthogonal texel axes 10 and 2.
    span = rs8_volume_span((RS8Color){.375f,0,0,.125f},.5f,0,16,16,16,16);
    assert(span.step.w == 5 && fabsf(span.lod - 1.f) < 1.e-5f);
    assert(fabsf(span.step.x - .075f) < 1.e-6f && fabsf(span.step.z - .1f) < 1.e-6f);
    assert(!rs8_volume_span((RS8Color){0},0,0,16,16,16,16).step.w);
    assert(!rs8_volume_span((RS8Color){0},0x1p30f,0,16,16,16,16).step.w);
    assert(!rs8_volume_span((RS8Color){1,0,0,1},0,0,16,16,16,16).step.w);
    uint32_t pixels[VOLUME_SPAN_WORDS];
    const uint8_t *ram = (const uint8_t *)pixels;
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode) for (unsigned test = 0; test < VOLUME_SPAN_CASES; ++test) {
        RS8PS20State s = {0};
        volume_span8(&s,mode,0,pixels,test);
        for (unsigned axis = 0; axis < 2; ++axis) for (int sign = -1; sign <= 1; sign += 2)
            for (unsigned y = 0; y < 2; ++y) {
                RS8PSFace f = {0};
                RS8Color w = {1,0,0,0}, step = {1,0,0,1}, zero = {0}, got = {0};
                f.v[0].t[0] = f.v[2-axis].t[0] = volume_span_coord8(test,(float)y);
                f.v[1+axis].t[0] = volume_span_coord8(test,(float)y + sign);
                float depth = -1.f;
                if (s.base.model20)
                    assert(rs8_ps20_fragment(ram,&s,&f,w,&got,zero,1,step,&depth,(RS8PS20Steps){0}));
                else assert(rs8_ps_fragment_at(ram,&s.base,&f,w,&got,zero,1,step,&depth,0));
                unsigned want = 0xff000000u | volume_span_rgb8(test,y);
                if (rs8_pack(got) != want)
                    fprintf(stderr,"Volume CPU %u test %u axis %u sign %d row %u: %08x != %08x\n",
                            mode,test,axis,sign,y,rs8_pack(got),want);
                assert(rs8_pack(got) == want);
            }
    }
    puts("RS-GPU anisotropic volume: both axes and signs, W addressing and oblique spans OK");
}

// Crossing a seam should still read red. A two-texel step should
// read green. Scaling a direction alone must keep the original level.
static void test_cube_lod8(void)
{
    uint16_t pixels[6*88];
    cube_levels8(pixels);
    const uint8_t *ram = (const uint8_t *)pixels;
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode) {
        RS8PS20State s = {0};
        cube_program8(&s, mode, 0);
        for (unsigned side = 0; side < 6; ++side) for (unsigned i = 0; i < 3; ++i) {
            RS8Color a = {0,0,0,1};
            a[side/2] = (side & 1) ? -1.f : 1.f;
            unsigned minor = side < 4 ? 2 : 0;
            if (!i) a[minor] = 63.f/64;
            RS8Color b = a;
            if (!i) b[minor] = 65.f/64;
            if (i == 1) b[minor] = .5f;
            if (i == 2) b *= 1.5f;
            if (mode == CUBE_PROJECT) b *= 2.f;
            for (unsigned axis = 0; axis < 2; ++axis) {
                RS8PSFace face = {0};
                RS8Color w = {1,0,0,0}, step = {1,0,0,1}, zero = {0}, got = {0};
                float depth = -1.f;
                face.v[0].t[0] = face.v[2-axis].t[0] = a;
                face.v[1+axis].t[0] = b;
                if (s.base.model20)
                    assert(rs8_ps20_fragment(ram, &s, &face, w, &got, zero, 1, step, &depth, (RS8PS20Steps){0}));
                else assert(rs8_ps_fragment_at(ram, &s.base, &face, w, &got, zero, 1, step, &depth, 0));
                assert(got.x == (i != 1) && got.y == (i == 1) && !got.z && got.w == 1);
            }
        }
    }
    puts("RS-GPU cube LOD: six faces, projected axes, dependent reads and radial changes OK");

    uint16_t span[6*CUBE_SPAN_WORDS];
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode) for (unsigned test = 0; test < CUBE_SPAN_CASES; ++test) {
        RS8PS20State s = {0};
        cube_span8(&s,mode,0,span,test);
        const uint8_t *bytes = (const uint8_t *)span;
        for (unsigned strip = 0; strip < 12; ++strip) for (unsigned axis = 0; axis < 2; ++axis)
            for (int sign = -1; sign <= 1; sign += 2) {
                RS8PSFace f = {0};
                RS8Color w = {1,0,0,0}, step = {1,0,0,1}, zero = {0}, got = {0};
                float depth = -1.f;
                float t = cube_span_t8(test,0);
                f.v[0].t[0] = f.v[2-axis].t[0] = cube_span_coord8(strip,t*sign);
                f.v[1+axis].t[0] = cube_span_coord8(strip,(t+1.f)*sign);
                if (s.base.model20)
                    assert(rs8_ps20_fragment(bytes,&s,&f,w,&got,zero,1,step,&depth,(RS8PS20Steps){0}));
                else assert(rs8_ps_fragment_at(bytes,&s.base,&f,w,&got,zero,1,step,&depth,0));
                assert(rs8_pack(got) == (0xff000000u | cube_span_rgb8(test,0)));
            }
    }
    puts("RS-GPU anisotropic cube: both axes and signs on six faces, 1x-16x, level clamps and bias OK");

    for (unsigned mode = STEP_AR; mode < STEP_PROGRAMS; ++mode) {
        RS8PS20State s = {0};
        dependent_program8(&s, mode, 0, pixels);
        for (unsigned axis = 0; axis < 2; ++axis) for (unsigned i = 0; i < 4; ++i) {
            RS8PSFace f = {0};
            for (unsigned v = 0; v < 3; ++v)
                dependent_input8(&f.v[v], mode, v == 1+axis && (i & 1) ? 1.f : 0.f);
            RS8Color w = {1,0,0,0}, step = {1,0,0,1}, zero = {0}, got = {0};
            float z = -1.f;
            assert(rs8_ps_fragment_at(ram, &s.base, &f, w, &got, zero, i >> 1, step, &z, 0));
            assert(got.x == !(i & 1) && got.y == (i & 1) && !got.z && got.w == 1);
        }
        for (unsigned j = 0; j < 4; ++j) {
            s.base.map[j].stage.mip = 1;
            s.base.map[j].stage.mag = s.base.map[j].stage.min;
        }
        assert(!rs8_legacy_steps(&s.base));
    }
    puts("RS-GPU ps_1_1 to ps_1_3: dependent addresses, matrix rows and chained LOD OK");
}

static void check_mip8(void)
{
    // Compare to the double-precision definition across all mip
    // transitions and every binary exponent in the sampler's range.
    assert(rs8_footprint_lod(0) < -1000 && !rs8_footprint_lod(1) && rs8_footprint_lod(INFINITY) > 1000);
    for (int e = -126; e <= 127; ++e) for (unsigned i = 0; i < 4096; ++i) {
        float square = ldexpf(1.f + (float)i / 4096.f, e);
        double exact = .5 * log2((double)square);
        assert(fabs(rs8_footprint_lod(square) - exact) < (fabs(exact) < 16 ? 1.e-6 : 2.e-6));
    }
    RS8Stage sampler = {.u = 4, .v = 1, .mip = 3};
    rs8_set_sampler(&sampler, 0x5432abcd, 1);
    for (unsigned i = 0; i < 65536; ++i) {
        unsigned bias = 0xbf000000u + i;
        rs8_set_levels(&sampler, bias, i % 16);
        assert(rs8_mip_valid(&sampler) && rs8_address_valid(&sampler));
        assert(rs8_bias_word(sampler.u, sampler.mip) == bias && (sampler.mip & 3) == 3);
        assert((sampler.u & RS8_SRGB_READ) && rs8_border(sampler.u, sampler.v) == 0x5432abcd);
        assert(rs8_max_mip(sampler.u) == (i % 16 < 13 ? i % 16 : 12));
    }
    rs8_set_levels(&sampler, 0xc1800000, 0); // 2^18 texels, bias -16
    RS8Mip m = rs8_choose_mip(sampler.u, sampler.v, sampler.mip, 1, 2, 7, rs8_footprint_lod(0x1p36f));
    assert(m.level == 2 && !m.linear && !m.fraction);
    rs8_set_levels(&sampler, 0x40200000, 0); // 1/4 texel, bias +2.5
    m = rs8_choose_mip(sampler.u, sampler.v, sampler.mip, 1, 2, 7, rs8_footprint_lod(.0625f));
    assert(!m.level && !m.linear && m.fraction == .5f);
    m = rs8_choose_mip(sampler.u, sampler.v, sampler.mip, 1, 2, 7, rs8_footprint_lod(0));
    assert(!m.level && m.linear && !m.fraction);
    sampler.u |= 15u << 11;
    assert(!rs8_mip_valid(&sampler));
    rs8_set_levels(&sampler, 0xff800000, 1);
    assert(!rs8_mip_valid(&sampler));
    rs8_set_levels(&sampler, 0x80000000, 0);
    assert(sampler.u == 0xabcd0104 && sampler.mip == 3 && rs8_mip_valid(&sampler));
    sampler.mip |= 4;
    assert(!rs8_mip_valid(&sampler));
    // A previous trilinear bump-map difference ended up one green
    // level apart in RGB565, with identical squared footprints.
    assert(fabs(rs8_footprint_lod(0x1.b335b2p+3f) - 1.8827835) < 1.e-7);
}

static void ps_sampling_modes(void)
{
    RS8Packet q = {.op = RS8_PS_DRAW, .width = 320, .height = 200, .primitive = RS8_SINGLE};
    RS8Target target = {.q = &q};
    RS8PSState base = {0};
    RS8PSCode fn = {.size = 5, .code = {66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000}};
    assert(rs8_ps_decode(&base.program, &fn));
    base.map[0].stage = (RS8Stage){.u=1, .v=1, .min=2, .mag=2, .mip=2};
    base.map[0].face[0].levels = 2;
    // Setting the individual fixed-function options leaves programs alone.
    rs8_configure_raster(NULL, NULL, "legacy", "legacy");
    rs8_ps_sampling(&target, &base);
    assert(!base.map[0].sampling);
    rs8_configure_raster("legacy", NULL, NULL, NULL);
    for (unsigned k = 0; k < 13; ++k) {
        RS8PSState ps = base;
        RS8Stage *s = &ps.map[0].stage;
        q.op = RS8_PS_DRAW;
        q.primitive = RS8_SINGLE;
        switch (k) {
        case 0: s->mip = 3; break;
        case 1: s->min = 4; break;
        case 2: s->mag = 1; break;
        case 3: s->v |= RS8_MIP_DITHER; break;
        case 4: ps.projection = 3; break;
        case 5: ps.legacy_steps = 2; break;
        case 6: ps.map[0].depth = 2; break;
        case 7: ps.cubes = 1; break;
        case 8: ps.program.phase14 = 1; break;
        case 9: ps.model20 = 1; break;
        case 10: q.op = RS8_PS_CASCADE; break;
        case 11: q.primitive = RS8_POINTS; break;
        case 12: ps.program.writes_depth = 1; break;
        }
        rs8_ps_sampling(&target, &ps);
        assert(!ps.map[0].sampling);
    }
    q.op = RS8_PS_CASCADE;
    base.program.count = 0;
    base.projection = 4;
    for (unsigned k = 0; k < 4; ++k) {
        RS8PSState ps = base;
        if (k == 1) ps.cubes = 1;
        if (k == 2) ps.map[0].stage.color = RS8_BUMP;
        if (k == 3) ps.program.phase14 = 1;
        rs8_ps_sampling(&target, &ps);
        unsigned expected = RS8_FILTER_5 | RS8_FIXED_LOD | q.width | (q.height << 16);
        assert(ps.map[0].sampling == (k ? 0 : expected));
    }
    rs8_configure_raster(NULL, NULL, NULL, NULL);
}

// The unused third component can hold an unrelated intermediate.
// Red at (0,0) and green at (.75,.25) distinguish a bad fallback
// coordinate from both the requested sample and a discarded pixel.
static void test_plane_coordinates8(void)
{
    const uint16_t pixels[] = {0xf800,0x07e0,0x001f,0xffff,0xf81f};
    const uint8_t *ram = (const uint8_t *)pixels;
    const RS8Image plane = {.width=2, .height=2, .levels=2, .format=RS8_565,
                            .offset={0,8}, .pitch={4,2}};
    const float unused[] = {0, 0x1p110f, INFINITY, NAN};
    for (unsigned mode = 0; mode < CUBE_PROGRAMS; ++mode) {
        RS8PS20State s = {0};
        spatial_program8(&s,mode,SPATIAL_2D);
        s.base.map[0].face[0] = plane;
        for (unsigned i = 0; i < sizeof unused/sizeof *unused; ++i) {
            RS8PSFace f = {0};
            RS8Color w = {1,0,0,0}, step = {1,0,0,1}, zero = {0}, got = {0};
            // The projected cases start inside the vertex input limits.
            int project = mode == CUBE_PROJECT || (mode == CUBE_PS11 && i == 1);
            s.base.projection = project ? 4 : 0;
            float q = project ? 0x1p-110f : 1.f, depth = -1;
            for (unsigned j = 0; j < 3; ++j)
                f.v[j].t[0] = (RS8Color){.75f*q,.25f*q,project ? 1.f : unused[i],q};
            if (s.base.model20)
                assert(rs8_ps20_fragment(ram,&s,&f,w,&got,zero,1,step,&depth,(RS8PS20Steps){0}));
            else assert(rs8_ps_fragment_at(ram,&s.base,&f,w,&got,zero,1,step,&depth,0));
            assert(rs8_pack(got) == 0xff00ff00);
        }
    }

    RS8VS20 vs = {.ram=ram};
    vs.program.extended = RS8_VS30_MODE;
    vs.program.output.sampler[0] = SPATIAL_2D;
    vs.map[0].face[0] = plane;
    vs.map[0].stage = (RS8Stage){.min=1,.mag=1,.mip=2,.u=3,.v=3};
    RS8VSInstruction read = {.op=95,.arg={0xe40000,0xe40000}}; // texldl from r0, s0
    int address[5] = {0};
    for (unsigned i = 0; i < sizeof unused/sizeof *unused; ++i) {
        RS8Vec r = {.75f,.25f,unused[i],0};
        assert(rs8_pack(rs8_vs20_math(&vs,&read,&r,address)) == 0xff00ff00);
        r.w = 1;
        assert(rs8_pack(rs8_vs20_math(&vs,&read,&r,address)) == 0xffff00ff);
    }
    for (unsigned i = 0; i < 4; ++i) {
        RS8Vec r = {.75f,.25f,0,0};
        r[i] = INFINITY;
        assert(rs8_pack(rs8_vs20_math(&vs,&read,&r,address)) == (i == 2 ? 0xff00ff00u : 0));
    }
    puts("RS-GPU 2D sampling: projected XY, ps_1_x, ps_2_0 and vertex LOD ignore unused Z");
}

static void ps_math(void)
{
    ps_math14();
    test_plane_coordinates8();
    test_cube_lod8();
    test_volume_span8();
    check_mip8();
    ps_sampling_modes();
    // Two encodings for -1, independent signs and RGBA order.
    RS8Color normal = rs8_delta(0x007f8180u, RS8_Q8W8V8U8);
    assert(normal.x == -1 && normal.y == -1 && normal.z == 1 && !normal.w);
    normal = rs8_delta(0xff4001c0u, RS8_Q8W8V8U8);
    assert(normal.x == -64.f / 127 && normal.y == 1.f / 127 &&
           normal.z == 64.f / 127 && normal.w == -1.f / 127);
    normal = rs8_delta(0x80007fffu, RS8_V16U16);
    assert(normal.x == 1 && normal.y == -1 && normal.z == 1 && normal.w == 1);
    normal = rs8_delta(0x807fu, RS8_V8U8);
    assert(normal.x == 1 && normal.y == -1 && normal.z == 1 && normal.w == 1);
    RS8PSState env = {0};
    enum { r0 = 0x80e40000u, v0 = 0x90e40000u, c0 = 0xa0e40000u, t0 = 0xb0e40000u,
           out = 0x800f0000u, tex = 0xb00f0000u };
    RS8PSCode fn = {.size = 3, .code = {1, out, v0}};
    RS8Color a = {.25f, .75f, .5f, 1}, b = {.75f, .25f, .5f, 1}, w = {1,0,0,0}, got;
    RS8PSFace face = {0};
    env.constants[0] = (RS8Color).5f;
    static const struct { unsigned op, len; float x, y; } alu[] = {
        {1,3,.25f,.75f}, {2,4,1,1}, {3,4,0,.5f}, {4,5,.6875f,.6875f},
        {5,4,.1875f,.1875f}, {8,4,.625f,.625f}, {18,5,.5625f,.3125f}, {80,5,.75f,.25f}
    };
    uint8_t ram[64] = {0};
    for (unsigned i = 0; i < sizeof alu / sizeof *alu; ++i) {
        fn.code[0] = alu[i].op;
        fn.code[3] = v0 + 1;
        fn.code[4] = c0;
        fn.size = alu[i].len;
        got = a;
        assert(rs8_ps_decode(&env.program, &fn) &&
               rs8_ps_fragment(ram, &env, &face, w, &got, b));
        assert(got.x == alu[i].x && got.y == alu[i].y);
        --fn.size;
        assert(!rs8_ps_decode(&env.program, &fn));
    }
    // Complement, bias, negate, scale and mask. The alpha instruction
    // must observe the old red channel before the paired MOV commits.
    fn = (RS8PSCode){.size = 9, .code = {
        1, out, v0, 1, 0x80070000u, v0 | 0x06000000, 0x40000001u, 0x80080000u, 0x80000000
    }};
    got = a;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == .75f && got.y == .25f && got.w == .25f);
    fn.code[7] = out;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn = (RS8PSCode){.size = 3, .code = {1, 0x811f0000u, 0x93e40000}};
    got = a;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == .5f && got.y == 0 && got.w == 0);
    fn.code[2] = r0 + 2;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn.code[2] = c0 + 8;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn.code[2] = t0 + 4;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn.code[2] = v0 | 0xf000000;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn = (RS8PSCode){.size = 7, .code = {65, tex, 64, tex + 1, 1, out, t0 + 1}};
    face.v[0].t[0].z = -.25f;
    assert(rs8_ps_decode(&env.program, &fn) && !rs8_ps_fragment(ram, &env, &face, w, &got, b));
    face.v[0].t[0].z = .25f;
    face.v[0].t[1] = (RS8Color){1.1f, -.5f, .75f, .25f};
    assert(rs8_ps_fragment(ram, &env, &face, w, &got, b) && got.x == 1 && got.y == 0 && got.w == 1);
    // A dependent bump read uses the destination stage's matrix.
    RS8PSMap *m = &env.map[1];
    m->face[0] = (RS8Image){.width = 2, .height = 2, .format = RS8_565, .levels = 1, .pitch = {4}};
    m->stage = (RS8Stage){.min=1, .mag=1, .u=3, .v=3};
    m->bump[0] = m->bump[3] = 1;
    m->bump[4] = .5f;
    const uint16_t pixels[4] = {0xf800,0x07e0,0x001f,0xffff};
    memcpy(ram, pixels, sizeof pixels);
    face.v[0].t[0] = (RS8Color){.75f,.25f,.75f,1};
    face.v[0].t[1] = (RS8Color)0.f;
    fn = (RS8PSCode){.size = 8, .code = {64, tex, 67, tex + 1, t0, 1, out, t0 + 1}};
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 0 && got.y == 1 && got.z == 0 && got.w == 1);
    fn.code[2] = 68;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.y == .375f && got.w == .375f);
    fn.code[2] = 69;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 1 && got.y == 1 && got.z == 1);
    fn.code[2] = 70;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 0 && got.y == 0 && got.z == 1);
    // Consecutive dot products provide the final U and V, or a cube direction.
    env.map[2] = env.map[3] = *m;
    face.v[0].t[1].x = face.v[0].t[2].y = face.v[0].t[3].z = 1;
    fn = (RS8PSCode){.size = 11, .code = {64, tex, 71, tex+1, t0, 72, tex+2, t0, 1, out, t0+2}};
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 0 && got.y == 1 && got.z == 0);
    fn.code[2] = 73;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn = (RS8PSCode){.size = 14, .code = {
        64, tex, 73, tex+1, t0, 73, tex+2, t0, 74, tex+3, t0, 1, out, t0+3
    }};
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 0 && got.y == 1 && got.z == 0);
    fn.code[8] = 77;
    face.v[0].t[0] = (RS8Color){0, 0, 1, 0};
    face.v[0].t[1].w = -.75f;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.y == 1 && got.z == 0);
    fn = (RS8PSCode){.size = 15, .code = {
        64, tex, 73, tex+1, t0, 73, tex+2, t0, 76, tex+3, t0, c0, 1, out, t0+3
    }};
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == 1 && got.y == 0);
    fn.code[6] = tex + 3;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn.code[6] = tex + 2;
    fn.code[11] = v0;
    assert(!rs8_ps_decode(&env.program, &fn));

    // ps_1_2: signed comparisons are component-wise and include zero.
    // A four-component dot product also needs the alpha term.
    fn = (RS8PSCode){.size = 6, .code = {RS8_PS12, 88, out, v0 | 0x02000000, c0, v0+1}};
    got = a;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == b.x && got.y == .5f && got.z == .5f && got.w == .5f);
    fn.code[4] = r0;
    assert(!rs8_ps_decode(&env.program, &fn)); // CMP reads its destination
    fn = (RS8PSCode){.size = 5, .code = {RS8_PS12, 9, out, v0, c0}};
    env.constants[0] = (RS8Color).25f;
    got = a;
    assert(rs8_ps_decode(&env.program, &fn) && rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == .625f && got.y == .625f && got.z == .625f && got.w == .625f);
    fn.code[0] = 0xffff0101u;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn = (RS8PSCode){.size = 4, .code = {9, out, v0, c0}};
    assert(!rs8_ps_decode(&env.program, &fn)); // legacy transport
    fn = (RS8PSCode){.size = 1, .code = {RS8_PS13}};
    for (unsigned i = 0; i < 5; ++i) {
        const unsigned dp[] = {9, out, v0, c0};
        memcpy(fn.code + fn.size, dp, sizeof dp);
        fn.size += 4;
        assert(!!rs8_ps_decode(&env.program, &fn) == (i < 4));
    }
    fn = (RS8PSCode){.size = 1, .code = {RS8_PS12}};
    for (unsigned i = 0; i < 4; ++i) {
        const unsigned cmp[] = {88, out, v0, c0, v0+1};
        memcpy(fn.code + fn.size, cmp, sizeof cmp);
        fn.size += 5;
        assert(!!rs8_ps_decode(&env.program, &fn) == (i < 3));
    }

    // Co-issue does not turn a two-slot compare into a one-slot MOV.
    // texbeml also occupies one arithmetic slot.
    for (unsigned cmp = 0; cmp < 2; ++cmp) {
        fn = cmp ? (RS8PSCode){.size = 9, .code = {
            RS8_PS13, 1, 0x80070000, v0, 0x40000058, 0x80080000, v0, c0, v0+1
        }} : (RS8PSCode){.size = 5, .code = {66, tex, 68, tex+1, t0}};
        for (unsigned j = 0; j < 8 - cmp; ++j) {
            const unsigned mov[] = {1, out, v0};
            memcpy(fn.code + fn.size, mov, sizeof mov);
            fn.size += 3;
            assert(!!rs8_ps_decode(&env.program, &fn) == (j < 7 - cmp));
        }
    }

    // Use distinct texels at (u,0) and (u,v). The 1D lookup must
    // clear V, while texreg2rgb uses the previous register's RGB.
    face.v[0].t[0] = (RS8Color){.75f,.75f,.25f,1};
    face.v[0].t[1] = (RS8Color){1,0,0,0};
    fn = (RS8PSCode){.size = 9, .code = {RS8_PS12, 64, tex, 82, tex+1, t0, 1, out, t0+1}};
    assert(rs8_ps_decode(&env.program, &fn) && env.program.coords == 1 && env.program.samples == 2);
    assert(rs8_ps_fragment(ram, &env, &face, w, &got, b) && rs8_pack(got) == 0xffffffffu);
    fn.code[3] = 83;
    assert(rs8_ps_decode(&env.program, &fn) && env.program.coords == 3 && env.program.samples == 2);
    assert(rs8_ps_fragment(ram, &env, &face, w, &got, b) && rs8_pack(got) == 0xff00ff00u);
    fn.code[3] = 85;
    assert(rs8_ps_decode(&env.program, &fn) && env.program.coords == 3 && !env.program.samples);
    assert(rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == .75f && got.y == .75f && got.z == .75f && got.w == .75f);
    fn = (RS8PSCode){.size = 15, .code = {
        RS8_PS12, 64, tex, 73, tex+1, t0, 73, tex+2, t0, 86, tex+3, t0, 1, out, t0+3
    }};
    assert(rs8_ps_decode(&env.program, &fn) && env.program.coords == 15 && !env.program.samples);
    assert(rs8_ps_fragment(ram, &env, &face, w, &got, b));
    assert(got.x == .75f && got.y == .75f && got.z == .25f && got.w == 1);
    fn.code[6] = 85;
    assert(!rs8_ps_decode(&env.program, &fn));

    fn = (RS8PSCode){.size = 12, .code = {
        RS8_PS13, 64, tex, 71, tex+1, t0, 84, tex+2, t0, 1, out, t0
    }};
    assert(rs8_ps_decode(&env.program, &fn) && env.program.writes_depth && !env.program.samples);
    for (unsigned k = 0; k < 5; ++k) {
        const float numerator[] = {.75f, .25f, -.25f, 2.f, 0.f};
        const float denominator[] = {1.f, .5f, .5f, .5f, 0.f}, z[] = {.75f, .5f, 0.f, 1.f, 1.f};
        face.v[0].t[1] = (RS8Color){numerator[k],0,0,0};
        face.v[0].t[2] = (RS8Color){denominator[k],0,0,0};
        float depth = -1.f;
        assert(rs8_ps_fragment_at(ram, &env, &face, w, &got, b, false, (RS8Color)0.f, &depth, 0));
        assert(depth == z[k] && got.x == .75f);
    }
    fn.code[11] = t0+2;
    assert(!rs8_ps_decode(&env.program, &fn)); // consumed by depth
    fn.code[11] = t0;
    fn.code[0] = RS8_PS12;
    assert(!rs8_ps_decode(&env.program, &fn));
    fn.code[0] = RS8_PS13;
    fn.code[3] = 85;
    assert(!rs8_ps_decode(&env.program, &fn)); // no 3x2 pad
}

static unsigned pixel_issue(ND2 *d, RS8PSDraw *call)
{
    Machine *machine = d->context;
    memcpy((BYTE *)machine->pages + 193, call, sizeof *call);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + 193);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// The pixel packet carries the whole c0..c7 bank for every version.
// Ignore stale exceptional values, keep the good lanes and clamp only
// the local copy before running MOV r0,c7.
static void pixel_constants1(ND2 *d, RS8PSDraw call)
{
    Machine *m = d->context;
    BYTE *ram = (BYTE *)m->pages;
    RS8Packet *q = &call.vertex.triple.env.dual.model.packet;
    q->style.compare_z = 8;
    const unsigned versions[] = {0, RS8_PS12, RS8_PS13, RS8_PS14};
    for (unsigned j = 0; j < 4; ++j) {
        q->op = j == 3 ? RS8_PS14_DRAW : RS8_PS_DRAW;
        RS8PS14Code code = {0};
        if (j) code.code[code.size++] = versions[j];
        code.code[code.size++] = 1;
        code.code[code.size++] = 0x800f0000u;
        code.code[code.size++] = 0xa0e40007u;
        memcpy(ram + 0xff1, &code, sizeof code);
        for (unsigned i = 0; i < 4; ++i) {
            RS8PS20State state = {0};
            const unsigned stale[] = {0x80000000,0x3e800000,0xff800000,0x7f800001};
            const unsigned output[] = {0xff800000,0x7f800000,0x7fc00000,0x40000000};
            const unsigned finite[] = {0,0,0x3f800000,0x3f800000};
            memset(call.pixel.constants, 0, sizeof call.pixel.constants);
            memcpy(call.pixel.constants[7], i & 2 ? output : finite, sizeof output);
            if (i & 1) memcpy(call.pixel.constants[0], stale, sizeof stale);
            RS8PSDraw original = call;
            assert(rs8_ps_open(d, &call, &state, q->op));
            if (i & 1) {
                RS8Vec c = state.base.constants[0];
                assert(!c.x && signbit(c.x) && c.y == .25f && c.z == -1 && !c.w);
            }
            RS8Vec c = state.base.constants[7];
            assert(c.x == (i & 2 ? -1 : 0) && c.y == !!(i & 2) && c.z == !(i & 2) && c.w == 1);
            assert(!memcmp(&original, &call, sizeof call));
            for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
                d->gpu[ND2_GPU_PITCH*y + x] = 0xf800;
            assert(pixel_issue(d, &call) == ND2_OK);
            assert(!memcmp(ram + 193, &original, sizeof original));
            for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
                bool hit = x && y && x < 7 && y < 7;
                assert(d->gpu[ND2_GPU_PITCH*y + x] == (hit ? (i & 2 ? 0x7e0 : 0x1f) : 0xf800));
            }
        }
        code.code[code.size - 1]++; // There is no c8 in ps_1_x.
        memcpy(ram + 0xff1, &code, sizeof code);
        assert(pixel_issue(d, &call) == ND2_INVALID);
    }
}

// Exercise a page-crossing ps_1_4 command on the integrated GPU. The
// bound image is stage 4 and the live coordinate comes from set 5.
static void pixel_draw14(ND2 *d)
{
    Machine *m = d->context;
    BYTE *ram = (BYTE *)m->pages;
    RS8PSDraw call = {.pixel = {.program = 0x4ff1}};
    RS8Packet *q = &call.vertex.triple.env.dual.model.packet;
    *q = (RS8Packet){.size = sizeof *q, .version = RS8_VERSION, .cards = 1, .op = RS8_PS14_DRAW,
        .width = 8, .height = 8, .vertices = 0x5c01, .stride = 64, .bytes = 256, .fvf = 0x604,
        .primitive = RS8_STRIP, .count = 2,
        .style = {.cull=3, .shade=2, .z=1, .write_z=1, .compare_z=4}};
    RS8PS14Code code = {.size=13, .code={
        RS8_PS14, 64,0x80070005u,0xb0e40005u, RS8_PHASE, 87,0x800f0005u,
        66,0x800f0004u,0xb0e40005u, 1,0x800f0000u,0x80e40004u}};
    code.upper.extra[0].layer.stage = (RS8Stage){.min=1, .mag=1, .u=3, .v=3, .mip=1};
    code.upper.extra[1].layer.stage.coord = 5;
    code.upper.maps[0] = 0x5f01;
    RS8Image im = {.width=2, .height=1, .format=RS8_565, .levels=1, .pitch={4}, .offset={XPDM_HEAP}};
    const uint16_t colors[] = {0xf800,0x07e0};
    float vertices[4][16] = {{1,1,.75f,1}, {7,1,.75f,1}, {1,7,.75f,1}, {7,7,.75f,1}};
    for (unsigned i = 0; i < 4; ++i) {
        vertices[i][14] = .5f;
        vertices[i][15] = 1.f;
    }
    memcpy(ram + 0x1c01, vertices, sizeof vertices);
    pixel_constants1(d, call);
    memcpy(ram + 0x1f01, &im, sizeof im);
    memcpy((BYTE *)d->pixels + XPDM_HEAP, colors, sizeof colors);
    memcpy(ram + 0xff1, &code, sizeof code);
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
        unsigned pos = ND2_GPU_PITCH*y + x;
        d->gpu[pos] = 0x1f;
        d->gpu[ND2_GPU_WORDS + pos] = 32768;
    }
    assert(pixel_issue(d, &call) == ND2_OK);
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
        unsigned pos = ND2_GPU_PITCH*y + x;
        bool hit = x && y && x < 7 && y < 7;
        assert(d->gpu[pos] == (hit ? 0x7e0 : 0x1f));
        assert(d->gpu[ND2_GPU_WORDS + pos] == 32768);
    }
    code.upper.extra[1].layer.stage.coord = 6;
    memcpy(ram + 0xff1, &code, sizeof code);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    code.upper.extra[1].layer.stage.coord = 5;
    code.upper.maps[0] = 0x5ffe;
    memcpy(ram + 0xff1, &code, sizeof code);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    // Fixed-function extension is a separate, shorter record. Reuse
    // one image at all six stages, but vary the coordinate set.
    q->op = RS8_CASCADE6;
    q->style.compare_z = 8;
    call.vertex.binding.layers = 6;
    RS8Stage select = {.min=1, .mag=1, .u=3, .v=3, .mip=1,
                       .color=2, .color1=2, .alpha=2, .alpha1=2};
    q->style.stage = call.vertex.triple.env.dual.second.layer.stage = select;
    call.vertex.triple.third.layer.stage = call.pixel.fourth.layer.stage = select;
    for (unsigned j = 0; j < 4; ++j) call.pixel.maps[j] = 0x5f01;
    RS8PSUpper upper = {.maps={0x5f01,0x5f01}};
    upper.extra[0].layer.stage = upper.extra[1].layer.stage = select;
    upper.extra[1].layer.stage.coord = 5;
    memcpy(ram + 0xff1, &upper, sizeof upper);
    unsigned center = 4*ND2_GPU_PITCH + 4;
    d->gpu[center] = 0;
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0x7e0);
    call.vertex.binding.layers = 5;
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0xf800);
    call.vertex.binding.layers = 7;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.vertex.binding.layers = 4;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.vertex.binding.layers = 6;
    upper.maps[1] = 0;
    memcpy(ram + 0xff1, &upper, sizeof upper);
    assert(pixel_issue(d, &call) == ND2_INVALID && d->gpu[center] == 0xf800);
    puts("RS-GPU ps_1_4: t5, sampler 4, replacement depth and cross-page program OK");
    // Layer counts and coordinate sets are independent. Project the
    // last pair through a two-component divide in an unaligned packet.
    upper.maps[1] = 0x5f01;
    RS8Cascade8 eight = {.pair={upper,upper}};
    eight.pair[1].extra[0].layer.stage.coord = 6;
    eight.pair[1].extra[1].layer.stage.coord = 7;
    q->op = RS8_CASCADE8;
    call.vertex.binding.layers = 8;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    // FVF_TEX6 supplies neither of the two highest stages. The fixed
    // cascade samples the first texel for both, unlike a shader input.
    d->gpu[center] = 0;
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0xf800);
    eight.pair[1].extra[1].layer.stage.coord = 8;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    eight.pair[1].extra[1].layer.stage.coord = 7;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    float extended[4][20] = {0};
    q->stride = sizeof *extended;
    q->bytes = sizeof extended;
    q->fvf = 0x804;
    for (unsigned i = 0; i < 4; ++i) {
        memcpy(extended[i], vertices[i], sizeof vertices[i]);
        extended[i][16] = .75f;
        extended[i][17] = 1.f;
        extended[i][18] = .25f;
        extended[i][19] = .375f;
    }
    memcpy(ram + 0x1c01, extended, sizeof extended);
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0xf800);
    call.vertex.binding.layers = 7;
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0x7e0);
    call.vertex.binding.layers = 9;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.vertex.binding.layers = 6;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.vertex.binding.layers = 8;
    call.pixel.cubes = RS8_PS_RANGE_255;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.pixel.cubes = RS8_PS_PROJECTED;
    eight.pair[1].extra[1].transform = 0x102;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    d->gpu[center] = 0;
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[center] == 0x7e0);
    eight.pair[1].extra[1].transform = 0x101;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    eight.pair[1].extra[1].transform = 0;
    eight.pair[1].maps[1] = 0x5ffe;
    memcpy(ram + 0xff1, &eight, sizeof eight);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.vertex.binding.layers = 7;
    assert(pixel_issue(d, &call) == ND2_OK);
    puts("RS-GPU: fixed stages 6 and 7, coordinate sets and projection OK");
}

static void pixel_draw(ND2 *d, V2Card *pair, unsigned cards)
{
    ps_math();
    Machine *m = d->context;
    RS8PSDraw call = {.pixel = {.program = 0x52ff, .maps = {0x4f1b}, .cubes = 1}};
    RS8Model *model = &call.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){
        .size = sizeof *q, .version = RS8_VERSION, .cards = cards, .op = RS8_PS_PROBE,
        .width = 8, .height = 8, .vertices = 0x4001, .bytes = 112, .stride = 28, .fvf = 0x10104,
        .primitive = RS8_STRIP, .count = 2,
        .style = {.cull = 3, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8,
                  .stage = {.u=3, .v=3, .min=1, .mag=1, .mip=1}}
    };
    float vertices[4][7] = {{1,1,.75f,1}, {7,1,.75f,1}, {1,7,.75f,1}, {7,7,.75f,1}};
    BYTE *ram = (BYTE *)m->pages;
    assert(pixel_issue(d, &call) == ND2_OK);
    q->op = RS8_PS_DRAW;
    const uint16_t colors[6] = {0xf800, 0x7e0, 0x1f, 0xffe0, 0x7ff, 0xf81f};
    RS8Cube cube;
    for (unsigned i = 0; i < 6; ++i) {
        unsigned base = XPDM_HEAP + 4*i;
        cube.face[i] = (RS8Image){.width=1,.height=1,.format=RS8_565,.levels=1,
                                  .pitch = {4},.offset = {base}};
        memcpy((BYTE *)d->pixels + base, colors + i, 2);
    }
    RS8PSCode code = {.size=5, .code = {66,0xb00f0000,1,0x800f0000,0xb0e40000}};
    memcpy(ram + 0x12ff, &code, sizeof code);
    // The same sampler must pass through as UNORM in a cascade and
    // deliver byte magnitudes for a program. Only PS 1.x may opt in to
    // the wider legacy ALU range. Do not accept raw dispatch codes.
    for (unsigned f = RS8_RGBG; f <= RS8_GRGB; ++f) {
        RS8PSDraw rgb = call;
        RS8Image im = cube.face[0];
        RS8PS20State s = {0};
        im.format = f;
        memcpy(ram + 0xf1b, &im, sizeof im);
        rgb.pixel.cubes = RS8_PS_RANGE_255;
        assert(rs8_ps_open(d, &rgb, &s, RS8_PS_DRAW));
        assert(s.base.cubes == RS8_PS_RANGE_255 && s.base.map[0].face[0].format == rs8_program_format(f));
        rgb.vertex.triple.env.dual.model.packet.style.stage.color = 2;
        rgb.vertex.triple.env.dual.model.packet.style.stage.color1 = 2;
        rgb.vertex.binding.layers = 1;
        assert(!rs8_ps_open(d, &rgb, &s, RS8_PS_CASCADE));
        rgb.pixel.cubes = 0;
        memset(&s, 0, sizeof s);
        assert(rs8_ps_open(d, &rgb, &s, RS8_PS_CASCADE));
        assert(!s.base.cubes && s.base.map[0].face[0].format == f);
        im.format = rs8_program_format(f);
        memcpy(ram + 0xf1b, &im, sizeof im);
        assert(!rs8_ps_open(d, &rgb, &s, RS8_PS_DRAW));
    }
    // A valid volume accepts all packed 1x-16x min filters. Keep
    // malformed descriptors out of both the CPU and Metal samplers.
    RS8Volume volume = {.image=cube.face[0], .depth=4, .address_w=3};
    memcpy(ram + 0xf1b, &volume, sizeof volume);
    ND2 request = *d;
    request.state.address = call.pixel.maps[0];
    RS8PSMap map = {.stage=q->style.stage};
    for (unsigned i = 3; i <= RS8_MIN_LIMIT; ++i) {
        map.stage.min = i;
        assert(rs8_program_map(&request,&map,1,true) && map.depth == 4);
    }
    map.stage.min = RS8_MIN_LIMIT + 1;
    assert(!rs8_program_map(&request,&map,1,true));
    map.stage.min = RS8_MIN_LIMIT;
    assert(!rs8_program_map(&request,&map,6,true));
    volume.address_w = 6;
    memcpy(ram + 0xf1b, &volume, sizeof volume);
    assert(!rs8_program_map(&request,&map,1,true));
    memcpy(ram + 0xf1b, &cube, sizeof cube);
    for (unsigned face = 0; face < 6; ++face) {
        for (unsigned k = 0; k < 4; ++k) for (unsigned j = 0; j < 3; ++j)
            vertices[k][4 + j] = j == face/2 ? (face & 1 ? -1.f : 1.f) : 0;
        memcpy(ram + 1, vertices, sizeof vertices);
        assert(pixel_issue(d, &call) == ND2_OK);
        for (unsigned i = 0; i < cards; ++i) {
            V2Surface s;
            assert(v2_surface(pair + i, &s));
            for (unsigned y = i; y < 8; y += cards) for (unsigned x = 1; x < 7; ++x) {
                if (!y || y == 7) continue;
                assert(pair[i].frame[v2_index(&s, pair[i].front ^ 1, x, y)] == colors[face]);
                assert(pair[i].frame[v2_index(&s, 2, x, y)] == 49151);
            }
        }
    }
    // A 3x3 face has a distinct centre texel. Keep the last face
    // selected and verify the whole descriptor before drawing anything.
    RS8Cube odd;
    for (unsigned i = 0; i < 6; ++i) {
        unsigned base = XPDM_HEAP + 1024 + 32*i;
        odd.face[i] = (RS8Image){3,3,RS8_565,1,.pitch={8},.offset={base}};
        memset((BYTE *)d->pixels + base, 0, 24);
        memcpy((BYTE *)d->pixels + base + 10, colors + 5-i, 2);
    }
    memcpy(ram + 0xf1b, &odd, sizeof odd);
    assert(pixel_issue(d, &call) == ND2_OK);
    V2Surface sampled;
    assert(v2_surface(pair, &sampled));
    assert(pair->frame[v2_index(&sampled, pair->front ^ 1, 3, 2)] == colors[0]);
    for (unsigned i = 0; i < 2; ++i) {
        odd.face[4].width = 2;
        odd.face[4].height = i ? 2 : 3;
        memcpy(ram + 0xf1b, &odd, sizeof odd);
        uint64_t old = pair->fragments;
        assert(pixel_issue(d, &call) == ND2_INVALID && old == pair->fragments);
    }
    memcpy(ram + 0xf1b, &cube, sizeof cube);
    assert(pixel_issue(d, &call) == ND2_OK);
    // The first corner is unique to triangle 0. Drop that triangle
    // before expansion while keeping triangle 1 and its cube sample.
    float partial[4][7];
    memcpy(partial, vertices, sizeof partial);
    partial[0][0] = NAN;
    for (unsigned k = 1; k < 4; ++k) {
        partial[k][2] = .25f;
        partial[k][4] = 1;
        partial[k][6] = 0;
    }
    memcpy(ram + 1, partial, sizeof partial);
    assert(pixel_issue(d, &call) == ND2_OK);
    V2Surface view;
    assert(v2_surface(pair, &view));
    assert(pair->frame[v2_index(&view, pair->front ^ 1, 2, 2)] == colors[5]);
    assert(pair->frame[v2_index(&view, pair->front ^ 1, 6, 6)] == colors[0]);
    partial[1][1] = NAN;
    memcpy(ram + 1, partial, sizeof partial);
    uint64_t before = pair->fragments;
    assert(pixel_issue(d, &call) == ND2_OK && pair->fragments == before);
    partial[3][2] = INFINITY;
    memcpy(ram + 1, partial, sizeof partial);
    assert(pixel_issue(d, &call) == ND2_INVALID && pair->fragments == before);
    memcpy(ram + 1, vertices, sizeof vertices);
    q->op = RS8_PS_CASCADE;
    q->style.stage.color = 2;
    q->style.stage.color1 = 2;
    call.vertex.binding.layers = 1;
    assert(pixel_issue(d, &call) == ND2_OK);
    call.pixel.cubes |= RS8_PS_PROJECTED;
    for (unsigned count = 0; count < 8; ++count) {
        model->tl.transform = 0x100 | count;
        before = pair->fragments;
        unsigned expected = count >= 2 && count <= 4 ? ND2_OK : ND2_INVALID;
        assert(pixel_issue(d, &call) == expected);
        if (expected == ND2_INVALID) assert(before == pair->fragments);
    }
    // Ignore unused transform state, including other units' selectors.
    call.vertex.triple.third.transform = 0x1ff;
    model->tl.transform = 0;
    assert(pixel_issue(d, &call) == ND2_OK);
    call.pixel.cubes = 1;
    before = pair->fragments;
    call.vertex.binding.layers = 5;
    assert(pixel_issue(d, &call) == ND2_INVALID && before == pair->fragments);
    call.vertex.binding.layers = 1;
    q->op = RS8_PS_DRAW;
    cube.face[5].offset[0] = XPDM_BYTES;
    memcpy(ram + 0xf1b, &cube, sizeof cube);
    assert(pixel_issue(d, &call) == ND2_INVALID && before == pair->fragments);
    call.pixel.cubes = 0;
    q->stride = 24;
    q->bytes = 96;
    assert(pixel_issue(d, &call) == ND2_INVALID && before == pair->fragments);
    q->stride = 28;
    q->bytes = 112;
    vertices[3][5] = INFINITY;
    memcpy(ram + 1, vertices, sizeof vertices);
    assert(pixel_issue(d, &call) == ND2_INVALID && before == pair->fragments);
    puts("RS3D ps_1_1 to ps_1_3: dependent reads, cube faces, co-issue, depth and clipping limits OK");
}
