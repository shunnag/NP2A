// Shader Model 1 register files, pairing and dependent reads, plus
// an end-to-end cubemap lookup through the guest-address interface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math(void)
{
    // Compare to the double-precision definition across all mip
    // transitions and every binary exponent in the sampler's range.
    assert(!rs8_footprint_lod(0) && !rs8_footprint_lod(1) && rs8_footprint_lod(INFINITY) == 12);
    for (unsigned e = 0; e < 24; ++e) for (unsigned i = 0; i <= 4096; ++i) {
        float square = ldexpf(1.f + (float)i / 4096.f, (int)e);
        double exact = .5 * log2((double)square);
        assert(fabs(rs8_footprint_lod(square) - exact) < 1.e-6);
    }
    // A previous trilinear bump-map difference ended up one green
    // level apart in RGB565, with identical squared footprints.
    assert(fabs(rs8_footprint_lod(0x1.b335b2p+3f) - 1.8827835) < 1.e-7);
    // Two encodings for -1, independent signs and RGBA order.
    RS8Color normal = rs8_delta(0x007f8180u, RS8_Q8W8V8U8);
    assert(normal.x == -1 && normal.y == -1 && normal.z == 1 && !normal.w);
    normal = rs8_delta(0xff4001c0u, RS8_Q8W8V8U8);
    assert(normal.x == -64.f / 127 && normal.y == 1.f / 127 &&
           normal.z == 64.f / 127 && normal.w == -1.f / 127);
    normal = rs8_delta(0x80007fffu, RS8_V16U16);
    assert(normal.x == 1 && normal.y == -1 && !normal.z && normal.w == 1);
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
}

static unsigned pixel_issue(ND2 *d, RS8PSDraw *call)
{
    Machine *machine = d->context;
    memcpy((BYTE *)machine->pages + 193, call, sizeof *call);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + 193);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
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
    uint64_t before = pair->fragments;
    q->op = RS8_PS_CASCADE;
    q->style.stage.color = 2;
    q->style.stage.color1 = 2;
    call.vertex.binding.layers = 1;
    assert(pixel_issue(d, &call) == ND2_OK);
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
    puts("RS3D ps_1_1: dependent reads, cube faces, modifiers, co-issue and clipping limits OK");
}
