// Shader Model 3: checked input linkage, vPos, vFace, aL and 224 constants.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math30(ND2 *d)
{
    enum { T=0x800f001fu, R=0x80e4001fu, C=0xa0e40000u, O=0x800f0800u, V=0x90e40000u,
           DCL=0x0200001f, MOV=0x02000001, LOOP=0x0200001b, AL=0xf0e40800u, I=0xf0e40000u };
    RS8PS20State s = {.base.model20 = 2};
    RS8PS20Info info;
    RS8PSFace face = {0};
    RS8PS30Header h = {.base.constants.count = {2,1}, .loop.first = {1}, .loop.step = {~0u}};
    float z = -1.f;
    RS8Color color = {0}, zero = {0}, w = {1,0,0,0};
#define P3(W) rs8_ps_parse_mode(&info,s.inst,(W),sizeof(W)/sizeof(unsigned),3,&h.base.constants,&h.loop)
#define EVAL3(STEPS) rs8_ps20_fragment(NULL,&s,&face,w,&color,zero,0,zero,&z,(STEPS))
    unsigned code[] = {
        DCL,0x80000005,0x900f0008, DCL,0x80010005,0x900f0009,
        MOV,T,C+223, LOOP,AL,I,
        0x01000026,I+1, 0x04000002,T,R,V+0x2008,AL,39,29, MOV,O,R
    };
    assert(P3(code) && info.coords == 0x300);
    s.base.program.count = info.count;
    s.high[191] = (RS8Color){.0625f,0,0,1};
    face.v[0].t[8] = (RS8Color){.125f,.25f,0,1};
    face.v[0].t[9] = (RS8Color){.5f,0,.125f,0};
    assert(EVAL3((RS8PS20Steps){0}));
    assert(color.x == .6875f && color.y == .25f && color.z == .125f && color.w == 1.f);
    code[8] = C+224;
    assert(!P3(code));
    code[8] = C+223;
    code[19] = 29; // cannot end the inner REP with ENDLOOP
    assert(!P3(code));
    code[19] = 39;
    code[18] = 0xff000800;
    assert(!P3(code));
    code[18] = AL;
    h.loop.step[0] = 128;
    assert(!P3(code));
    h.loop.step[0] = ~0u;
    assert(P3(code));
    unsigned outside[] = {DCL,0x80010005,0x900f0009,0x03000001,T,V+0x2009,AL,MOV,O,R};
    assert(!P3(outside));
    unsigned conflict[] = {DCL,0x80000005,0x90030008,DCL,0x80010005,0x90060008,MOV,O,V+8};
    assert(!P3(conflict));
    conflict[5] = 0x900c0008;
    assert(P3(conflict));
    RS8VS20 vs = {.program.extended = RS8_VS30_MODE};
    RS8VS30Signature *out = &vs.program.output;
    out->size = RS8_VS30_OUTPUTS;
    assert(rs8_vs30_declare(out,0x80000000,0xe00f0000));
    assert(rs8_vs30_declare(out,0x80000005,0xe0030002));
    assert(rs8_vs30_declare(out,0x80010005,0xe00c0004));
    assert(!rs8_vs30_link(&vs,&info.input));
    memcpy(out->semantic[2]+2,out->semantic[4]+2,2);
    memset(out->semantic[4],0,4);
    assert(rs8_vs30_link(&vs,&info.input) && vs.link.source[8]==2 && vs.link.mask[8]==15);
    conflict[5] = 0x900c0009;
    assert(P3(conflict) && !rs8_vs30_link(&vs,&info.input));
    unsigned pos[] = {DCL,0x80000000,0x90031000, DCL,0x80000000,0x900f1001,
                      0x02010029,0x90e41001,0xa0000000,
                      0x0200005b,T,0x90001000,42,0x0200005c,T,0x90551000,43,MOV,O,R};
    assert(P3(pos) && (info.dependent & RS8_PS2A_QUAD));
    s.base.program.count = info.count;
    s.helpers = info.dependent;
    for (unsigned i = 0; i < 8; ++i) {
        RS8PS20Steps steps = {.origin={30+(i&1),44+((i>>1)&1),i&4?-1.f:1.f,0},.phase=i & 3};
        assert(EVAL3(steps) && color.x == 1 && color.y == 1 && color.z == 1 && color.w == 1);
    }
    pos[7] = 0x90001001;
    assert(!P3(pos));
    pos[7] = 0x90e41001;
    pos[11] = 0x90001001;
    assert(!P3(pos));

    // D3DX9_42 writes TEXLDD directly to oC0, and uses the declared
    // scalar vFace to select a component with CMP.
    unsigned gradient[] = {
        DCL,0x80030005,0x90030000, DCL,0x90000000,0xa00f080b,
        0x0200005b,0x80030000,V, 0x0200005c,0x800c0000,V,
        0x0500005d,O,V,0xa0e4080b,0x80e40000,0x80ee0000
    };
    assert(P3(gradient) && info.outputs == 1 && info.samples == (1u << 11));
    assert((s.inst[2].dst & 65535) == (11u << 8 | RS8_PS20_COLOR));
    unsigned pick[] = {DCL,0x80000000,0x900f1001,
        0x04000058,0x80010800,0x90e41001,C,C+1, MOV,0x800e0800,C+1};
    assert(P3(pick) && info.outputs == 1);
    s.base.program.count = info.count;
    s.helpers = info.dependent;
    s.constants[0] = (RS8Color){1,0,0,1};
    s.constants[1] = (RS8Color){0,1,0,1};
    RS8PS20Steps facing = {.origin={16,16,1,0}};
    assert(EVAL3(facing) && color.x == 1 && color.y == 1);
    facing.origin.z = -1;
    assert(EVAL3(facing) && color.x == 0 && color.y == 1);
    pick[5] = 0x90001001;
    assert(!P3(pick));
    pick[5] = C;
    pick[6] = 0x90e41001;
    assert(!P3(pick));

    // The output set may start at oC2, and the colour stays in the
    // selected target even if another component is overwritten later.
    unsigned sparse[] = {MOV, O+2, C, MOV, 0x80020802, C+1};
    assert(!rs8_ps20_stream(&info,s.inst,sparse,sizeof sparse/4,2));
    assert(P3(sparse) && info.outputs == 4);
    s.base.program.count = info.count;
    RS8Color mrt[3];
    unsigned wrote = 0;
    assert(rs8_ps20_shade(NULL,&s,&face,w,&color,zero,0,zero,&z,facing,mrt,&wrote,0));
    assert(wrote == 4 && mrt[1].x == 1 && mrt[1].y == 1 && mrt[1].z == 0 && mrt[1].w == 1);
    sparse[1] = O+4;
    assert(!P3(sparse));

    // The shader can extend into the fifth page with several indexed
    // sources. Scatter all pages and keep the constant page separate.
    unsigned words[RS8_PS30_WORDS], n = 0;
    for (unsigned i = 0; i < 26; ++i) {
        words[n++] = DCL;
        words[n++] = i < 10 ? 0x80000005u + (i<<16) : 0x90000000u;
        words[n++] = i < 10 ? 0x900f0000u+i : 0xa00f0800u+i-10;
    }
    words[n++] = LOOP;
    words[n++] = AL;
    words[n++] = I;
    for (unsigned i = 0; i < 506; ++i) {
        unsigned mad[] = {0x07000004,T,V+0x2008,AL,V+0x2008,AL,V+0x2008,AL};
        memcpy(words+n, mad, sizeof mad);
        n += 8;
    }
    words[n++] = 29;
    words[n++] = MOV;
    words[n++] = O;
    words[n++] = R;
    assert(n > 4*RS8_PS2X_PAGE && n <= RS8_PS30_WORDS);
    assert(rs8_ps_parse_mode(&info,s.inst,words,n,3,&h.base.constants,&h.loop) && info.slots == 512);
    assert(!rs8_ps_parse_mode(&info,s.inst,words,n-1,3,&h.base.constants,&h.loop));
    BYTE pages[5*ND2_PAGE]={0}, high[4*ND2_PAGE]={0};
    Machine *m = d->context;
    m->vertex_pages = pages;
    m->shader_pages = high;
    RS8PS20Code wire = {.size = RS8_PS30};
    RS8PSBinding bind = {.program = 0x4001};
    h.base.program.words = n;
    h.high = 0x6ffe;
    // c32 starts two bytes before a page boundary. The host must leave
    // the source page, finite siblings and signed zero unchanged.
    const unsigned raw[] = {0xff800000u, 0x7f800000u, 0x7f800001u, 0x80000000u};
    memcpy(s.high, raw, sizeof raw);
    s.high[191].y = NAN;
    wire.constants[15][1] = 0xffc00001;
    wire.constants[15][2] = 0x7f7fffff;
    memcpy(high+0xffe,s.high,sizeof s.high);
    for (unsigned i = 0; i < 5; ++i) {
        unsigned a = 0xe000 - i*ND2_PAGE;
        unsigned k = i*RS8_PS2X_PAGE, len = n-k > RS8_PS2X_PAGE ? RS8_PS2X_PAGE : n-k;
        memcpy(pages + (a-0xa000),words+k,len*4);
        if (i<3) h.base.program.address[i] = a;
        else h.more[i-3] = a;
    }
    for (unsigned j = 0; j <= 7; ++j) {
        RS8PS30Header test = h;
        if (j<3) test.base.program.address[j]=0xefff;
        else if (j<5) test.more[j-3]=0xefff;
        else if (j==5) test.high=0xefff;
        else if (j==6) test.base.program.words=RS8_PS30_WORDS+1;
        memcpy(wire.code,&test,sizeof test);
        memcpy(m->pages[0]+1,&wire,sizeof wire);
        memset(&s,0,sizeof s);
        assert(rs8_ps20_open(d,&bind,&s) == (j==7));
    }
    assert(!memcmp(high+0xffe,raw,sizeof raw));
    assert(s.high[0].x == -FLT_MAX && s.high[0].y == FLT_MAX);
    assert(!s.high[0].z && !s.high[0].w && signbit(s.high[0].w));
    assert(!s.high[191].y && !s.constants[15].y && s.constants[15].z == FLT_MAX);
    m->vertex_pages = m->shader_pages = NULL;
    memset(pages,0,sizeof pages);
    memset(high,0,sizeof high);
    assert(s.base.model20 == 2 && s.high[191].x == .0625f);
    assert(EVAL3((RS8PS20Steps){0}) && color.x == .140625f && color.y == .3125f);
#undef P3
#undef EVAL3
    // SWVP can keep float colours and put TEXCOORD1 before TEXCOORD0.
    // The declared offset for every read must be inside this vertex.
    RS8Context ctx = {0};
    RS8Packet screen = {.fvf=RS8_PS30_SCREEN, .stride=48};
    RS8Vertex point;
    RS8PSUV uv = {0};
    const float record[] = {1,2,.5f,.75f, .25f,3,4,5, -2,-1,0,1};
    s.input = (RS8PS30Signature){0};
    s.post = (RS8PS30Post){0};
    s.input.semantic[2][0] = RS8_SEM_TEX;
    s.input.semantic[2][1] = RS8_SEM_TEX+16;
    s.input.semantic[9][3] = RS8_SEM_COLOR;
    s.post.field[2][0] = 0x2004;
    s.post.field[2][1] = 0x1004;
    assert(!rs8_ps_layout(&ctx, &s.base, &screen));
    s.post.field[9][3] = 0x1004;
    assert(rs8_ps_layout(&ctx, &s.base, &screen));
    bool discard = false;
    assert(rs8_ps_screen(&ctx, &screen, (const BYTE *)record, &s.base, &point, &uv, &discard) && !discard);
    assert(uv.t[2].x == -2 && uv.t[2].y == 3 && uv.t[9].w == 5);
    screen.stride = 44;
    assert(!rs8_ps_layout(&ctx, &s.base, &screen));
    screen.stride = 48;
    const unsigned bad[] = {0x0004,0x0c04,0x1104,0x1012,0x1000,0x2404,0xfc05};
    for (unsigned i=0; i<sizeof bad/sizeof *bad; ++i) {
        s.post.field[2][0] = bad[i];
        assert(!rs8_ps_layout(&ctx, &s.base, &screen));
    }
    s.post.field[2][0] = 0x2004;
    s.post.field[0][0] = 0x1004;
    assert(!rs8_ps_layout(&ctx, &s.base, &screen));
    s.post.field[0][0] = 0;
    s.base.model20 = 1;
    assert(!rs8_ps_layout(&ctx, &s.base, &screen));
    // A fixed-function pixel draw can follow VS3 SWVP. Check both
    // 16-byte fields, trailing fog and a float2 at a non-vector offset.
    const float colors[] = {1,2,.5f,1, 4, 2,-1,.5f,1, .25f,0,0,1, .375f,7,8};
    screen.stride = sizeof colors;
    screen.style.fog = RS8_FOG_FACTOR;
    screen.fvf = 0x1e4 | RS8_FVF_DIFFUSE4 | RS8_FVF_SPECULAR4 | RS8_FVF_FOG;
    unsigned offsets[9];
    assert(rs8_screen_offsets(&screen, offsets) && offsets[0] == 56 && offsets[1] == 64);
    ctx.tex_size[0] = 8;
    ctx.tex_offset[0] = offsets[0];
    assert(rs8_ps_screen(&ctx, &screen, (const BYTE *)colors, NULL, &point, &uv, &discard) && !discard);
    assert(point.diffuse == 0xffff0080 && point.secondary == 0xff400000);
    assert(point.fog == .375f && uv.t[0].x == 7 && uv.t[0].y == 8);
    s.base.model20 = 2;
    s.input = (RS8PS30Signature){0};
    s.input.semantic[1][0] = s.input.semantic[1][1] = RS8_SEM_COLOR;
    s.input.semantic[2][0] = RS8_SEM_COLOR+16;
    assert(rs8_ps_screen(&ctx, &screen, (const BYTE *)colors, &s.base, &point, &uv, &discard) && !discard);
    assert(uv.t[1].x == 2 && uv.t[1].y == -1 && uv.t[2].x == .25f);
    // A clipped sprite must keep non-UV lanes even when packed in v9.
    RS8PSFace quad[2] = {0};
    RS8Vertex verts[6];
    RS8PSBatch sprites = {.face=quad,.position=verts,.capacity=2,.budget=8192};
    RS8Transform viewport = {.width=64,.height=64};
    RS8Packet target = {.width=64,.height=64,.style.cull=1};
    point = (RS8Vertex){.x=8,.y=16,.rw=1};
    uv.t[9] = (RS8Vec){5,6,.75f,.125f};
    s.input.semantic[9][0] = s.input.semantic[9][1] = RS8_SEM_TEX;
    s.input.semantic[9][2] = RS8_SEM_COLOR;
    s.input.semantic[9][3] = RS8_SEM_TEX+16;
    assert(rs8_point_quad(&target,&viewport,&sprites,&s.base,&point,&uv,32,true,NULL));
    assert(sprites.visible == 2);
    for (unsigned i=0; i<6; ++i) {
        const RS8PSUV *frag = &quad[i/3].v[i%3];
        assert(frag->t[1].x == 2 && frag->t[1].y == -1 && frag->t[2].x == .25f);
        assert(frag->t[9].x == (verts[i].x+8)/32 && frag->t[9].y == verts[i].y/32);
        assert(frag->t[9].z == .75f && frag->t[9].w == 1);
    }
    // Two independently linked line endpoints. Dropping the final
    // column must not move either packed input or invert vFace.
    uint8_t skip[2] = {0};
    target.primitive = RS8_LINES;
    target.preserve_winding = 1;
    ctx.q = &target;
    ctx.t = &viewport;
    for (unsigned y_major=0; y_major<2; ++y_major) {
        RS8PSBatch lines = {.face=quad,.position=verts,.skip_last=skip,.capacity=2,.budget=8192};
        RS8LineEnd a = {.v={.x=10,.y=16,.rw=1},.tex=uv};
        RS8LineEnd b = {.v={.x=y_major ? 13 : 42,.y=y_major ? 48 : 19,.rw=.5f},.tex=uv};
        if (!y_major) b.v.x = 42.25f;
        else b.v.y = 48.25f;
        b.tex.t[9] = (RS8Vec){2,4,-1,-2};
        assert(rs8_line_segment(&ctx, &lines, &s.base, &a, &b) && lines.visible == 2);
        for (unsigned i=0; i<6; ++i) {
            const RS8PSUV *frag = &quad[i/3].v[i%3];
            const RS8Vec end = verts[i].rw == 1 ? a.tex.t[9] : b.tex.t[9];
            assert(skip[i/3] == 2+y_major && quad[i/3].lod.w == 1.f);
            for (unsigned k=0; k<4; ++k) assert(frag->t[9][k] == end[k]);
            if (i%3 == 0) assert(verts[i].rw == .5f);
        }
    }
    // The generated triangles have positive winding before the
    // original face is applied. The packed SM3 vFace lane must change
    // with the source triangle, including wire end caps and point sprites.
    for (unsigned flip=0; flip<2; ++flip) for (unsigned points=0; points<2; ++points) {
        RS8PSBatch fill = {.budget=8192};
        RS8PointState state = {.sprite=1};
        target.preserve_winding = 0;
        target.primitive = points ? RS8_POINTS : RS8_LINES;
        target.count = 1;
        RS8LineEnd original[3] = {
            {.v={.x=8,.y=8,.rw=1}, .tex=uv},
            {.v={.x=32,.y=8,.rw=1}, .tex=uv},
            {.v={.x=8,.y=32,.rw=1}, .tex=uv}
        };
        unsigned order[] = {0,flip ? 2u : 1u,flip ? 1u : 2u};
        const unsigned tags[] = {5,3,6};
        const float sizes[] = {3,3,3};
        assert(rs8_fill_triangle(&ctx, &fill, &s.base, &state, original, tags, sizes, 3, order, 7, 1, true));
        assert(fill.visible >= 6);
        for (unsigned i=0; i<fill.visible; ++i) {
            const RS8Vertex *v = fill.position + 3*i;
            assert(((v[1].x-v[0].x)*(v[2].y-v[0].y) < (v[2].x-v[0].x)*(v[1].y-v[0].y)) == flip);
            assert(fill.face[i].lod.w == (flip ? -1.f : 1.f));
            for (unsigned j=0; j<3; ++j)
                assert(fill.face[i].v[j].t[9].z == .75f);
        }
        free(fill.position);
        free(fill.face);
    }
    screen.stride -= 4;
    assert(!rs8_screen_offsets(&screen, offsets));
    screen.fvf ^= 64;
    assert(!rs8_screen_offsets(&screen, offsets));
    screen.fvf ^= 64 | 128;
    assert(!rs8_screen_offsets(&screen, offsets));
    puts("RS-GPU ps_3_0: linkage, vFace, vPos quads, signed nested indexing, c223 and five pages OK");
}
