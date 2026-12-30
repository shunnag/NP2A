// Line coverage in every octant, indexed strips and model clipping.
// Exercise the command, including an unaligned cross-page first vertex.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Independent reference. Clip a unit pixel in double precision against
// the four sides of the segment, then evaluate the shoelace formula.
static double line_box_area(int ax, int ay, int bx, int by, int x, int y)
{
    double dx = bx-ax, dy = by-ay, len = hypot(dx,dy);
    if (!len) return 0;
    typedef struct { double x, y; } Point;
    Point p[2][12] = {{{-.5,-.5},{.5,-.5},{.5,.5},{-.5,.5}}};
    double nx = dx/len, ny = dy/len;
    double left = ((x-ax)*nx + (y-ay)*ny) / 256.;
    double cross = ((y-ay)*nx - (x-ax)*ny) / 256.;
    double planes[4][3] = {
        {nx,ny,left}, {-nx,-ny,len/256.-left},
        {-ny,nx,.5+cross}, {ny,-nx,.5-cross}
    };
    unsigned n = 4;
    for (unsigned j=0; j<4 && n; ++j) {
        double *e = planes[j];
        Point *in = p[j&1], *out = p[1-(j&1)];
        unsigned m = 0;
        for (unsigned k=0; k<n; ++k) {
            Point a=in[k], b=in[(k+1)%n];
            double h=e[0]*a.x+e[1]*a.y+e[2], q=e[0]*b.x+e[1]*b.y+e[2];
            if (h >= 0) out[m++]=a;
            if ((h < 0) != (q < 0)) {
                double t=h/(h-q);
                out[m++]=(Point){a.x+t*(b.x-a.x), a.y+t*(b.y-a.y)};
            }
        }
        assert(m <= 8);
        n=m;
    }
    double area = 0;
    for (unsigned i=0; i<n; ++i) {
        Point a=p[0][i], b=p[0][(i+1)%n];
        area+=a.x*b.y-b.x*a.y;
    }
    return .5*area;
}

static void line_corners(void)
{
    static const int v[][2]={{1,1},{12,45},{64,64},{128,3},{211,115},{256,100},
        {299,220},{387,2},{701,701},{1024,291},{148,1453},{9783,913},
        {131071,56536},{521324,185667},{300899,317827},{262144,265429},{189846,89434}};
    unsigned count = 0;
    for (unsigned i=0; i<sizeof v/sizeof *v; ++i)
    for (unsigned dir=0; dir<8; ++dir)
    for (int x=-256; x<=256; x+=32) for (int y=-256; y<=256; y+=32)
    for (int end=0; end<=2; ++end) {
        int dx=v[i][dir&1]*(dir&2?-1:1), dy=v[i][1-(dir&1)]*(dir&4?-1:1);
        int ax=x-end*dx/2, ay=y-end*dy/2;
        int bx=ax+dx, by=ay+dy;
        int tx=(int)round(256.*dx/hypot(dx,dy)), ty=(int)round(256.*dy/hypot(dx,dy));
        RS8SmoothLine hit=rs8_smooth_line(ax+2*ty-tx,ay-2*tx-ty,bx+2*ty+tx,by-2*tx+ty,
                                          ax-2*ty-tx,ay+2*tx-ty,0,0);
        double ref=line_box_area(ax,ay,bx,by,0,0);
        assert(fabs(hit.alpha-ref) <= .5/256.+1.e-6);
        ++count;
    }
    printf("RS-GPU smooth lines: %u areas within half a coverage step\n",count);
}

static void line_draw(ND2 *d)
{
    line_corners();
    Machine *m = d->context;
    BYTE *src = (BYTE *)m->pages + ND2_PAGE - 3;
    const unsigned one = 0x3f800000;
    typedef struct { float x,y,z,w; unsigned color; } Screen;
    RS8PointDraw call = {0};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.version=RS8_VERSION_XRGB, .size=sizeof *q, .cards=1,
        .op=RS8_DRAW, .width=16, .height=16, .vertices=0x4ffd, .fvf=0x44,
        .stride=20, .bytes=40, .count=1, .primitive=RS8_LINES,
        .style={.cull=2, .shade=2, .z=1, .write_z=1, .compare_z=8,
                .stage={.color=2, .color1=0, .alpha=2, .alpha1=0}}};
    RS8Transform *t = &model->tl;
    *t = (RS8Transform){.width=16, .height=16, .far_z=one};
    for (unsigned i = 0; i < 4; ++i) t->world[5*i] = t->view[5*i] = t->projection[5*i] = one;
    unsigned *plane = (unsigned *)d->gpu + ND2_GPU_WORDS;
    const unsigned c = 0xff123456;
    // Single-sample line alpha. An axis-aligned segment has
    // analytically known pixel areas, including fractional end caps.
    for (unsigned direction = 0; direction < 4; ++direction)
    for (int a = 0; a <= 3; ++a) for (int b = 0; b <= 3; ++b) {
        RS8Packet save = *q;
        q->style.blend = 1;
        q->style.source = 5;
        q->style.destination = 6;
        q->primitive = (direction & 2 ? RS8_LINES_LAST : RS8_LINES) | RS8_LINE_AA;
        float start = 3.f + .25f*a, end = 11.f + .25f*b, cross = 6.f + .25f*b;
        Screen ends[] = {{start,cross,.25f,1,0xffffffffu},{end,cross,.25f,1,0xffffffffu}};
        if (direction & 1) for (int i = 0; i < 2; ++i) {
            float x=ends[i].x;
            ends[i].x = ends[i].y;
            ends[i].y = x;
        }
        if (direction & 2) {
            Screen swap = ends[0]; ends[0] = ends[1]; ends[1] = swap;
        }
        memcpy(src, ends, sizeof ends);
        for (int y = 0; y < 16; ++y) {
            memset(plane+1024*y, 0, 64);
            memset(d->gpu+ND2_GPU_WORDS+1024*y, 0xff, 32);
        }
        assert(point_issue(d, &call) == ND2_OK);
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
            float u = direction & 1 ? y : x, v = direction & 1 ? x : y;
            float area = fmaxf(0, fminf(u+.5f,end) - fmaxf(u-.5f,start)) * fmaxf(0,1.f-fabsf(v-cross));
            unsigned actual = plane[1024*y+x] & 0xffffff;
            unsigned want = (unsigned)(255.f*area+.5f) * 0x10101;
            if (actual != want) fprintf(stderr, "smooth %u (%d,%d) at %d,%d got=%x want=%x\n",
                                        direction,a,b,x,y,actual,want);
            assert(actual == want);
            assert(d->gpu[ND2_GPU_WORDS+1024*y+x] == (area > 0.f ? 16384 : 65535));
        }
        *q = save;
    }
    // Across the 45-degree centreline two uncovered right triangles
    // leave area 1-(1-1/sqrt(2))^2. The adjacent pixels each have
    // area 1/4. Check the 8-bit result in both orders, with neither
    // gaps nor double blending at the generated diagonal.
    for (unsigned direction=0; direction<4; ++direction) {
        RS8Packet save = *q;
        q->style.blend = 1; q->style.source = 5; q->style.destination = 6;
        q->primitive = RS8_LINES | RS8_LINE_AA;
        Screen ends[] = {{2,2,.25f,1,0xffffffffu}, {12,12,.25f,1,0xffffffffu}};
        if (direction & 1) { ends[0].y=12; ends[1].y=2; }
        if (direction & 2) { Screen tmp=ends[0]; ends[0]=ends[1]; ends[1]=tmp; }
        memcpy(src, ends, sizeof ends);
        for (int y=0; y<16; ++y) memset(plane+1024*y, 0, 64);
        assert(point_issue(d, &call) == ND2_OK);
        for (int x=4; x<=10; ++x) for (int y=0; y<16; ++y) {
            int r = abs(y - (direction & 1 ? 14-x : x));
            unsigned want = r == 0 ? 0xe9e9e9 : r == 1 ? 0x404040 : 0;
            assert((plane[1024*y+x] & 0xffffff) == want);
        }
        q->primitive = RS8_POINTS | RS8_LINE_AA;
        assert(point_issue(d, &call) == ND2_INVALID);
        q->primitive = RS8_LINES;
        q->style.cull = RS8_SMOOTH_CULL;
        assert(point_issue(d, &call) == ND2_UNSUPPORTED);
        *q = save;
    }
    // Integer centres. A half-way minor coordinate selects the smaller
    // ordinate, including when traversing the segment in reverse.
    for (int dx = -6; dx <= 6; ++dx) for (int dy = -6; dy <= 6; ++dy)
    for (int last = 0; last <= 1; ++last) {
        q->primitive = last ? RS8_LINES_LAST : RS8_LINES;
        Screen ends[] = {{7,7,.25f,1,c}, {7+dx,7+dy,.25f,1,c}};
        memcpy(src, ends, sizeof ends);
        unsigned expected[16][16] = {0};
        int n = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
        for (int i = 0; i < n+last; ++i) {
            int x = n ? (2*(7*n+i*dx)+n-1)/(2*n) : 7;
            int y = n ? (2*(7*n+i*dy)+n-1)/(2*n) : 7;
            expected[y][x] = c & 0xffffff;
        }
        for (int y = 0; y < 16; ++y) memset(plane+1024*y, 0, 64);
        assert(point_issue(d, &call) == ND2_OK);
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) {
            unsigned value = plane[1024*y+x] & 0xffffff;
            if (value != expected[y][x])
                fprintf(stderr, "line %d,%d last=%d pixel %d,%d got=%x want=%x\n",
                        dx,dy,last,x,y,value,expected[y][x]);
            assert(value == expected[y][x]);
            if (value) assert(d->gpu[ND2_GPU_WORDS+1024*y+x] == 16384);
        }
    }
    // Independent diamond walk, coordinates in quarter-pixels. Every
    // boundary is x+y or x-y = integer. Twice the product of the two
    // deltas visits both the crossings and an interior sample between
    // each pair, without any floating-point rounding.
    for (int a = 0; a < 16; ++a) for (int dx = -9; dx <= 9; ++dx)
    for (int dy = -9; dy <= 9; ++dy) for (int last = 0; last < 2; ++last) {
        int x0 = 28 + a%4, y0 = 28 + a/4;
        int u = abs(dx+dy), v = abs(dy-dx);
        int n = 2*(u ? u : 1)*(v ? v : 1);
        unsigned char expected[16][16] = {0};
        for (int i = 0; i <= n; ++i) {
            int px = n*x0 + i*dx, py = n*y0 + i*dy;
            int x = (px+2*n-1)/(4*n), y = (py+2*n-1)/(4*n);
            int rx = px-4*n*x, ry = py-4*n*y;
            int d = abs(rx)+abs(ry);
            if (d < 2*n || (d == 2*n && (ry > 0 || (ry == 0 && abs(dy) > abs(dx)))))
                expected[y][x] = i < n || last;
        }
        q->primitive = last ? RS8_LINES_LAST : RS8_LINES;
        Screen ends[] = {{x0*.25f,y0*.25f,.25f,1,c},{(x0+dx)*.25f,(y0+dy)*.25f,.25f,1,c}};
        memcpy(src, ends, sizeof ends);
        for (int y = 3; y < 13; ++y) memset(plane+1024*y, 0, 64);
        assert(point_issue(d, &call) == ND2_OK);
        for (int y = 3; y < 13; ++y) for (int x = 3; x < 13; ++x) {
            bool hit = (plane[1024*y+x] & 0xffffff) != 0;
            if (hit != expected[y][x])
                fprintf(stderr, "quarter line %d,%d step %d,%d last=%d pixel %d,%d got=%u want=%u\n",
                        x0,y0,dx,dy,last,x,y,hit,expected[y][x]);
            assert(hit == expected[y][x]);
        }
    }
    Screen strip[] = {{2,3,.5f,1,c},{9,3,.5f,1,0xff102030},{9,11,.5f,1,0xff204060}};
    memcpy(src, strip, sizeof strip);
    q->bytes = sizeof strip;
    q->count = 2;
    q->style.shade = 1;
    q->style.cull = 3;
    q->indices = 0x5301;
    for (unsigned step = 2; step <= 4; step += 2) {
        q->primitive = RS8_LINE_STRIP;
        q->index_stride = step;
        unsigned first = step == 4 ? RS8_INDEX32_VERTICES - 3 : 3;
        q->start = 0u - first;
        uint32_t order[] = {first, first+1, first+3, first+2};
        for (unsigned i = 0; i < 4; ++i) memcpy(m->pages[1]+0x301+i*step, order+i, step);
        for (unsigned i = 0; i < 16; ++i) memset(plane+1024*i, 0, 64);
        assert(point_issue(d, &call) == ND2_INVALID);
        assert(!plane[1024*3+4]);
        order[2] = first+2;
        memcpy(m->pages[1]+0x301+2*step, order+2, step);
        assert(point_issue(d, &call) == ND2_OK);
        for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x)
            assert((plane[1024*y+x] & 0xffffff) == (y==3 && x>=2 && x<9 ? 0x123456 :
                    x==9 && y>=3 && y<11 ? 0x102030 : 0));
        q->primitive = RS8_LINES;
        q->index_stride = 2;
        assert(point_issue(d, &call) == ND2_INVALID);
        q->index_stride = 2*step;
        assert(point_issue(d, &call) == ND2_OK);
    }
    q->start = q->indices = q->index_stride = 0;
    assert(point_issue(d, &call) == ND2_INVALID);
    q->count = 1;
    // Only the right half survives z >= 0. The first vertex still
    // supplies the flat colour after clipping.
    struct { float x,y,z; unsigned color; } xyz[] = {{-.75f,0,-.5f,c},{.75f,0,.5f,0xffaa5500}};
    memcpy(src, xyz, sizeof xyz);
    q->op = RS8_MODEL;
    q->fvf = 0x42;
    q->bytes = sizeof xyz;
    q->stride = sizeof xyz[0];
    q->primitive = RS8_LINES_LAST;
    for (unsigned i = 0; i < 16; ++i) memset(plane+1024*i, 0, 64);
    assert(point_issue(d, &call) == ND2_OK);
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x)
        assert((plane[1024*y+x] & 0xffffff) == (y==8 && x>=8 && x<=14 ? 0x123456 : 0));
    // Intersect the near plane with an independent user cut from the
    // opposite direction. Bias must not shift line depth.
    RS8OutputClip9 cut = {.state={.output={.channels=31, .bias=0x3f000000}}, .planes={.mask=1}};
    cut.planes.equation[0][0] = 0xbf800000;
    cut.planes.equation[0][3] = 0x3e800000; // x <= 1/4
    q->op |= RS8_USER_CLIP | RS8_OUTPUT9;
    q->output = 0x5301;
    memcpy(m->pages[1]+0x301, &cut, sizeof cut);
    memset(plane+8*1024, 0, 64);
    assert(point_issue(d, &call) == ND2_OK);
    for (unsigned x = 0; x < 16; ++x)
        assert((plane[1024*8+x] & 0xffffff) == (x>=8 && x<=10 ? 0x123456 : 0));
    assert(d->gpu[ND2_GPU_WORDS + 1024*8 + 8] == 0);

    // Use a reversed segment with unequal W. Excluding x=2 must not
    // move the u=.5 transition from x=5, even under a scissor.
    struct { float x,y,z,rw,u,v; } tv[] = {{10,5,.25f,1,1,0},{2,5,.25f,.5f,0,0}};
    unsigned tex[] = {0xff20ff80,0xffff2040};
    memcpy(d->pixels + XPDM_HEAP/4, tex, sizeof tex);
    memcpy(src, tv, sizeof tv);
    q->op = RS8_DRAW | RS8_SCISSOR;
    q->left = 1; q->right = 9; q->top = 5; q->bottom = 6;
    q->primitive = RS8_LINES;
    q->style.shade = 2;
    q->fvf = 0x104;
    q->stride = sizeof tv[0];
    q->bytes = sizeof tv;
    q->style.stage = (RS8Stage){.color=2, .color1=2, .alpha=2, .alpha1=2,
                                 .u=3, .v=3, .min=1, .mag=1, .mip=1};
    q->image = (RS8Image){.width=2,.height=1,.levels=1,.format=RS8_8888,.offset={XPDM_HEAP},.pitch={8}};
    memset(plane+5*1024, 0, 64);
    assert(point_issue(d, &call) == ND2_OK);
    for (unsigned x = 0; x < 16; ++x)
        assert((plane[1024*5+x] & 0xffffff) == (x>2 && x<9 ? tex[x>=5] & 0xffffff : 0));
    // Turning on an always-passing alpha test must never move the
    // stripes. The two padded faces only bound possible coverage.
    RS8Packet saved_line = *q;
    q->right = 12;
    q->style.blend = 1;
    q->style.source = 2;
    q->style.destination = 1;
    q->style.compare = 8;
    q->primitive = RS8_LINES_LAST | RS8_LINE_AA;
    q->image.width = 8;
    q->image.pitch[0] = 32;
    tv[1].rw = 1;
    unsigned stripe[8];
    for (unsigned i=0; i<8; ++i) stripe[i]=0xff000000 | (i+1)*0x10101;
    memcpy(d->pixels+XPDM_HEAP/4, stripe, sizeof stripe);
    memcpy(src,tv,sizeof tv);
    for (unsigned test=0; test<2; ++test) {
        q->style.test = test;
        memset(plane+5*1024, 0, 64);
        assert(point_issue(d,&call) == ND2_OK);
        for (unsigned x=2; x<=10; ++x) {
            unsigned actual=plane[1024*5+x]&0xffffff;
            unsigned wanted=stripe[x<10?x-2:7]&0xffffff;
            if (actual != wanted) fprintf(stderr,"stripe x=%u test=%u got=%x want=%x\n",x,test,actual,wanted);
            assert(actual == wanted);
        }
    }
    // Eight texels over four pixels need level 1. Including the
    // two end pads in the slope would select level 0 instead.
    q->style.test = 0;
    q->style.stage.mip = 2;
    q->image.levels = 2;
    q->image.pitch[1] = 16;
    q->image.offset[1] = XPDM_HEAP+32;
    for (unsigned i=0; i<4; ++i) d->pixels[XPDM_HEAP/4+8+i]=0xffff0044u;
    tv[0].x = 6;
    memcpy(src,tv,sizeof tv);
    memset(plane+5*1024, 0, 64);
    assert(point_issue(d,&call) == ND2_OK);
    for (unsigned x=2; x<=6; ++x)
        assert((plane[1024*5+x]&0xffffff) == 0xff0044);
    *q = saved_line;
    tv[1].rw = 0;
    memcpy(src, tv, sizeof tv);
    assert(point_issue(d, &call) == ND2_INVALID);
    // A hundred full-screen diagonals fill only one sample per
    // column each. The triangle bounding rectangles are not the work
    // performed by the scan converter.
    q->op = RS8_DRAW;
    q->fvf = 0x44;
    q->width = t->width = 1024;
    q->height = t->height = 768;
    q->style.stage = (RS8Stage){.color=2, .alpha=2};
    q->image = (RS8Image){0};
    q->stride = sizeof(Screen);
    q->bytes = 2*q->stride;
    q->indices = 0x5301;
    q->index_stride = 4;
    q->count = 100;
    plane[0] = plane[1024*767+1023] = 0;
    Screen diag[] = {{0,0,.25f,1,c},{1023,767,.25f,1,c}};
    memcpy(src, diag, sizeof diag);
    for (unsigned i=0; i<100; ++i) {
        unsigned short pair[] = {0,1};
        memcpy(m->pages[1]+0x301+i*4, pair, sizeof pair);
    }
    assert(point_issue(d, &call) == ND2_OK);
    assert((plane[0] & 0xffffff) == 0x123456 && !plane[1024*767+1023]);
    puts("RS-GPU lines: 338 integer and 11552 fractional cases, indices, Z, clip, scissor and perspective UV OK");
    memset(d->gpu, 0, ND2_GPU_BYTES);
}
