// Model 2.0 tests independent of the DP2 parser, including unaligned
// program / constant reads and the full 256-slot instruction limit.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void vs20_math(void)
{
    enum { pos=0xc00f0000u, uv=0xe00f0000u, v=0x90e40000u, c=0xa0e40000u };
    static const struct { unsigned op; float x, y, z, w; } tests[] = {
        {1,-3,4,0,2}, {2,-1,5,1,2}, {3,-5,3,-1,2}, {4,-5,5,1,1},
        {5,-6,4,0,0}, {6,-1.f/3,-1.f/3,-1.f/3,-1.f/3},
        {7,.577350269f,.577350269f,.577350269f,.577350269f},
        {8,-2,-2,-2,-2}, {9,-2,-2,-2,-2}, {10,-3,1,0,0}, {11,2,4,1,2},
        {12,1,0,1,0}, {13,0,1,0,1}, {14,.125f,.125f,.125f,.125f},
        {15,1.5849625f,1.5849625f,1.5849625f,1.5849625f},
        {16,1,0,0,1}, {17,1,4,0,0}, {18,-2,1,1,-1}, {19,0,0,0,0},
        {32,9,9,9,9}, {33,4,3,-11,0}, {34,-1,1,0,1}, {35,3,4,0,2},
        {36,-.6f,.8f,0,.4f}, {37,-.9899925f,-.1411200f,0,0},
        {78,.125f,.125f,.125f,.125f}, {79,1.5849625f,1.5849625f,1.5849625f,1.5849625f}
    };
    RS8VS20 s = {0};
    s.c[0] = (RS8Vec){2,1,1,0};
    s.c[1] = (RS8Vec)1;
    for (unsigned k = 0; k < sizeof tests / sizeof *tests; ++k) {
        unsigned op = tests[k].op, count = rs8_vs20_sources(op);
        unsigned words[] = {0x02000001,pos,v, op | ((count+1)<<24),uv,v,c,c+1};
        if (op == 6 || op == 7 || op == 14 || op == 15 || op == 32 || op == 37 ||
            op == 78 || op == 79) words[5] = 0x90000000u;
        if (op == 32) words[6] = 0xa0000000u;
        assert(rs8_vs20_decode(&s.program, words, count+5, 1));
        RS8Vec reg[RS8_VS_ADDR] = {0};
        reg[RS8_VS_V] = (RS8Vec){-3,4,0,2};
        assert(rs8_vs20_run(&s, reg));
        RS8Vec got = reg[RS8_VS_UV];
        assert(fabsf(got.x-tests[k].x) < 1.e-6f && fabsf(got.y-tests[k].y) < 1.e-6f &&
               fabsf(got.z-tests[k].z) < 1.e-6f && fabsf(got.w-tests[k].w) < 1.e-6f);
        assert(!rs8_vs20_decode(&s.program, words, count+4, 1));
        assert(!rs8_vs20_decode(&s.program, words, count+5, 0));
    }
    unsigned matrix[] = {0x03000014,pos,v,c+252};
    assert(rs8_vs20_decode(&s.program, matrix, 4, 1));
    matrix[3] = c + 253;
    assert(!rs8_vs20_decode(&s.program, matrix, 4, 1));
    matrix[3] = v + 12;
    assert(rs8_vs20_decode(&s.program, matrix, 4, 0xf001));
    assert(!rs8_vs20_decode(&s.program, matrix, 4, 0x7001)); // undeclared v15
    matrix[3] = v + 13;
    assert(!rs8_vs20_decode(&s.program, matrix, 4, ~0u));
    matrix[3] = 0x80e40009;
    assert(!rs8_vs20_decode(&s.program, matrix, 4, 1)); // r9..r12
    unsigned relative[] = {0x0200002e,0xb0010000,0x90000000,
                           0x03000001,pos,c+255+0x2000,0xb0000000};
    assert(rs8_vs20_decode(&s.program, relative, 7, 1));
    const float offsets[] = {-255.f, -254.5f, -256.f, 1.f, 1.e30f, NAN, INFINITY};
    const float expected[] = {2,1,0,0,0,0,0};
    for (unsigned j = 0; j < sizeof offsets / sizeof *offsets; ++j) {
        RS8Vec reg[RS8_VS_ADDR] = {0};
        reg[RS8_VS_V].x = offsets[j];
        assert(rs8_vs20_run(&s, reg) && reg[RS8_VS_POS].x == expected[j]);
    }
    relative[6] = 0xb0e40000; // no single a0 component
    assert(!rs8_vs20_decode(&s.program, relative, 7, 1));
    relative[6] = 0xf0e40801; // no aL1
    assert(!rs8_vs20_decode(&s.program, relative, 7, 1));
    unsigned invalid[] = {0x02000001,pos,v, 0x02000026,0xf0e40000,0xf0e40000,39};
    assert(!rs8_vs20_decode(&s.program, invalid, 7, 1));
    invalid[3] = 0x01000026; invalid[5] = 29;
    assert(!rs8_vs20_decode(&s.program, invalid, 6, 1)); // mismatched endloop
    invalid[3] = 0x01000019; invalid[4] = 0xa0e41000;
    assert(!rs8_vs20_decode(&s.program, invalid, 5, 1)); // missing label
    unsigned recursive[] = {0x02000001,pos,v, 0x01000019,0xa0e41000,28,
                            0x0100001e,0xa0e41000,0x01000019,0xa0e41000,28};
    assert(rs8_vs20_decode(&s.program, recursive, 11, 1) && !rs8_vs20_run(&s, NULL));
    unsigned many[] = {0x02000001,pos,v, 0x01000026,0xf0e40000,0x01000026,0xf0e40000,39,39};
    assert(rs8_vs20_decode(&s.program, many, 9, 1));
    s.control.integers[0][0] = 255;
    assert(!rs8_vs20_run(&s, NULL));
    s.control.integers[0][0] = 256;
    assert(!rs8_vs20_run(&s, NULL));
    s.control.integers[0][0] = 0;
    assert(rs8_vs20_run(&s, NULL));
}

// Decode the packed vertex formats through an unaligned input and
// independently check the component widths and the implicit (0,1).
static void vs_formats9(void)
{
    static const unsigned sizes[] = {4,8,12,16,4,4,4,8,4,4,8,4,8,4,4,4,8};
    RS8VS vs = {0};
    RS8VSCode code = {0};
    uint8_t raw[9], *p = raw + 1;
    for (unsigned t = 0; t < 17; ++t) {
        assert(rs8_vs_width9(t) == sizes[t]);
        if (t >= 8) assert(!rs8_vs_width(t));
        code.input[15] = 256 + t + 1;
        assert(rs8_vs_inputs(&vs, &code, sizes[t] + 1));
        assert(!rs8_vs_inputs(&vs, &code, sizes[t]));
    }
    for (unsigned t = 17; t < 256; ++t) assert(!rs8_vs_width9(t));
    for (unsigned n = 0; n < 65536; ++n) {
        uint16_t words[] = {n, 0, 65535, n};
        memcpy(p, words, sizeof words);
        RS8Vec u = rs8_vs_element(p, RS8_USHORT4N), s = rs8_vs_element(p, RS8_SHORT2N);
        assert(u.x == n / 65535.f && !u.y && u.z == 1 && u.w == u.x);
        assert(s.x == fmaxf(-1.f, (int16_t)n / 32767.f) && !s.y && !s.z && s.w == 1);
        RS8Vec h = rs8_vs_element(p, RS8_FLOAT16_2);
        unsigned exp = n >> 10 & 31;
        int frac = n & 1023;
        if (exp < 31) {
            float value = ldexpf(exp ? frac + 1024 : frac, exp ? (int)exp - 25 : -24);
            assert(h.x == (n & 32768 ? -value : value));
            assert(!!signbit(h.x) == !!(n & 32768));
        } else if (frac) assert(isnan(h.x));
        else assert(isinf(h.x) && !!signbit(h.x) == !!(n & 32768));
        assert(!h.y && !h.z && h.w == 1);
    }
    for (unsigned n = 0; n < 1024; ++n) {
        uint32_t fields = 0xc00003ffu | n << 10 | 0x200u << 20;
        memcpy(p, &fields, 4);
        RS8Vec u = rs8_vs_element(p, RS8_UDEC3), s = rs8_vs_element(p, RS8_DEC3N);
        assert(u.x == 1023 && u.y == n && u.z == 512 && u.w == 1);
        int y = n < 512 ? (int)n : (int)n - 1024;
        assert(s.x == -1/511.f && s.y == fmaxf(-1.f, y / 511.f) && s.z == -1 && s.w == 1);
    }
}

// Products just below one round to one in binary32. A contracted
// multiply-add leaves -2^-26 instead of zero after cancellation.
static void vs_rounding(void)
{
    enum { pos=0xc00f0000u, uv=0xe00f0000u, v=0x90e40000u, c=0xa0e40000u };
    const float hi = 1.f + 0x1p-13f, lo = 1.f - 0x1p-13f;
    const struct { unsigned op; RS8Vec a, b; float result; } cases[] = {
        {4, {hi, 0, 0, 1}, {lo, 0, 0, 0}, 0},
        {8, {-1, hi, 0, 1}, {1, lo, 0, 0}, 0},
        {8, {hi, -1, 0, 1}, {lo, 1, 0, 0}, 0},
        {8, {0, -1, hi, 1}, {0, 1, lo, 0}, 0},
        {9, {0, 0, -1, hi}, {0, 0, 1, lo}, 0},
        {20, {0, 0, -1, hi}, {0, 0, 1, lo}, 0},
        // D3D8 ProcessVertices (vs_1_1, software) rounds after each
        // addition. Pairwise sums and wider accumulation differ here.
        {8,  {0x1p26f, -0x1p26f, 1, 2}, {1, 1, 1, 1}, 1},
        {9,  {0x1p26f, -0x1p26f, 1, 2}, {1, 1, 1, 1}, 3},
        {20, {0x1p26f, -0x1p26f, 1, 2}, {1, 1, 1, 1}, 3},
        {8,  {0x1p26f, 1, -0x1p26f, 2}, {1, 1, 1, 1}, 0},
        {9,  {0x1p26f, 1, -0x1p26f, 2}, {1, 1, 1, 1}, 2},
        {20, {0x1p26f, 1, -0x1p26f, 2}, {1, 1, 1, 1}, 2},
        {9,  {1, 2, -0x1p26f, 0x1p26f}, {1, 1, 1, 1}, 4},
        {20, {1, 2, -0x1p26f, 0x1p26f}, {1, 1, 1, 1}, 4}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        unsigned op = cases[i].op;
        RS8VS vs = {0};
        RS8Clip clip;
        RS8VSCode fn = {.input={4}, .size=5+rs8_vs_sources(op), .code={1,pos,v, op,uv,v,c,c+1}};
        vs.c[0] = cases[i].b;
        vs.c[1] = (RS8Vec)-1.f;
        assert(rs8_vs_compile(&vs, &fn, 16));
        assert(rs8_vs_run(&vs, (const uint8_t *)&cases[i].a, &clip, false));
        assert(clip.uv.x == cases[i].result);

        RS8VS20 s = {0};
        unsigned count = rs8_vs20_sources(op);
        unsigned words[] = {0x02000001,pos,v, op | ((count+1)<<24),uv,v,c,c+1};
        s.c[0] = vs.c[0];
        s.c[1] = vs.c[1];
        assert(rs8_vs20_decode(&s.program, words, count+5, 1));
        RS8Vec r[RS8_VS_ADDR] = {0};
        r[RS8_VS_V] = cases[i].a;
        assert(rs8_vs20_run(&s, r) && r[RS8_VS_UV].x == cases[i].result);
    }
}

#include "test-program2x.inc"
#include "test-program30.inc"

// Check both the lazy reader and the immutable snapshot. Position
// crosses a page in stream 0. The second normal is repeated on stream 7.
static void tween_inputs(ND2 *d, BYTE *pages, BYTE *descriptor)
{
    RS8Packet q = {.op=RS8_MODEL | RS8_GATHER, .fvf=0x52, .vertices=0x80004007u,
                   .bytes=4*28, .stride=28};
    RS8Gather input = {.source={{0x6ff5,4*32,32}, [3]={0x7ffd,4*12,12}, [7]={0x8303,12,0}},
                       .field={{0,0,12},{0,16,12},{0,12,4},{3,0,12},{7,0,12}}};
    for (unsigned k = 0; k < 4; ++k) {
        float a[] = {4.f*k, -8.f, 4.f}, n[] = {1.f,0.f,0.f}, b[] = {4.f*k+16.f,4.f,-4.f};
        memcpy(pages + 0xff5 + 32*k, a, 12);
        memset(pages + 0xff5 + 32*k + 12, 0xe1+k, 4);
        memcpy(pages + 0xff5 + 32*k + 16, n, 12);
        memcpy(pages + 0x1ffd + 12*k, b, 12);
    }
    memcpy(pages + 0x2303, (float[]){0,1,0}, 12);
    for (unsigned flags = 1; flags <= 3; ++flags) {
        RS8Gather g = input;
        g.count = 3 | flags * RS8_TWEEN_POSITION;
        if (flags == 2) g.field[3] = g.field[4];
        memcpy(descriptor + 7, &g, sizeof g);
        for (unsigned j = 0; j <= 256; ++j) {
            float t = j * (1.f/256), p = flags & 1 ? t : 0, n = flags & 2 ? t : 0;
            memcpy(&q.tween_factor, &t, 4);
            RS8Reader reader = {.d = d};
            BYTE snapshot[2*28+2], split[RS8_MAX_STRIDE];
            memset(snapshot, 0x55, sizeof snapshot);
            assert(rs8_copy_vertices(d, snapshot + 1, &q, 28, 2*28));
            assert(snapshot[0] == 0x55 && snapshot[57] == 0x55);
            for (unsigned k = 0; k < 4; ++k) {
                const uint8_t *v;
                assert(rs8_source(&q, &reader, k, &v, split) && v == split);
                float expected[] = {4.f*k + 16*p, -8.f + 12*p, 4.f - 8*p, 1.f-n, n, 0.f};
                // Compare values so either sign of exact zero is allowed.
                float actual[6];
                memcpy(actual, v, sizeof actual);
                for (unsigned i = 0; i < 6; ++i) assert(actual[i] == expected[i]);
                for (unsigned i = 24; i < 28; ++i) assert(v[i] == 0xe1+k);
                if (k && k < 3) assert(!memcmp(snapshot + 1 + (k-1)*28, v, 28));
            }
        }
    }
    for (unsigned i = 0; i < 13; ++i) {
        RS8Gather g = input;
        g.count = 3 | RS8_TWEEN_MASK;
        RS8Packet test = q;
        if (i == 0) --g.source[3].bytes;
        if (i == 1) g.field[4].size = 8;
        if (i == 2) g.field[3].stream = RS8_STREAMS;
        if (i == 3) g.count = RS8_TWEEN_MASK | 15;
        if (i == 4) g.count |= 0x400;
        if (i == 5) g.field[1].size = 4;
        if (i == 6) test.fvf = 0x42;
        if (i == 7) test.fvf = 0x54;
        if (i == 8) test.weights = 1;
        if (i == 9) test.tween_factor = 0x7fc00000;
        if (i == 10) test.tween_factor = 0xff800000;
        if (i == 11) g.field[0].size = 16;
        if (i == 12) g.field[3].offset = UINT32_MAX;
        memcpy(descriptor + 7, &g, sizeof g);
        RS8Reader r = {.d = d};
        assert(!rs8_gather_open(&r, &test) && !r.gather.count);
    }
    puts("RS-GPU: 3084 position and normal tweens, unaligned snapshots and malformed inputs OK");
}

static void vs20_draw(ND2 *d)
{
    vs20_math();
    vs2x_math();
    vs30_math();
    vs_formats9();
    vs_rounding();
    Machine *m = d->context;
    BYTE pages[4 * ND2_PAGE] = {0};
    m->shader_pages = pages;
    RS8VSDraw call = {.binding = {1, 0x4dff, 0x8f01}};
    RS8Model *model = &call.triple.env.dual.model;
    model->packet = (RS8Packet){
        .size = sizeof(RS8Packet), .version = RS8_VERSION, .cards = 1, .op = RS8_VS_DRAW,
        .width = 8, .height = 8, .vertices = 0x4001, .bytes = 48, .stride = 12,
        .primitive = RS8_STRIP, .count = 2,
        .style = {.cull = 3, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8}
    };
    model->tl = (RS8Transform){.x=1,.y=1,.width=6,.height=6,.far_z=0x3f800000};
    const float quad[4][3] = {{-2,2,.25f},{2,2,.25f},{-2,-2,.25f},{2,-2,.25f}};
    memcpy((BYTE *)m->pages + 1, quad, sizeof quad);
    enum { pos=0xc00f0000u, v=0x90e40000u, c=0xa0e40000u, r=0x80e40000u, dst=0x800f0000u,
           b=0xe0e40800u, label=0xa0e41000u, loop=0xf0e40800u, integer=0xf0e40000u, color=0xd00f0000u };
    const unsigned body[] = {
        0x03000014,pos,v,c+252,                          // use c252..c255
        0x0200002e,0xb0020000,0xa0550000,               // a0.y = roundeven(2.5)
        0x03000001,dst,c+248+0x2000,0xb0550000,         // r0 = c250
        0x0200001b,loop,integer,
        0x0200001a,label,b,29,                           // callnz l0,b0 / endloop
        0x01000026,integer+1,0x03000005,dst,r,c+1,39,   // rep 2, halve twice
        0x01000028,b+1+0x0d000000,0x02000001,color,r,   // if !b1
        42,0x02000001,color,c+2,43,28,                  // else red, endif, ret
        0x0100001e,label,
        0x04000002,dst,r,c+0x2000,loop,28               // add c[aL], ret
    };
    RS8VSCode code = {.input={3},.size=RS8_VS20};
    RS8VS20Header h = {.words=sizeof body / 4, .address={0x6005,0x7005}, .booleans=1,
                       .integers={{2,6,UINT32_MAX},{2}}};
    RS8Vec cst[256] = {0};
    cst[0].y = 2.5f;
    cst[1] = (RS8Vec).5f;
    cst[2].x = cst[2].w = 1;
    cst[5].y = cst[5].w = cst[6].y = cst[6].w = 1;
    cst[250].y = cst[250].w = 2;
    for (unsigned k = 0; k < 4; ++k) cst[252+k][k] = 1;
    memcpy(pages + 0x2f01, cst, sizeof cst);
    memcpy(pages + 5, body, sizeof body);
    for (unsigned k = 0; k < 2; ++k) {
        h.booleans = k ? 3 : 1;
        memcpy(code.code, &h, sizeof h);
        memcpy((BYTE *)m->pages + 0xdff, &code, sizeof code);
        for (unsigned y=0; y<8; ++y) for (unsigned x=0; x<8; ++x) {
            unsigned n = y*ND2_GPU_PITCH + x;
            d->gpu[n] = 31;
            d->gpu[ND2_GPU_WORDS+n] = 0;
        }
        assert(vs_issue(d, &call) == ND2_OK);
        for (unsigned y=0; y<8; ++y) for (unsigned x=0; x<8; ++x) {
            unsigned n = y*ND2_GPU_PITCH + x;
            bool inside = x && y && x < 7 && y < 7;
            assert(d->gpu[n] == (inside ? k ? 0xf800 : 0x07e0 : 31));
            assert(d->gpu[ND2_GPU_WORDS+n] == (inside ? 16384 : 0));
        }
    }
    // Use the same two guest pages and input quad for vs_2_x.
    // Enable each comparison path in turn and verify the depth too.
    unsigned varying[] = {
        0x02000001,pos,v,
        0x02000001,dst+31,c+2,
        0x0301005e,0xb00f1000,v,c,             // p0.z = v0.z > c0.z
        0x13000001,dst+31,0xb0aa1000,c+5,
        0x02000001,color,r+31
    };
    RS8VS20Header transport = {.words=sizeof varying/4, .address={0x6005,0x7005}};
    memcpy(code.code,&transport,sizeof transport);
    memcpy(pages+5,varying,sizeof varying);
    memcpy((BYTE *)m->pages+0xdff,&code,sizeof code);
    assert(vs_issue(d,&call) == ND2_INVALID); // cannot masquerade as simple vs_2_0
    code.size = RS8_VS2X;
    memcpy((BYTE *)m->pages+0xdff,&code,sizeof code);
    for (unsigned k = 0; k < 2; ++k) {
        cst[0].z = k ? .25f : 0.f;
        memcpy(pages + 0x2f01, cst, sizeof cst);
        assert(vs_issue(d,&call) == ND2_OK);
        for (unsigned y=0;y<8;++y) for (unsigned x=0;x<8;++x) {
            unsigned n = y*ND2_GPU_PITCH + x;
            bool inside = x && y && x < 7 && y < 7;
            assert(d->gpu[n] == (inside ? k ? 0xf800 : 0x07e0 : 31));
            assert(d->gpu[ND2_GPU_WORDS+n] == (inside ? 16384 : 0));
        }
    }
    vs30_draw(d, &call);
    cst[0].z = 0;
    code.size = RS8_VS20;
    memcpy(code.code, &h, sizeof h);
    memcpy((BYTE *)m->pages + 0xdff, &code, sizeof code);
    memcpy(pages + 0x2f01, cst, sizeof cst);
    memcpy(pages + 5, body, sizeof body);
    // Repeat the clipped quad using three simultaneous streams. X
    // crosses a page, Y has a prefix and Z has zero stride.
    BYTE descriptor[ND2_PAGE] = {0};
    m->gather_page = descriptor;
    tween_inputs(d, pages, descriptor);
    RS8Gather inputs = {.count=3, .source={[0]={0x6ffe,28,8},[3]={0x704b,44,12},[7]={0x7653,4,0}},
                        .field={{0,0,4},{3,4,4},{7,0,4}}};
    for (unsigned k = 0; k < 4; ++k) {
        memcpy(pages + 0xffe + k*8, quad[k], 4);
        memcpy(pages + 0x104f + k*12, quad[k]+1, 4);
    }
    memcpy(pages + 0x1653, quad[0]+2, 4);
    RS8Packet *q = &model->packet;
    q->vertices = 0x80004007u;
    assert(vs_issue(d, &call) == ND2_INVALID); // never an ordinary user buffer
    q->op |= RS8_GATHER;
    for (unsigned k = 0; k < 10; ++k) {
        RS8Gather test = inputs;
        if (k == 1) test.source[3].bytes--;
        if (k == 2) test.field[0].size = 20;
        if (k == 3) test.field[1].stream = RS8_STREAMS;
        if (k == 4) test.field[2].offset = UINT32_MAX;
        if (k == 5) test.source[7].base = q->vertices;
        if (k == 6) test.source[3].stride = 4;
        if (k == 7) test.source[7].base = 0x7ffffffe;
        if (k == 8) test.count = RS8_FIELDS+1;
        if (k == 9) test.count = 2;
        memcpy(descriptor + 7, &test, sizeof test);
        d->gpu[3*ND2_GPU_PITCH+3] = 31;
        assert(vs_issue(d, &call) == (k ? ND2_INVALID : ND2_OK));
        assert(d->gpu[3*ND2_GPU_PITCH+3] == (k ? 31 : 0xf800));
        float subset[2][3];
        assert(rs8_copy_vertices(d, subset, q, 12, 24) == !k);
        if (!k) assert(!memcmp(subset, quad + 1, sizeof subset));
        RS8Reader reader = {.d = d};
        uint8_t bytes[RS8_MAX_STRIDE];
        const uint8_t *result;
        for (unsigned j = 0; j < 2; ++j) {
            assert(rs8_source(q, &reader, j, &result, bytes) == !k);
            if (k) assert(!reader.gather.count);
            else assert(!memcmp(result, quad + j, sizeof quad[j]));
        }
    }
    m->gather_page = NULL;
    q->vertices = 0x4001;
    assert(vs_issue(d, &call) == ND2_INVALID);
    q->op &= ~RS8_GATHER;
    unsigned full[RS8_VS20_WORDS], used = 0;
    for (unsigned k = 0; k < 254; ++k) {
        const unsigned mad[] = {0x04000004,dst,v,v,c+1};
        memcpy(full + used, mad, sizeof mad);
        used += 5;
    }
    unsigned end[] = {0x02000001,pos,v,0x02000001,color,c+5,0};
    memcpy(full + used, end, sizeof end);
    h.words = used + 6;
    memcpy(pages + 5, full, (h.words + 1) * 4);
    for (unsigned k = 0; k < 8; ++k) {
        RS8VS20Header test = h;
        if (k == 1) test.words++;
        if (k == 2) test.address[1] = UINT32_MAX - 1;
        if (k == 3) test.address[0] = UINT32_MAX - 3;
        if (k == 4) test.booleans = 0x10000;
        if (k == 5) test.words = 0;
        if (k == 6) test.words = RS8_VS20_WORDS + 1;
        if (k == 7) call.binding.constants = 0x9400;
        memcpy(code.code, &test, sizeof test);
        memcpy((BYTE *)m->pages + 0xdff, &code, sizeof code);
        d->gpu[3*ND2_GPU_PITCH+3] = 31;
        assert(vs_issue(d, &call) == (k ? ND2_INVALID : ND2_OK));
        assert(d->gpu[3*ND2_GPU_PITCH+3] == (k ? 31 : 0x07e0));
    }
    m->shader_pages = NULL;
    puts("RS-GPU vs_2_0: math, uniform flow, a0/aL, c255, two program pages and depth OK");
}
