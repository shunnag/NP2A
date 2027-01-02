// Exercise the real POINTLIST command path including its wire layout,
// texture mapping and clipping. The first vertex straddles a page.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned point_issue(ND2 *d, const RS8PointDraw *call)
{
    Machine *m = d->context;
    assert(1 + sizeof(*call) <= ND2_PAGE - 3);
    memcpy((BYTE *)m->pages + 1, call, sizeof *call);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4001);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_COMMAND);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// Use three independent primitives at x=2,7,12. A NaN drops only the
// middle primitive. Each survivor needs the first texel without UVs.
static void projected_expansion(ND2 *d)
{
    Machine *m = d->context;
    const unsigned one = 0x3f800000, color = 0xff1278ef;
    RS8PointDraw call = {.state={.size=one, .minimum=one, .maximum=one, .a=one}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    model->tl = (RS8Transform){.width=16, .height=16, .far_z=one};
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=16, .height=16, .vertices=0x4ffd, .fvf=4, .stride=16, .count=3,
        .style={.cull=1, .shade=1, .stage={.u=3, .v=1, .min=1, .mag=1, .mip=1,
                                        .color=2, .color1=2, .alpha=2, .alpha1=2}},
        .image={1,1, RS8_8888, 1, .offset={XPDM_HEAP}, .pitch={8}}};
    d->pixels[XPDM_HEAP/4] = color;
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    static const unsigned shape[] = {RS8_POINTS, RS8_LINES, RS8_SINGLE|RS8_FILL_WIRE, RS8_SINGLE|RS8_FILL_POINT};
    for (unsigned i = 0; i < 4; ++i) {
        q->primitive = shape[i];
        unsigned corners = i < 2 ? i+1 : 3;
        q->bytes = 3*corners*q->stride;
        for (unsigned j = 0; j < 3; ++j) {
            float x = 2 + j*5;
            float vertices[][4] = {{x,4,.5f,1},{x+2,4,.5f,1},{x,7,.5f,1}};
            if (j == 1) vertices[0][i%3] = NAN;
            memcpy((BYTE *)m->pages + ND2_PAGE - 3 + j*corners*q->stride,
                   vertices, corners*q->stride);
        }
        for (unsigned y = 0; y < 16; ++y) memset(plane + y*1024, 0, 64);
        q->image.width = 2;
        d->pixels[XPDM_HEAP/4+1] = 0xff00ff00;
        q->style.stage.coord = 8;
        assert(point_issue(d, &call) == ND2_INVALID);
        q->style.stage.coord = 7;
        q->style.stage.v = 4;
        assert(point_issue(d, &call) == ND2_OK);
        assert((plane[4*1024+2] & 0xffffff) == (color & 0xffffff));
        assert((plane[4*1024+12] & 0xffffff) == (color & 0xffffff));
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 6; x <= 10; ++x)
            assert(!plane[y*1024+x]);
        // A finite point centre can be far beyond the triangle guard
        // band. None of its pixels are visible even at maximum size.
        // Reject malformed coordinates and keep the bounds for edges.
        BYTE *mid = (BYTE *)m->pages + ND2_PAGE - 3 + corners*q->stride;
        const float far[] = {8193.f, -8193.f, 0x1.fffffep127f, -0x1.fffffep127f,
                             INFINITY, -INFINITY};
        for (unsigned axis = 0; axis < 3; ++axis) for (unsigned k = 0; k < 6; ++k) {
            float v[] = {7,4,.5f,1};
            v[axis] = far[k];
            if (axis == 2 && k < 2) v[axis] *= 8;
            memcpy(mid, v, sizeof v);
            for (unsigned y = 0; y < 16; ++y) memset(plane + y*1024, 0, 64);
            bool visible = !i && axis < 2 && k < 4;
            unsigned status = point_issue(d, &call);
            if (status != (visible ? ND2_OK : ND2_INVALID))
                fprintf(stderr, "screen range primitive=%u axis=%u case=%u got=%u wanted=%u\n",
                        shape[i], axis, k, status, visible ? ND2_OK : ND2_INVALID);
            assert(status == (visible ? ND2_OK : ND2_INVALID));
            for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
                bool hit = visible && (x == 2 || x == 12) && y == 4;
                assert((plane[y*1024+x] & 0xffffff) == (hit ? (color & 0xffffff) : 0));
            }
        }
    }
}

static void point_draw(ND2 *d)
{
    Machine *m = d->context;
    BYTE *data = (BYTE *)m->pages + ND2_PAGE - 3;
    const unsigned one = 0x3f800000;
    RS8PointDraw call = {.state={.size=one, .minimum=one, .maximum=0x43800000,
                                 .sprite=1, .scale=1, .a=one}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof(*q), .cards=1,
        .op=RS8_DRAW, .width=16, .height=16, .vertices=0x4ffd, .fvf=0x64,
        .stride=24, .bytes=24, .count=1, .primitive=RS8_POINTS,
        .style={.cull=2, .shade=2, .z=1, .write_z=1, .compare_z=8,
                .stage={.color=2, .color1=2, .color2=1, .alpha=2, .alpha1=2,
                        .u=3, .v=3, .min=1, .mag=1, .mip=1}},
        .image={.width=2, .height=2, .format=RS8_8888, .offset={XPDM_HEAP}, .levels=1, .pitch={8}}};
    RS8Transform *t = &model->tl;
    *t = (RS8Transform){.width=16, .height=16, .far_z=one};
    for (unsigned i = 0; i < 4; ++i) t->world[5*i] = t->view[5*i] = t->projection[5*i] = one;
    const unsigned color[4] = {0xff123456, 0xff987654, 0xff12ee12, 0xffdd1011};
    memcpy(d->pixels + XPDM_HEAP / 4, color, sizeof color);
    float tl[] = {8,8,.25f,1,4,0};
    memcpy(data, tl, sizeof tl);
    m->deny = 1;
    assert(point_issue(d, &call) == ND2_INVALID);
    m->deny = 0;
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    for (unsigned i = 0; i < 16; ++i) memset(plane + i * 1024, 0, 16*4);
    // A point sprite is expanded to triangles internally. It must
    // retain its unbiased point depth even when those states are set.
    RS8Output9 offset = {0x1f, 0x3f000000, one, 0};
    q->op |= RS8_OUTPUT9;
    q->output = 0x5301;
    memcpy(m->pages[1] + 0x301, &offset, sizeof offset);
    assert(point_issue(d, &call) == ND2_OK);
    q->op &= ~RS8_OUTPUT9;
    for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
        unsigned inside = x >= 6 && x < 10 && y >= 6 && y < 10;
        unsigned texel = color[2 * (y >= 8) + (x >= 8)];
        assert((plane[1024*y+x] & 0xffffff) == (inside ? texel & 0xffffff : 0));
        if (inside) assert(d->gpu[ND2_GPU_WORDS + 1024*y + x] == 16384);
    }
    // Deliberately place three edges inside this sprite. The last
    // texel and Z of the covered column must keep the original mapping.
    q->op |= RS8_SCISSOR;
    q->left = 8;
    q->top = 7;
    q->right = 9;
    q->bottom = 9;
    for (unsigned i = 0; i < 16; ++i) {
        memset(plane + i * 1024, 0, 16*4);
        memset(d->gpu + ND2_GPU_WORDS + i * 1024, 0xff, 16*2);
    }
    assert(point_issue(d, &call) == ND2_OK);
    for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 16; ++x) {
        bool hit = x == 8 && y >= 7 && y < 9;
        assert((plane[1024*y+x] & 0xffffff) == (hit ? color[1 + 2*(y >= 8)] & 0xffffff : 0));
        assert(d->gpu[ND2_GPU_WORDS + 1024*y + x] == (hit ? 16384 : 65535));
    }
    q->right = 8;
    assert(point_issue(d, &call) == ND2_INVALID);
    q->right = 17;
    assert(point_issue(d, &call) == ND2_INVALID);
    q->right = 9;
    assert(issue8(d, q, RS8_SCISSOR | RS8_CLEAR) == ND2_INVALID);
    q->op = RS8_DRAW;
    assert(point_issue(d, &call) == ND2_OK && plane[1024*6+6]);
    q->start = 1;
    assert(point_issue(d, &call) == ND2_INVALID);
    q->start = 0;
    q->count = 2;
    q->bytes = 48;
    tl[0] = 12;
    memcpy(data, tl, sizeof tl);
    tl[4] = NAN;
    memcpy(data + 24, tl, sizeof tl);
    assert(point_issue(d, &call) == ND2_INVALID && !plane[1024*8+12]);
    // XYZ, per-vertex size and distance attenuation. Eye z = 1/2.
    // 16 * 1/8 / (1/2) gives a 4-pixel side. Test clip-space
    // rejection, clamping, and a centre outside the viewport as well.
    q->fvf = 0x22;
    q->stride = 16;
    q->bytes = 32;
    q->op = RS8_MODEL;
    call.state.a = 0;
    call.state.c = one;
    float points[8] = {0,0,.5f,.125f, 0,0,-1,3};
    memcpy(data, points, sizeof points);
    for (unsigned i = 0; i < 16; ++i) memset(plane + i * 1024, 0, 16*4);
    assert(point_issue(d, &call) == ND2_OK);
    assert(plane[1024*6+6] && plane[1024*9+9] && !plane[1024*5+5] && !plane[1024*10+10]);
    points[0] = -1.125f;
    points[3] = 100;
    call.state.maximum = 0x40800000;
    memcpy(data, points, sizeof points);
    assert(point_issue(d, &call) == ND2_OK);
    assert((plane[1024*6] & 0xffffff) == (color[1] & 0xffffff) && !plane[1024*6+1]);
    call.state.a = 0xbf800000;
    assert(point_issue(d, &call) == ND2_INVALID);
    // Vertex shader output oPts overrides the render-state size. Keep
    // the program, input and constants at disjoint guest addresses.
    RS8VSCode code = {.input={3}, .size=6, .code={
        1,0xc00f0000,0x90e40000, 1,0xc0010002,0xa0000000
    }};
    RS8VSConstants ct = {0};
    ct.bits[0][0] = 0x41000000;
    q->vertices = 0x4d00;
    data = (BYTE *)m->pages + 0xd00;
    assert(1 + sizeof call <= 0xd00 && 0xdff + sizeof code <= 0x18ff &&
           0x18ff + sizeof ct <= sizeof m->pages);
    memcpy((BYTE *)m->pages + 0xdff, &code, sizeof code);
    memcpy((BYTE *)m->pages + 0x18ff, &ct, sizeof ct);
    call.shader.vertex.binding = (RS8VSBinding){1,0x4dff,0x58ff};
    call.state.a = one;
    call.state.maximum = 0x43800000;
    q->op = RS8_VS_DRAW;
    q->count = 1;
    q->stride = q->bytes = 12;
    points[0] = 0;
    memcpy(data, points, 12);
    assert(point_issue(d, &call) == ND2_OK);
    assert(plane[1024*4+4] && plane[1024*11+11] && !plane[1024*3+3] && !plane[1024*12+12]);
    // Test the centre before expansion. A point exactly on the
    // user plane retains its entire sprite, including the left half.
    for (unsigned i = 0; i < 16; ++i) memset(plane + i * 1024, 0, 16*4);
    RS8OutputClip9 clip = {.state={.output={.channels=31}}, .planes={.mask=1}};
    clip.planes.equation[0][0] = one;
    clip.planes.equation[0][3] = 0xbd800000; // x >= 1/16
    q->op |= RS8_USER_CLIP | RS8_OUTPUT9;
    q->output = 0x4d21;
    memcpy((BYTE *)m->pages + 0xd21, &clip, sizeof clip);
    assert(point_issue(d, &call) == ND2_OK);
    assert(!plane[1024*4+4] && !plane[1024*11+11]);
    clip.planes.equation[0][3] = 0;
    memcpy((BYTE *)m->pages + 0xd21, &clip, sizeof clip);
    assert(point_issue(d, &call) == ND2_OK);
    assert(plane[1024*4+4] && plane[1024*11+11]);
    // Clip a sprite whose centre is outside the first plane. Avoid
    // overlapping either the vertex (d00) or the VS code (dff).
    assert(0xd21 + sizeof clip <= 0xdff);
    call.state.scale = RS8_POINT_PLANES;
    call.state.size = 0x41000000;
    for (unsigned fixed=0; fixed<2; ++fixed) {
        if (fixed) {
            q->op = RS8_MODEL | RS8_USER_CLIP | RS8_OUTPUT9;
            q->fvf = 2;
            // Rotated view and clip W=2. One world Y unit moves
            // eight pixels right and one world X unit moves eight down.
            t->view[0] = t->view[5] = 0;
            t->view[1] = 0xc0000000;
            t->view[4] = t->projection[15] = 0x40000000;
        }
        const float eq[2][3][4] = {
            {{1,0,0,-.0625f}, {0,-1,0,.3125f}, {-1,1,0,.3125f}},
            {{0,1,0,-.0625f}, {1,0,0,.3125f}, {-1,-1,0,.3125f}}
        };
        clip.planes.mask = 7;
        memcpy(clip.planes.equation, eq[fixed], sizeof eq[fixed]);
        memcpy((BYTE *)m->pages + 0xd21, &clip, sizeof clip);
        for (unsigned i=0; i<16; ++i) memset(plane + i*1024, 0, 16*4);
        assert(point_issue(d, &call) == ND2_OK);
        for (unsigned y=0; y<16; ++y) for (unsigned x=0; x<16; ++x) {
            bool hit = x >= 9 && x < 12 && y >= 6 && x+y <= 18;
            unsigned want = hit ? color[1 + 2*(y>=8)] & 0xffffff : 0;
            assert((plane[y*1024+x] & 0xffffff) == want);
        }
    }
    puts("RS-GPU: DP2 points, four texels, Z, eye distance, scaled clipping and oPts OK");
}
