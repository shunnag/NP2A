/* Compare all sixteen mixes on cosmetic GDI rectangles. Check closed
 * polygons, repeated edges, clipped corners and a final screen sample.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

typedef struct { int x,y; } Vertex;
API int Rectangle(void *,int,int,int,int);
API int Polygon(void *,const Vertex *,int);
API int SetROP2(void *,int);

enum { variants = 6, overview = 16*variants, boxes = 32, calls = overview*boxes*3 + 16*8 };

static void outline(void *dc, int l, int t, int w, int h, int method)
{
    if (!method) {
        if (!Rectangle(dc,l,t,l+w,t+h)) fail(0xf31);
        return;
    }
    int r = l+w-1, b = t+h-1;
    Vertex corners[4] = {{l,t},{r,t},{r,b},{l,b}}, p[4];
    for (int i=0; i<4; ++i) p[i] = corners[(method+(method&4 ? 3*i : i))&3];
    if (!Polygon(dc,p,4)) fail(0xf32);
}

static void paint(void *dc, unsigned stage)
{
    int saved = SaveDC(dc);
    void *ground = CreateSolidBrush(0x8124ab), *pen = CreatePen(0,1,0xf76d23);
    if (!saved || !ground || !pen || !SelectObject(dc,ground) || !SelectObject(dc,pen) ||
        !PatBlt(dc,0,0,width,height,patcopy) || !SelectObject(dc,GetStockObject(5)))
        fail(0xf33);
    if (stage == overview) {
        for (int i=0; i<16; ++i) {
            if (!SetROP2(dc,i+1)) fail(0xf34);
            for (int j=0; j<8; ++j)
                outline(dc,5+28*j,4+8*i,22,6,j&1 ? 8+((i+j)&7) : 0);
        }
    } else {
        int v = stage%variants;
        if (!SetROP2(dc,1+stage/variants)) fail(0xf35);
        if (v==1 && !IntersectClipRect(dc,13,9,217,132)) fail(0xf36);
        if (v==2 && (ExcludeClipRect(dc,31,11,107,91)!=3 ||
                     ExcludeClipRect(dc,140,42,208,114)!=3)) fail(0xf37);
        for (int i=0; i<boxes; ++i) {
            int l=5+i%8*28, t=4+i/8*34;
            int w=21-i%7, h=24-i%5;
            if (v==3) { l-=12; t-=14; }
            if (v==4) { l+=18; t+=16; }
            if (v==5) { w=i&1 ? 2 : 3; h=i&1 ? 3 : 19; }
            // The second outline crosses the first. The third retraces
            // one edge so a double application of XOR cannot go unnoticed.
            outline(dc,l,t,w,h,0);
            outline(dc,l+4,t+4,w,h,8+(i&7));
            outline(dc,l,t+3,w,h,8+((i+4)&7));
        }
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(pen) ||
        !DeleteObject(ground)) fail(0xf38);
}

void mainCRTStartup(void)
{
    check_shapes(0x5253424d,calls,overview+1,variants,paint);
}
