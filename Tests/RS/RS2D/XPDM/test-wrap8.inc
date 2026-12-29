// Per-primitive texture wrapping, independent of the sampler address mode.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void model_wrap(RS8Model m)
{
    // The second triangle references two corners from the first. Both
    // need +1 on the first triangle and their original U on the second.
    Machine mem = {0};
    ND2 d = {.page = fetch_page, .context = &mem};
    const uint16_t ix[] = {0,1,2, 1,3,2};
    float xyz[][5] = {{-.75f, .75f,.5f,.9375f,.9375f}, {.75f, .75f,.5f,.1875f,.1875f},
                      {-.75f,-.75f,.5f,.1875f,.1875f}, {.75f,-.75f,.5f,.3125f,.3125f}};
    m.tl.lighting = 0;
    m.packet.fvf = 0x102;
    m.packet.image.levels = 1;
    m.packet.style.cull = 1;
    m.packet.primitive = RS8_SINGLE;
    m.packet.stride = sizeof xyz[0];
    for (unsigned clip = 0; clip < 2; ++clip) {
        xyz[0][0] = clip ? -2.f : -.75f;
        float explicit_uv[6][5];
        for (unsigned i = 0; i < 6; ++i) {
            memcpy(explicit_uv[i], xyz[ix[i]], sizeof xyz[0]);
            if (i == 1 || i == 2) explicit_uv[i][3] += 1.f;
        }
        memcpy(mem.pages[0]+1, xyz, sizeof xyz);
        memcpy(mem.pages[0]+201, ix, sizeof ix);
        memcpy(mem.pages[0]+301, explicit_uv, sizeof explicit_uv);
        RS8Packet a = m.packet, b = m.packet;
        a.bytes = sizeof xyz;
        a.index_stride = 6;
        a.indices = 0x4000 + 201;
        rs8_set_wrap(&a.style.stage, 1);
        b.bytes = sizeof explicit_uv;
        b.vertices = 0x4000 + 301;
        RS8Vertex *wrapped = rs8_model_vertices(&d, &a, &m.tl, NULL, NULL, NULL);
        RS8Vertex *expected = rs8_model_vertices(&d, &b, &m.tl, NULL, NULL, NULL);
        assert(wrapped && expected && a.count == 2 + clip && b.count == a.count);
        assert(!memcmp(wrapped, expected, 3*a.count*sizeof *wrapped));
        assert(wrapped[3*a.count-1].u == .1875f);
        free(wrapped);
        free(expected);
    }
}

static void check_wrap(void)
{
    static const float values[][6] = {
        {.25f,.75f,.25f, .25f,.75f,.25f},   // half a turn
        {.25f,.50f,.875f, .25f,.50f,.875f}, // equal gaps
        {0,1,0, 1,1,1},
        {-.25f,.125f,.9375f, -.25f,.125f,.9375f},
        {.125f,.5f,.9375f, 1.125f,1.5f,.9375f},
        {.0625f,.75f,.875f, 1.0625f,.75f,.875f}
    };
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        const float *v = values[i];
        for (unsigned j = 0; j < 3; ++j)
            for (unsigned k = 1; k < 3; ++k) {
                unsigned a = (j+k)%3, b = (j+2*k)%3;
                RS8Color t = rs8_unwrap(v[j],v[a],v[b]);
                assert(t.x == v[3+j] && t.y == v[3+a] && t.z == v[3+b]);
            }
    }
    RS8Vertex s[3] = {{.u=.25f,.v=.25f,.u1=.25f,.v1=.25f,.u2=.25f,.v2=.25f},
                      {.u=1,.v=1,.u1=1,.v1=1,.u2=1,.v2=1}};
    s[2] = s[1];
    rs8_wrap_screen(0x321, s);
    assert(s[0].u == 1.25f && s[0].v == .25f && s[0].u1 == .25f && s[0].v1 == 1.25f);
    assert(s[0].u2 == 1.25f && s[0].v2 == 1.25f);
    RS8Packet q = {0};
    RS8Layer b = {0}, c = {0};
    rs8_set_wrap(&q.style.stage, 12);
    rs8_set_wrap(&b.stage, 12);
    rs8_set_wrap(&c.stage, 12);
    assert(!rs8_wrap_layers(&q, &b, &c));
    rs8_set_wrap(&q.style.stage, 13);
    rs8_set_wrap(&b.stage, 14);
    rs8_set_wrap(&c.stage, 15);
    assert(rs8_wrap_layers(&q, &b, &c) == 0x321);
    assert(rs8_wrap_layers(&q, NULL, NULL) == 1);
    RS8PS20State ps = {0};
    ps.base.model20 = 1;
    rs8_set_wrap(&rs8_ps_mutable(&ps.base, 7)->stage, 12);
    assert(rs8_wrap_inputs(&ps.base) == 0xc0000000u);
    // SM2 still reads only t0..t7. For SM3, exercise bit 63 and
    // disjoint semantics in one register, with unrelated samplers.
    rs8_set_wrap(&rs8_ps_mutable(&ps.base, 8)->stage, 1);
    rs8_set_wrap(&rs8_ps_mutable(&ps.base, 15)->stage, 12);
    assert(rs8_wrap_inputs(&ps.base) == 0xc0000000u);
    ps.base.model20 = 2;
    ps.input.semantic[9][3] = RS8_SEM_TEX + 7*16;
    ps.input.semantic[9][2] = RS8_SEM_COLOR;
    uint64_t mask = rs8_wrap_inputs(&ps.base);
    assert(mask == UINT64_C(1) << 39);
    ps.input.semantic[9][3] = RS8_SEM_TEX + 15*16;
    ps.input.semantic[9][0] = RS8_SEM_TEX + 8*16;
    ps.input.semantic[9][2] = RS8_SEM_COLOR + 15*16;
    mask = rs8_wrap_inputs(&ps.base);
    assert(mask == UINT64_C(9) << 36);
    RS8PSUV line[2] = {0};
    line[0].t[9] = (RS8Color).125f;
    line[1].t[9] = (RS8Color).875f;
    rs8_wrap_attributes(mask, line, 2);
    assert(line[0].t[9].x == 1.125f && line[0].t[9].y == .125f);
    assert(line[0].t[9].w == 1.125f && line[0].t[9].z == .125f && line[1].t[9].w == .875f);
}
