// Oversized Glide 2 utility primitives must not invalidate their batch.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL clip_test, clip_scissor;
API(void, guDrawTriangleWithClip, const Vertex2 *, const Vertex2 *, const Vertex2 *);
#ifdef CHECK_EARLY
API(void, guDrawPolygonVertexListWithClip, int, const Vertex2 *);
#endif

static unsigned clip_reference(unsigned x, unsigned y, BOOL z)
{
    unsigned color = 0;
    if (!clip_scissor || (x>=6 && x<30 && y>=5 && y<21)) {
        if (x<4 || (x>=56 && x<60)) color=0x07e0;
        if (x>=8 && x<16) color=0xf800;
        if (x>=24 && x<32) color=0x001f;
        if (x>=48 && x<52) color=0x07ff;
        if (x>=32 && x<48) {
            // The top intersections have red 0 and 32. Split the
            // remaining quad along (32,0)-(48,48), then evaluate
            // the two planes at pixel centers.
            unsigned dx=2*(x-32)+1, dy=2*y+1;
            unsigned red=dx+(dy<3*dx ? dy : 3*dx);
            color=(red>>3)<<11;
            if (z) return 4096;
        }
    }
    return z ? (color ? 4096 : 65535) : color;
}

static void clip_marker(unsigned x)
{
    Vertex2 p=ordered_vertex(x,0);
    p.r=p.b=0;
    Vertex2 q=p, r=p, s=p;
    q.x=s.x=x+4;
    r.y=s.y=AA_HEIGHT;
    grDrawTriangle(&p,&q,&r);
    grDrawTriangle(&r,&q,&s);
}

static BOOL check_clip(unsigned width, unsigned height)
{
    BYTE initial[512];
    grGlideGetState(initial);
    grDitherMode(0);
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    for (unsigned pass=0; pass<2; ++pass) {
#ifdef CHECK_EARLY
        stage=44+pass;
#else
        step=pass ? "Clip window" : "Clip screen";
#endif
        clip_scissor=pass;
        grClipWindow(0,0,width,height);
        grBufferClear(0,0,65535);
        if (pass) grClipWindow(6,5,30,21);
        clip_marker(0);
        // The red triangle's right edge stays between x=15.5 and
        // 16.5 throughout the readback. The blue quad crosses both
        // horizontal screen boundaries, with no vertices inside.
        Vertex2 a=ordered_vertex(8,-16384);
        a.g=a.b=0;
        Vertex2 b=a, c=a;
        b.x=24;
        c.y=16384;
        guDrawTriangleWithClip(&a,&b,&c);
        a=ordered_vertex(24,-16384);
        a.r=a.g=0;
        Vertex2 quad[4]={a,a,a,a};
        quad[1].x=quad[2].x=32;
        quad[2].y=quad[3].y=16384;
        guDrawPolygonVertexListWithClip(4,quad);
        // Only the bottom-right vertex is red. Fanning before
        // clipping would keep the original, higher diagonal.
        for (unsigned i=0; i<4; ++i) {
            quad[i].x=i==1 || i==2 ? 48 : 32;
            quad[i].y=i<2 ? -16 : 48;
            quad[i].b=0;
        }
        quad[2].r=128;
        guDrawPolygonVertexListWithClip(4,quad);
        // Both edges round back onto pixel centers in 12.4 format.
        for (unsigned i=0; i<4; ++i) {
            quad[i]=ordered_vertex(i==1 || i==2 ? 52.515625f : 48.515625f,i<2 ? -1 : 33);
            quad[i].r=0;
        }
        guDrawPolygonVertexListWithClip(4,quad);
        clip_marker(56);
        if (!check_tile(BACK,clip_reference) || !check_tile(AUX_BUFFER,clip_reference)) return FALSE;
    }
    grGlideSetState(initial);
    return TRUE;
}
