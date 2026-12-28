// PS 2.a accepts four-component comparisons, derivative instructions
// and explicit gradients. Keep expected results independent of Metal.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math2a(void)
{
    enum { R = 0x80e40000u, T = 0x800f0000u, C = 0xa0e40000u, OUT = 0x800f0800u,
           P = 0xb00f1000u, Q = 0xb0e41000u, U = 0xb0e40000u, M = 0x02000001 };
    RS8PS20Info info;
    RS8PS20State s = {.base.model20 = 1};
    RS8PSFace face = {0};
    RS8Color zero = {0}, got, w = {1,0,0,0};
    float depth = -1.f;
    s.constants[0] = (RS8Color){.25f,.5f,.75f,1};
    s.constants[1] = (RS8Color){.5f,.5f,.5f,1};
    s.constants[2] = (RS8Color){1,1,1,1};
    for (unsigned op = 1; op <= 6; ++op) {
        const unsigned expected[] = {0,4,10,14,1,5,11};
        for (unsigned mask = 1; mask < 16; ++mask) {
            for (unsigned sw = 0; sw < 5; ++sw) {
                for (unsigned inv = 0; inv < 2; ++inv) {
                    unsigned src = sw == 4 ? Q : 0xb0001000u | (sw * 85 << 16);
                    if (inv) src |= 0x0d000000u;
                    unsigned code[] = {
                        0x0300005e | (op << 16), 0xb0001000u | (mask << 16), C, C+1,
                        M,T+31,C+3, 0x13000001,T+31,src,C+2, M,OUT,R+31
                    };
                    assert(!rs8_ps20_stream(&info, s.inst, code, 14, 1));
                    assert(rs8_ps20_stream(&info, s.inst, code, 14, 2));
                    assert(info.count == 4 && info.slots == 5 && !info.dependent);
                    s.base.program.count = info.count;
                    got = zero;
                    assert(rs8_ps20_fragment(NULL, &s, &face, w, &got, zero, 0, zero, &depth, (RS8PS20Steps){0}));
                    for (unsigned c = 0; c < 4; ++c)
                        assert(got[c] == (((expected[op] & mask) >> (sw == 4 ? c : sw) & 1) ^ inv));
                }
            }
        }
    }
    unsigned bad[] = {0x0301005e,P,C,C+1,0x13000001,T,Q,C+2,M,OUT,R};
    for (unsigned i = 0; i < 8; ++i) {
        unsigned test[11];
        memcpy(test, bad, sizeof test);
        if (i == 0) test[0] = 0x0300005e;
        if (i == 1) test[0] = 0x0307005e;
        if (i == 2) test[1] = P+1;
        if (i == 3) test[1] = T;
        if (i == 4) test[4] = 0x12000001;
        if (i == 5) test[6] = Q+1;
        if (i == 6) test[6] = 0xb00f1000u;
        if (i == 7) test[6] = 0xb1e41000u;
        assert(!rs8_ps20_stream(&info, s.inst, test, 11, 2));
    }

    // f(x,y) = x*y. The mixed finite difference is positive and
    // independent of parity. Both instructions overwrite their input.
    unsigned nested[] = {0x0200001f,0x80000000u,0xb00f0000u,
                         0x03000005,T,0xb0000000u,0xb0550000u,
                         0x0200005b,T,R,0x0200005c,T,R,M,OUT,R};
    assert(!rs8_ps20_stream(&info, s.inst, nested, 16, 1));
    assert(rs8_ps20_stream(&info, s.inst, nested, 16, 2) && info.slots == 6);
    assert(info.dependent == RS8_PS2A_QUAD);
    s.helpers = info.dependent;
    s.base.program.count = info.count;
    for (unsigned phase = 0; phase < 4; ++phase) {
        float du = phase & 1 ? -.25f : .25f, dv = phase & 2 ? -.125f : .125f;
        RS8Color step = {du,0,0,dv};
        face.v[0].t[0] = (RS8Color){.5f,.25f,0,1};
        face.v[1].t[0] = (RS8Color){1.5f,.25f,0,1};
        face.v[2].t[0] = (RS8Color){.5f,1.25f,0,1};
        RS8PS20Steps colors = {.phase=phase, .corner={du,dv}};
        got = zero;
        assert(rs8_ps20_fragment(NULL, &s, &face, w, &got, zero, 0, step, &depth, colors));
        for (unsigned c = 0; c < 4; ++c) assert(got[c] == 1.f/32);
    }
    RS8UV d = rs8_quad_corner(0,0,w,(RS8Color){1,.5f,.25f,0},4,0,0,4,1.f/16);
    assert(fabsf(d.x - 2.f/11) < 1.e-6f && fabsf(d.y - 1.f/11) < 1.e-6f);
    puts("RS-GPU ps_2_a: 900 masked compares, aliasing, signed quad and nested derivatives OK");

    // At a constant coordinate, only the supplied gradients can pick
    // the green and blue levels. A Z-only gradient matters on a volume.
    // The sampler swizzle exchanges red and blue after the read.
    unsigned fetch[] = {
        0x0200001f,0x80000000u,0xb00f0000u, 0x0200001f,0x90000000u,0xa00f080fu,
        M,T+31,U, 0x0500005d,T+31,R+31,0xa0c6080fu,C+5,C+6, M,OUT,R+31
    };
    assert(!rs8_ps20_stream(&info, NULL, fetch, 18, 1));
    assert(rs8_ps20_stream(&info, s.inst, fetch, 18, 2));
    assert(info.slots == 5 && info.samples == 0x8000 && !info.dependent);
    assert(s.inst[1].src[2] == (0xe40000u | (RS8_PS20_C + 6)));
    s.helpers = info.dependent;
    s.base.program.count = info.count;
    RS8PSMap *map = rs8_ps_mutable(&s.base, 15);
    map->face[0] = (RS8Image){.width=4, .height=4, .levels=3, .format=RS8_565,
                              .offset={0,128,144}, .pitch={8,4,2}};
    map->stage = (RS8Stage){.min=1, .mag=1, .mip=2, .u=3, .v=3};
    map->address_w = 3;
    uint16_t ram[74];
    for (unsigned i = 0; i < 74; ++i) ram[i] = i < 64 ? 0xf800 : i < 72 ? 0x07e0 : 0x001f;
    for (unsigned axis = 0; axis < 3; ++axis) {
        map->depth = axis == 2 ? 4 : 0;
        for (unsigned level = 0; level < 3; ++level) {
            s.constants[5] = s.constants[6] = zero;
            s.constants[axis == 0 ? 5 : 6][axis] = level * -.5f;
            got = zero;
            assert(rs8_ps20_fragment((BYTE *)ram, &s, &face, w, &got, zero, 0, zero, &depth, (RS8PS20Steps){0}));
            for (unsigned i = 0; i < 3; ++i) assert(got[i] == (i == 2-level));
        }
    }
    for (unsigned side = 0; side < 6; ++side) {
        RS8Color t = {.25f,.125f,-.25f,0};
        t[side / 2] = side & 1 ? -2.f : 2.f;
        RS8UV uv;
        assert(rs8_ps_cube(t, &uv) == side);
        RS8UV radial = rs8_ps20_cube_step(side, t, uv, t * -.25f);
        assert(!radial.x && !radial.y);
        RS8Color step = zero;
        step[side < 2 ? 2 : 0] = 1;
        RS8UV g = rs8_ps20_cube_step(side, t, uv, step);
        assert(g.x == (!side || side == 5 ? -.25f : .25f) && g.y == 0.f);
    }
    for (unsigned i = 0; i < 5; ++i) {
        unsigned test[18];
        memcpy(test, fetch, sizeof test);
        if (i == 0) test[9] = 0x0400005d;
        if (i == 1) test[10] = OUT;
        if (i == 2) test[12] = 0xa0e40810u;
        if (i == 3) test[13] = C+32;
        if (i == 4) test[14] = R+32;
        assert(!rs8_ps20_stream(&info, NULL, test, 18, 2));
    }
    puts("RS-GPU ps_2_a: explicit XY and volume gradients, sampler swizzle and six cube faces OK");
}
