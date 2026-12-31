// DX8 vertex programs. The expected values below are independent of the
// command parser. No assembler, Windows files or device driver required.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void vs_math(void)
{
    enum { pos = 0xc00f0000, color = 0xd00f0000, v = 0x90e40000, c = 0xa0e40000 };
    RS8VSCode fn = {.input = {4}, .size = 7, .code = {1, pos, v}};
    RS8VS vs = {0};
    RS8Clip out;
    const float p[4] = {.25f, -.5f, .75f, 1};
    const uint8_t *src = (const uint8_t *)p;
    vs.c[0] = (RS8Vec){2, 1, 1, .5f};
    vs.c[1] = (RS8Vec){1, 2, 3, 4};
    vs.c[2] = (RS8Vec){1, 1, 0, 0};
    vs.c[3] = (RS8Vec){0, 0, 1, 1};
    // Route the arithmetic result through oT0 rather than a color output
    // to keep signed values observable without clamping.
    static const struct { unsigned op; float x, y; } cases[] = {
        {1,.25f,-.5f}, {2,2.25f,.5f}, {3,-1.75f,-1.5f}, {4,1.5f,1.5f},
        {5,.5f,-.5f}, {6,1,1}, {7,1,1}, {8,.75f,.75f}, {9,1.25f,1.25f},
        {10,.25f,-.5f}, {11,2,1}, {12,1,1}, {13,0,0}, {14,2,2}, {15,0,0},
        {16,1,.25f}, {17,1,-.5f}, {19,.25f,.5f}, {20,1.25f,5.5f}, {21,1.25f,5.5f},
        {22,.75f,1.5f}, {23,.75f,1.5f}, {24,.75f,1.5f}, {78,2,0}, {79,0,1}
    };
    for (unsigned k = 0; k < sizeof cases / sizeof *cases; ++k) {
        unsigned op = cases[k].op;
        fn.code[3] = op;
        fn.code[4] = 0xe00f0000;
        fn.code[5] = v;
        fn.code[6] = c;
        fn.code[7] = c + 1;
        fn.size = 5 + rs8_vs_sources(op);
        assert(rs8_vs_compile(&vs, &fn, sizeof p) && rs8_vs_run(&vs, src, &out, false));
        assert(out.uv.x == cases[k].x && out.uv.y == cases[k].y);
        assert(!out.outside && out.p.z == .75f);
        --fn.size;
        assert(!rs8_vs_compile(&vs, &fn, sizeof p));
    }
    // Address rounding, signed relative reads, swizzle, source negation,
    // partial destination masks, color saturation and a separate fog output.
    fn = (RS8VSCode){.input = {4}, .size = 18, .code = {
        1, pos, v, 1, 0xb0010000, 0xa0000001, 1, color, c | 0x2000,
        1, 0xd0060000, 0x91550000, 1, 0xc0010001, 0x90aa0000,
        1, 0xe00f0002, 0xa01b2000
    }};
    vs.c[1].x = 2.6f;
    assert(rs8_vs_compile(&vs, &fn, sizeof p) && rs8_vs_run(&vs, src, &out, true));
    assert(out.diffuse.x == 0 && out.diffuse.y == .5f && out.diffuse.z == .5f &&
           out.diffuse.w == 1 && out.secondary.w == .75f && out.uv2.x == 1 && out.uv2.y == 1);
    vs.c[1].x = -1.f;
    assert(rs8_vs_run(&vs, src, &out, true) && !out.diffuse.w && !out.uv2.y);
    vs.c[1].x = INFINITY;
    assert(rs8_vs_run(&vs, src, &out, true) && !out.diffuse.w);
    assert(!rs8_vs_compile(&vs, &fn, 15));
    fn.code[2] = v | 0x2000;
    assert(!rs8_vs_compile(&vs, &fn, 16));
    fn = (RS8VSCode){.input = {3}, .size = 4, .code = {20, pos, v, c + 93}};
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.code[3] = c + 92;
    assert(rs8_vs_compile(&vs, &fn, 12));
    fn.code[2] = v + 16;
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.code[2] = v;
    fn.code[1] = 0x800f000c;
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.code[1] = pos;
    fn.input[0] = 0xffff0003;
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.input[0] = 3;
    fn.size = RS8_VS_WORDS + 1;
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.size = 0;
    for (unsigned i = 0; i < RS8_VS_SLOTS + 1; ++i) {
        fn.code[fn.size++] = 1;
        fn.code[fn.size++] = pos;
        fn.code[fn.size++] = v;
    }
    assert(!rs8_vs_compile(&vs, &fn, 12));
    fn.size -= 3;
    assert(rs8_vs_compile(&vs, &fn, 12));
    uint8_t raw[9] = {0, 0, 255, 0, 128, 1, 0, 2, 0};
    assert(rs8_vs_element(raw + 1, 4).y == 1 && rs8_vs_element(raw + 1, 5).w == 128);
    // Unlike a fixed-function matrix index, a shader D3DCOLOR
    // input exchanges red and blue and normalizes the components.
    const uint8_t packed[] = {0,255,2,0,255};
    RS8Vec rgba = rs8_vs_element(packed + 1, 4), bytes = rs8_vs_element(packed + 1, 5);
    assert(rgba.x == 0 && rgba.z == 1 && bytes.x == 255 && bytes.z == 0);
    assert(rs8_vs_element(raw + 1, 6).x == -256 && rs8_vs_element(raw + 1, 6).w == 1);
    assert(rs8_vs_element(raw + 1, 7).y == -32768 && rs8_vs_element(raw + 1, 7).w == 2);
}

static unsigned vs_issue(ND2 *d, RS8VSDraw *m)
{
    Machine *machine = d->context;
    memcpy((BYTE *)machine->pages + 193, m, sizeof(*m));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000 + 193);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static void vs_draw(ND2 *d, V2Card *pair, unsigned cards)
{
    vs_math();
    RS8VSDraw call = {.binding = {1, 0x4dff, 0x58ff}};
    RS8Model *model = &call.triple.env.dual.model;
    model->packet = (RS8Packet){
        .size = sizeof(RS8Packet), .version = RS8_VERSION, .cards = cards, .op = RS8_VS_PROBE,
        .width = 8, .height = 8, .vertices = 0x4001, .bytes = 48, .stride = 12,
        .primitive = RS8_STRIP, .count = 2,
        .style = {.cull = 3, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8}
    };
    model->tl = (RS8Transform){.x = 1, .y = 1, .width = 6, .height = 6, .far_z = 0x3f800000};
    // Raw program and declaration are re-read across two ordinary pages.
    const float quad[4][3] = {{-2,2,.25f},{2,2,.25f},{-2,-2,.25f},{2,-2,.25f}};
    RS8VSCode code = {.input = {3}, .size = 7, .code = {
        20, 0xc00f0000, 0x90e40000, 0xa0e40000, 1, 0xd00f0000, 0xa0e40004
    }};
    RS8VSConstants ct = {0};
    for (unsigned i = 0; i < 4; ++i) ct.bits[i][i] = 0x3f800000;
    ct.bits[4][1] = ct.bits[4][3] = 0x3f800000;
    Machine *m = d->context;
    BYTE *ram = (BYTE *)m->pages;
    assert(193 + sizeof call <= 0xdff && 0xdff + sizeof code <= 0x18ff &&
           0x18ff + sizeof ct <= sizeof m->pages);
    memcpy(ram + 1, quad, sizeof quad);
    memcpy(ram + 0xdff, &code, sizeof code);
    memcpy(ram + 0x18ff, &ct, sizeof ct);
    assert(vs_issue(d, &call) == ND2_OK);
    model->packet.op = RS8_VS_DRAW;
    m->deny = 1;
    assert(vs_issue(d, &call) == ND2_INVALID);
    m->deny = 0;
    call.binding.layers = 4;
    assert(vs_issue(d, &call) == ND2_INVALID);
    call.binding.layers = 1;
    call.binding.constants = UINT32_MAX - 200;
    assert(vs_issue(d, &call) == ND2_INVALID);
    call.binding.constants = 0x58ff;
    assert(vs_issue(d, &call) == ND2_OK);
    for (unsigned i = 0; i < cards; ++i) {
        V2Surface s;
        assert(v2_surface(pair + i, &s));
        for (unsigned y = i; y < 8; y += cards) for (unsigned x = 1; x < 7; ++x) {
            if (!y || y == 7) continue;
            assert(pair[i].frame[v2_index(&s, pair[i].front ^ 1, x, y)] == 0x07e0);
            assert(pair[i].frame[v2_index(&s, 2, x, y)] == 16384);
        }
    }
    // Keep the triangle following a non-finite position. An out-of-
    // range index must still fail, even on the invisible triangle.
    const float list[6][3] = {{NAN,0,.5f},{0,1,.5f},{1,0,.5f},
                               {-.5f,.5f,.5f},{.5f,.5f,.5f},{-.5f,-.5f,.5f}};
    memcpy(ram + 1, list, sizeof list);
    RS8Packet draw = model->packet;
    draw.primitive = RS8_SINGLE;
    draw.style.cull = 1;
    draw.bytes = sizeof list;
    RS8Vertex *shown = rs8_vs_vertices(d, &draw, &call, NULL, NULL);
    assert(shown && draw.count == 1 && shown[0].z == .5f);
    free(shown);
    draw.count = 2;
    draw.index_stride = 6;
    draw.indices = 0x4080;
    const unsigned short bad[6] = {0,1,6,3,4,5};
    memcpy(ram + 128, bad, sizeof bad);
    assert(!rs8_vs_vertices(d, &draw, &call, NULL, NULL));
    code.code[0] = 0x90000000;
    memcpy(ram + 0xdff, &code, sizeof code);
    assert(vs_issue(d, &call) == ND2_INVALID);
    puts("RS3D vs_1_1: arithmetic, unaligned declarations, clipped strips, color and depth OK");
}
