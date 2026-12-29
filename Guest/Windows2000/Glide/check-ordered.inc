// Public Glide calls only. Check an entire tile and the untouched
// border in both the RGB565 back buffer and the 16-bit depth plane.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL ordered_test;
API(void, grErrorSetCallback, void (__cdecl *)(const char *, BOOL));
#ifndef RS_GLIDE3
API(void, grResetTriStats, void);
API(void, grTriStats, unsigned *, unsigned *);
#endif

static unsigned error_count;
static BOOL board_error;
static void __cdecl on_board_error(const char *message, BOOL fatal)
{
    if (++error_count != 1) return;
    board_error = message && *message && fatal;
    // A bad selection in the handler itself must not recurse.
    grSstSelect(-1);
    grSstSelect(0);
}

static BOOL check_callback(void)
{
#ifdef RS_GLIDE3
    if (!grGetProcAddress("grErrorSetCallback")) return FALSE;
#endif
    grErrorSetCallback(on_board_error);
    grSstSelect(0);
    if (error_count) return FALSE;
    grSstSelect(1);
    grErrorSetCallback(NULL);
    grSstSelect(1);
    grSstSelect(0);
    return board_error && error_count == 1;
}

static BOOL reset_stats(void)
{
#ifdef RS_GLIDE3
    return grReset(0x21);
#else
    grResetTriStats();
    return TRUE;
#endif
}

static BOOL check_stats(unsigned processed, unsigned drawn)
{
#ifdef RS_GLIDE3
    int p = -1, d = -1;
    if (grGet(0x1f, sizeof p, &p) != sizeof p ||
        grGet(0x20, sizeof d, &d) != sizeof d) return FALSE;
    return (unsigned)p == processed && (unsigned)d == drawn;
#else
    unsigned p = ~0u, d = ~0u;
    grTriStats(&p, &d);
    return p == processed && d == drawn;
#endif
}

enum { AA_WIDTH=64, AA_HEIGHT=32 };
static WORD aa_pixels[AA_HEIGHT][AA_WIDTH+1];
API(void, grDitherMode, unsigned);
API(void, grCullMode, unsigned);
API(void, grAADrawTriangle, const void *, const void *, const void *, BOOL, BOOL, BOOL);
#ifdef RS_GLIDE3
API(void, grDrawPoint, const void *);
API(void, grDrawLine, const void *, const void *);
#else
API(void, grAADrawPoint, const Vertex2 *);
API(void, grAADrawLine, const Vertex2 *, const Vertex2 *);
API(void, grAADrawPolygon, int, const int *, const Vertex2 *);
API(void, grAADrawPolygonVertexList, int, const Vertex2 *);
API(void, guAADrawTriangleWithClip, const Vertex2 *, const Vertex2 *, const Vertex2 *);
#endif
#ifdef CHECK_EARLY
API(void, grDepthBufferMode, unsigned);
API(void, grDepthBufferFunction, unsigned);
API(void, grDepthMask, BOOL);
API(void, grColorCombine, unsigned, unsigned, unsigned, unsigned, BOOL);
API(void, grAlphaCombine, unsigned, unsigned, unsigned, unsigned, BOOL);
#endif

static Vertex2 ordered_vertex(float x, float y)
{
    return (Vertex2){.x=x, .y=y, .r=255, .g=255, .b=255, .ooz=4096, .oow=1, .a=128};
}

static unsigned ordered_gray(unsigned a)
{
    return (a>>3)*0x801 + (a>>2)*32;
}

static unsigned ordered_reference(unsigned x, unsigned y, BOOL z)
{
    if (x>=3 && x<5 && y>=3 && y<5) return z ? 4096 : 0x4208;
    // A line with varying opacity. The upper and right bands reach
    // half the far endpoint alpha halfway along the line. The other
    // bands stay at half the near endpoint alpha up to that point.
    if (x>=8 && x<16 && y>=3 && y<5) {
        unsigned a = 40 + 16*(x-8);
        if (y==3) a = x<12 ? a : 96;
        else a = x<12 ? 32 : a-64;
        return z ? 4096 : ordered_gray(a);
    }
    if (x>=19 && x<21 && y>=1 && y<7) {
        unsigned a = 40 + 16*(y-1);
        if (x==20) a = y<4 ? a : 80;
        else a = y<4 ? 32 : a-48;
        return z ? 4096 : ordered_gray(a);
    }
    // Glide samples at (x+.5,y+.5). The bottom-right diagonal is open.
    if (x>=4 && y>=12 && x+y+1<26) return z ? 4096 : 0x8410;
    if (x>=4 && x<14 && y==11) return z ? 65535 : 0x4208;
    for (unsigned a=20; a<=34; a+=14) {
        if (x>=a && x<a+8 && y>=12 && y<20) return z ? 4096 : 0x8410;
#ifndef RS_GLIDE3
        if (((x==a-1 || x==a+8) && y>=12 && y<20) ||
            (x>=a && x<a+8 && (y==11 || y==20))) return z ? 65535 : 0x4208;
#endif
    }
#ifdef RS_GLIDE3
    // Shared-edge arrays (including continuations) stay unfiltered.
    if (((x>=25 && x<31) || (x>=33 && x<39)) && y>=1 && y<7) return z ? 4096 : 0x8410;
    // The independent triangle array does use all three edge strips.
    if (x>=42 && y>=2 && x+y<=49) return z ? 4096 : 0x8410;
    if (x>=42 && x<48 && (y==1 || x+y==50)) return z ? 65535 : 0x2104;
    if (x==41 && y>=2 && y<8) return z ? 65535 : 0x4208;
    // Selective smoothing must leave all other primitives alone.
    if ((x==54 || (x>=57 && x<63)) && y==4) return z ? 4096 : 0x8410;
    if (x>=12 && y>=25 && x+y<42) return z ? 4096 : 0x8410;
#endif
    if (x>=48 && y>=12 && x+y<=67) return z ? 4096 : 0x8410;
    if (x>=48 && x<56 && (y==11 || x+y==68)) return z ? 65535 : 0x2104;
    if (x==47 && y>=12 && y<20) return z ? 65535 : 0x4208;
    // The sloping side has no samples on the edge. Only the top
    // border is smoothed. Its first half retains half the A alpha.
    if (x>=30 && y>=25 && x-30+4*(y-25)<=13)
        return z ? 4096 : ordered_gray(68 + 8*(x-30));
    if (x>=30 && x<46 && y==24)
        return z ? 65535 : ordered_gray(x<38 ? 32 : 36 + 8*(x-38));
    // A final unfiltered triangle after all of the translucent edges.
    if (x>=56 && y>=24 && x+y+1<86) return z ? 4096 : 0x8410;
    return z ? 65535 : 0;
}

static BOOL check_tile(unsigned buffer, unsigned (*expected)(unsigned, unsigned, BOOL))
{
    for (unsigned y=0; y<AA_HEIGHT; ++y)
        for (unsigned x=0; x<=AA_WIDTH; ++x) aa_pixels[y][x] = 0x5aa5;
#ifdef CHECK_EARLY
    if (!grLfbGetReadPtr(buffer)) return FALSE;
    guFbReadRegion(0,0,AA_WIDTH,AA_HEIGHT,aa_pixels,sizeof aa_pixels[0]);
#else
    if (!grLfbReadRegion(buffer,0,0,AA_WIDTH,AA_HEIGHT,sizeof aa_pixels[0],aa_pixels)) return FALSE;
#endif
    for (unsigned y=0; y<AA_HEIGHT; ++y) {
        if (aa_pixels[y][AA_WIDTH]!=0x5aa5) return FALSE;
        for (unsigned x=0; x<AA_WIDTH; ++x) {
            unsigned color = expected(x,y,buffer==AUX_BUFFER);
            if (color!=aa_pixels[y][x]) {
                actual = aa_pixels[y][x];
#ifdef CHECK_EARLY
                px=x; py=y;
#else
                failed_x=x; failed_y=y; wanted=color;
#endif
                return FALSE;
            }
            ++samples;
        }
    }
    return TRUE;
}

// Physical winding alternates across each row, starting clockwise.
// The four rows use upper / lower origins, each with negative then
// positive area culled. The final pair always has culling disabled.
static unsigned cull_reference(unsigned x, unsigned y, BOOL z)
{
    static const unsigned visible[4] = {0xd5,0xea,0xea,0xd5};
    unsigned column=x/8, group=column/2;
    BOOL keep=(visible[y/8] >> column) & 1;
    x%=8;
    y%=8;
    if (keep && x>=(group==2 ? 2u : 1u) && y>=1 && x+y<=7)
        return z ? 4096 : 0x8410;
    if (keep && group==1 && !y && x>=1 && x<=6 && !z) return 0x4208;
    return z ? 65535 : 0;
}

static BOOL check_cull(unsigned height)
{
    grBufferClear(0,0,65535);
#ifdef CHECK_EARLY
    stage=49;
#else
    step="Reset triangle statistics";
#endif
    if (!reset_stats() || !check_stats(0,0)) return FALSE;
    for (unsigned row=0; row<4; ++row) {
        BOOL lower=row>=2;
        unsigned y=row*8, top=lower ? height-y-8 : y;
        for (unsigned col=0; col<8; ++col) {
            unsigned x=col*8, group=col/2;
            // Set four of the rectangles before changing the origin,
            // including a partially clipped triangle in each row.
            grSstOrigin(col & 1 ? lower : !lower);
            grClipWindow(x+(group==2 ? 2 : 0),top,x+8,top+8);
            grSstOrigin(lower);
            grCullMode(group==3 ? 0 : 1+(row&1));
            float start=lower ? height-y-1 : y+1;
            Vertex2 a=ordered_vertex(x+1,start), b=a, c=a;
            b.x+=6.25f;
            c.y+=lower ? -6.25f : 6.25f;
            BOOL reverse=col&1;
            const Vertex2 *p=reverse ? &c : &b, *q=reverse ? &b : &c;
            if (group==1) {
                // The band stays on the outside of the upper edge.
                grAADrawTriangle(&a,p,q,!reverse,FALSE,reverse);
            } else if (group==2) {
#ifdef RS_GLIDE3
                const Vertex2 *v[]={&a,p,q};
                grDrawVertexArray(6,3,v);
#else
                // The left clip plane cuts both vertical-edge vertices.
                guDrawTriangleWithClip(&a,p,q);
#endif
            } else grDrawTriangle(&a,p,q);
        }
    }
    grSstOrigin(0);
#ifdef CHECK_EARLY
    stage=47;
#else
    step="Cull RGB";
#endif
    if (!check_tile(BACK,cull_reference)) return FALSE;
#ifdef CHECK_EARLY
    stage=48;
#else
    step="Cull depth";
#endif
    return check_tile(AUX_BUFFER,cull_reference);
}

static unsigned origin_reference(unsigned x, unsigned y, BOOL z)
{
    if (x>=3 && x<23 && y>=4 && y<17) return z ? 0x2157 : 0xffff;
    if (x>=34 && x<59 && y>=8 && y<24) return z ? 0x4276 : 0xffff;
    return z ? 65535 : 0;
}

static BOOL check_ordered(unsigned height)
{
    BYTE initial[512];
    grGlideGetState(initial);
    grDitherMode(0);
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    grBufferClear(0,0,65535);
#ifdef CHECK_EARLY
    stage=54;
#else
    step="Clip after origin change";
#endif
    grClipWindow(3,height-17,23,height-4);
    grSstOrigin(1);
    grSstOrigin(1);
    grBufferClear(0xffffffff,0,0x2157);
    grClipWindow(34,8,59,24);
    grSstOrigin(0);
    grSstOrigin(0);
    grBufferClear(0xffffffff,0,0x4276);
    if (!check_tile(BACK,origin_reference) || !check_tile(AUX_BUFFER,origin_reference)) return FALSE;
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grBufferClear(0,0,65535);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    grAlphaBlendFunction(1,5,4,0);

    Vertex2 a=ordered_vertex(4,4), b=ordered_vertex(8,4), c=ordered_vertex(16,4);
    Vertex2 d=ordered_vertex(20,7), e=ordered_vertex(20,1);
    b.a=64; c.a=192;
    d.a=160; e.a=64;
#ifdef RS_GLIDE3
    if (!grGetProcAddress("grAADrawTriangle")) return FALSE;
    grEnable(1);
    grDisable(0x10002); // Smooth points only after restoring state.
    grDisable(0x10003);
    grGlideGetState(saved);
    grDisable(1);
    grGlideSetState(saved);
    grDrawPoint(&a);
    Vertex2 u=ordered_vertex(12,25), v=ordered_vertex(18,25), w=ordered_vertex(12,31);
    grDrawTriangle(&u,&v,&w);
    grDisable(0x10001);
    grEnable(0x10002);
    u=ordered_vertex(54,4);
    grDrawPoint(&u);
    grDrawLine(&b,&c);
    const Vertex2 *line[] = {&d,&e};
    grDrawVertexArray(2,2,line);
    grDisable(1);
    grEnable(0x10003);
    u=ordered_vertex(57,4.5f); v=ordered_vertex(63,4.5f);
    grDrawLine(&u,&v);
    Vertex2 tri[] = {ordered_vertex(42,2.25f),ordered_vertex(48,2.25f),ordered_vertex(42,8.25f)};
    grDrawVertexArrayContiguous(6,3,tri,sizeof tri[0]);
    grDisable(1);
#else
    grAADrawPoint(&a);
    grAADrawLine(&b,&c);
    grAADrawLine(&d,&e);
#endif
    a=ordered_vertex(4,12); b=ordered_vertex(14,12); c=ordered_vertex(4,22);
    grCullMode(2);
    grAADrawTriangle(&a,&b,&c,TRUE,TRUE,TRUE);
    grCullMode(0);
    grAADrawTriangle(&a,&b,&c,TRUE,FALSE,FALSE);
    Vertex2 p[4] = {ordered_vertex(20,12),ordered_vertex(28,12),ordered_vertex(28,20),ordered_vertex(20,20)};
#ifdef RS_GLIDE3
    grEnable(1);
    grDrawVertexArrayContiguous(3,4,p,sizeof p[0]);
#else
    grAADrawPolygonVertexList(4,p);
#endif
    for (unsigned i=0; i<4; ++i) p[i].x+=14;
#ifdef RS_GLIDE3
    const Vertex2 *polygon[] = {p,p+3,p+2,p+1};
    grDrawVertexArray(3,4,polygon);
    Vertex2 tile[] = {ordered_vertex(25,1),ordered_vertex(31,1),ordered_vertex(31,7),ordered_vertex(25,7)};
    const Vertex2 *strip[] = {tile,tile+1,tile+3,tile+2};
    grDrawVertexArray(4,3,strip);
    grDrawVertexArray(7,1,strip+3);
    for (unsigned i=0; i<4; ++i) tile[i].x+=8;
    grDrawVertexArrayContiguous(5,3,tile,sizeof tile[0]);
    grDrawVertexArrayContiguous(8,1,tile+3,sizeof tile[0]);
#else
    static const int indices[] = {0,3,2,1};
    grAADrawPolygon(4,indices,p);
#endif
    a=ordered_vertex(48,12.25f); b=ordered_vertex(56,12.25f); c=ordered_vertex(48,20.25f);
#ifdef RS_GLIDE3
    grDrawTriangle(&a,&b,&c);
#else
    guAADrawTriangleWithClip(&a,&b,&c);
#endif
    a=ordered_vertex(30,25); b=ordered_vertex(46,25); c=ordered_vertex(30,29);
    a.a=c.a=64; b.a=192;
    grAADrawTriangle(&a,&b,&c,TRUE,FALSE,FALSE);
    a=ordered_vertex(56,24); b=ordered_vertex(62,24); c=ordered_vertex(56,30);
    grAADrawTriangle(&a,&b,&c,FALSE,FALSE,FALSE);
#ifdef RS_GLIDE3
    grDisable(1);
#endif
#ifdef CHECK_EARLY
    stage=41;
#else
    step="Ordered AA RGB";
#endif
    if (!check_tile(BACK, ordered_reference)) return FALSE;
#ifdef CHECK_EARLY
    stage=42;
#else
    step="Ordered AA depth";
#endif
    if (!check_tile(AUX_BUFFER, ordered_reference) || !check_cull(height)) return FALSE;
#ifdef CHECK_EARLY
    stage=50;
#else
    step="Triangle statistics";
#endif
    // Five of eight triangles per row survive. Reads and a state
    // restore must leave the counters alone.
    if (!check_stats(32,20)) return FALSE;
    grDrawTriangle(&a,&a,&a);
    if (!check_stats(33,20)) return FALSE;
    grGlideSetState(initial);
    return check_stats(33,20) && reset_stats() && check_stats(0,0);
}
