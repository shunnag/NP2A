// Check wireframe coverage at integer pixel centres and ownership
// of clipped edges, point sizes, depth slope and original winding.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void polygon_draw(ND2 *d)
{
    Machine *m = d->context;
    BYTE *src = (BYTE *)m->pages + ND2_PAGE - 3;
    const unsigned one = 0x3f800000, color = 0xff123456;
    typedef struct { float x,y,z,w; unsigned color; } Screen;
    RS8PointDraw call = {.state={.size=one, .minimum=one, .maximum=0x43800000, .a=one}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=16, .height=16, .vertices=0x4ffd, .fvf=0x44,
        .stride=20, .bytes=80, .count=2, .primitive=RS8_WIRE_FAN,
        .style={.cull=3, .shade=2, .z=1, .write_z=1, .compare_z=8,
                .stage={.color=2, .color1=0, .alpha=2, .alpha1=0}}};
    RS8Transform *t = &model->tl;
    *t = (RS8Transform){.width=16, .height=16, .far_z=one};
    for (unsigned i = 0; i < 4; ++i) t->world[5*i] = t->view[5*i] = t->projection[5*i] = one;
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    Screen square[] = {{2,2,.25f,1,color},{12,2,.25f,1,color},{12,12,.75f,1,color},{2,12,.25f,1,color}};
    memcpy(src, square, sizeof square);
    for (unsigned shade = 1; shade <= 2; ++shade) for (unsigned bits = 0; bits < 16; ++bits) {
        for (unsigned y = 0; y < 16; ++y) memset(plane+1024*y, 0, 64);
        q->style.shade = shade;
        q->index_stride = bits;
        assert(point_issue(d, &call) == ND2_OK);
        for (int y=0; y<16; ++y) for (int x=0; x<16; ++x) {
            unsigned side = y==2 && x>=2 && x<12 ? 1 : x==12 && y>=2 && y<12 ? 2 :
                            y==12 && x>2 && x<=12 ? 4 : x==2 && y>2 && y<=12 ? 8 : 0;
            assert((plane[1024*y+x] & 0xffffff) == ((side & bits) ? 0x123456 : 0));
        }
    }
    q->count = 31;
    assert(point_issue(d, &call) == ND2_INVALID);
    q->count = 1;
    q->primitive = RS8_SINGLE | RS8_FILL_WIRE;
    q->indices = 0x5301;
    q->index_stride = 8;
    unsigned short ix[] = {3,4,5,0x100, 4,6,9,0x700};
    q->start = 0u-3;
    memcpy(m->pages[1]+0x301, ix, sizeof ix);
    for (unsigned y = 0; y < 16; ++y) memset(plane+1024*y, 0, 64);
    q->count = 2;
    assert(point_issue(d, &call) == ND2_INVALID && !plane[2*1024+6]);
    q->count = 1;
    q->style.cull = 2;
    assert(point_issue(d, &call) == ND2_OK && !plane[2*1024+6]);
    q->style.cull = 3;
    assert(point_issue(d, &call) == ND2_OK);
    assert(plane[2*1024+6] && !plane[6*1024+12] && !plane[6*1024+6]);
    // The top edge has constant Z. Slope comes from the source
    // triangle (0.5/10 in Y), even on that edge and its endpoints.
    RS8Output9 output = {.channels=31, .bias=0x3e000000, .slope=0x40200000};
    q->op |= RS8_OUTPUT9;
    q->output = 0x5441;
    memcpy(m->pages[1]+0x441, &output, sizeof output);
    assert(point_issue(d, &call) == ND2_OK);
    assert(d->gpu[ND2_GPU_WORDS + 1024*2 + 6] == 32768);
    q->indices = q->index_stride = q->start = q->output = 0;
    q->op = RS8_DRAW;
    q->primitive = RS8_SINGLE | RS8_FILL_POINT;
    call.state.size = 0x40400000;
    for (unsigned y=0; y<16; ++y) memset(plane+1024*y, 0, 64);
    assert(point_issue(d, &call) == ND2_OK);
    for (int y=0; y<16; ++y) for (int x=0; x<16; ++x) {
        bool lit = (abs(x-2)<=1 && abs(y-2)<=1) ||
                   (abs(x-12)<=1 && (abs(y-2)<=1 || abs(y-12)<=1));
        assert((plane[1024*y+x] & 0xffffff) == (lit ? 0x123456 : 0));
    }
    // Clip the top-left vertex. The new diagonal runs from (8,2)
    // to (2,8). The internal fan diagonal must be invisible as well.
    struct { float x,y,z; unsigned color; } xyz[] = {
        {-.75f,.75f,-.5f,color}, {.75f,.75f,.5f,0xff55aa55}, {-.75f,-.75f,.5f,0xffcc55bb}};
    q->op = RS8_MODEL;
    q->fvf = 0x42;
    q->bytes = sizeof xyz;
    q->stride = sizeof xyz[0];
    q->style.shade = 1;
    memcpy(src, xyz, sizeof xyz);
    for (unsigned mode = 0; mode < 2; ++mode) {
        q->primitive = RS8_SINGLE | (mode ? RS8_FILL_POINT : RS8_FILL_WIRE);
        call.state.size = one;
        for (unsigned y=0; y<16; ++y) memset(plane+1024*y, 0, 64);
        assert(point_issue(d, &call) == ND2_OK);
        for (int y=0; y<16; ++y) for (int x=0; x<16; ++x) {
            bool lit = mode ? (x==14 && y==2) || (x==2 && y==14) :
                (y==2 && x>=8 && x<14) || (x+y==16 && x>2 && x<=14) || (x==2 && y>8 && y<=14);
            assert((plane[1024*y+x] & 0xffffff) == (lit ? 0x123456 : 0));
        }
    }
    puts("RS-GPU polygon fill: 32 fan masks, culling, indices, Z slope, clipped wire and points OK");
    memset(d->gpu, 0, ND2_GPU_BYTES);
}
