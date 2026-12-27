// Optional Direct3D user clipping. Cover both target layouts, packet
// rejection, skinning and programmable positions with non-unit W.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_planes9(ND2 *d)
{
    Machine *m = d->context;
    const unsigned one = 0x3f800000;
    RS8Model model = {
        .packet = {.version=RS8_VERSION_XRGB, .size=sizeof(RS8Packet), .cards=1,
                   .op=RS8_MODEL | RS8_OUTPUT9 | RS8_USER_CLIP, .output=0x4703,
                   .width=16, .height=16, .fvf=0x46, .weights=1, .extra_world=0x4003,
                   .vertices=0x4101, .stride=20, .bytes=80, .count=2, .primitive=RS8_STRIP,
                   .style={.cull=1, .shade=2}},
        .tl = {.width=16, .height=16, .far_z=one}
    };
    RS8Packet *q = &model.packet;
    RS8Transform *t = &model.tl;
    float more[16] = {0};
    for (unsigned i = 0; i < 4; ++i) {
        t->world[5*i] = t->view[5*i] = t->projection[5*i] = one;
        more[5*i] = 1;
    }
    // The implicit last weight is .75. World x = model x + .375,
    // screen x = 8 + 8*model x, screen y = 8 - 8*model y.
    more[12] = .5f;
    t->view[12] = 0xbec00000;
    memcpy(m->pages[0]+3, more, sizeof more);
    struct { float x,y,z,w; unsigned color; } v[4];
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = i&1 ? 1 : -1;
        v[i].y = i&2 ? -1 : 1;
        v[i].z = .5f;
        v[i].w = .25f;
        v[i].color = 0xff00ff00;
    }
    memcpy(m->pages[0]+0x101, v, sizeof v);
    const float eq[6][4] = {{1,0,0,-.0625f}, {-1,0,0,.9375f}, {0,-1,0,.6875f},
                             {0,1,0,.5625f}, {1,-1,0,.3125f}, {-1,1,1,.5625f}};
    RS8OutputClip9 c = {.state={.output={.channels=31}}, .planes={.mask=63}};
    memcpy(c.planes.equation, eq, sizeof eq);
    BYTE *wire = m->pages[0]+0x703;
    unsigned *rgb = (unsigned *)d->gpu + ND2_GPU_WORDS;
    for (unsigned y = 0; y < 16; ++y) memset(rgb + 1024*y, 0, 16*4);
    unsigned op = q->op;
    memcpy(wire, &c, sizeof c);
    q->op = RS8_MODEL | RS8_USER_CLIP;
    assert(object8(d, &model) == ND2_INVALID);
    q->op = RS8_DRAW | RS8_OUTPUT9 | RS8_USER_CLIP;
    assert(object8(d, &model) == ND2_INVALID);
    q->op = op;
    q->output = 0xffffffc0;
    assert(object8(d, &model) == ND2_INVALID);
    q->output = 0x4703;
    for (unsigned bad = 0; bad <= 64; bad += 64) {
        c.planes.mask = bad;
        memcpy(wire, &c, sizeof c);
        assert(object8(d, &model) == ND2_INVALID);
    }
    c.planes.mask = 63;
    c.planes.equation[5][3] = 0x7fc00000;
    memcpy(wire, &c, sizeof c);
    assert(object8(d, &model) == ND2_INVALID);
    memcpy(c.planes.equation, eq, sizeof eq);
    for (unsigned packed = 0; packed <= 1; ++packed) {
        q->op = op | (packed ? RS8_D24S8 : 0);
        c.state.depth.d24s8 = packed;
        memcpy(wire, &c, sizeof c);
        assert(object8(d, &model) == ND2_OK);
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
            bool hit = x >= 6 && x < 13 && y >= 3 && y < 13 && x+y >= 11 && x+y < 22;
            assert((rgb[1024*y+x] & 0xffffff) == (hit ? 0xff00 : 0));
            rgb[1024*y+x] = 0;
        }
    }

    // Keep signed distances and interpolated positions finite even
    // when an edge spans more than FLT_MAX. Test reserved UV lanes too.
    RS8Planes9 planes = {.mask=33, .equation={{0x7f7fffff}, [5]={0,one,0,one}}};
    RS8Context ctx = {.planes=&planes};
    RS8Clip p[2][RS8_CLIP_MAX] = {0};
    RS8PSUV uv[2][RS8_CLIP_MAX] = {0};
    unsigned mask = 0;
    for (unsigned i = 0; i < 3; ++i) {
        RS8Clip *a = &p[0][i];
        a->p = (RS8Vec){i == 1 ? 1 : -1, i == 2 ? -1 : 1, .5f, 1} * (float)(1u << i);
        a->outside = rs8_outside(a->p);
        assert(rs8_user_vertex(&ctx, NULL, a, true));
        assert(a->against.w == a->p.w && a->outside == (i == 1 ? 0u : 1u << RS8_USER_BIT));
        mask |= a->outside;
        a->against.x = i == 1 ? 0x1.fffffep127f : -0x1.fffffep127f;
        a->diffuse = a->p / a->p.w;
        for (unsigned j = 0; j < RS8_PS20_COORDS; ++j) uv[0][i].t[j] = a->p;
    }
    RS8Polygon shape;
    unsigned n = rs8_clip_polygon(p, uv, mask, &shape, &planes);
    unsigned side = shape.side;
    assert(n == 3);
    for (unsigned i = 0; i < n; ++i) {
        const RS8Clip *a = &p[side][i];
        assert(rs8_finite(a->against) && a->against.x >= 0);
        for (unsigned k = 0; k < 4; ++k) {
            assert(fabsf(a->diffuse[k] - a->p[k]/a->p.w) < 1.e-6f);
            for (unsigned j = 0; j < RS8_PS20_COORDS; ++j)
                assert(uv[side][i].t[j][k] == a->p[k]);
        }
    }
    puts("RS-GPU: six user planes, weighted world transforms, shader position, D16 and D24S8 OK");
}
