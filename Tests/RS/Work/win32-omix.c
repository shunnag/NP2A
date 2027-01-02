/* Compare all GDI ROP2 choices for filled and hollow ellipses.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

API int SetROP2(void *, int);
API int SetGraphicsMode(void *, int);
API int SetArcDirection(void *, int);
API int SetWorldTransform(void *, const float *);

enum { variants = 6, repeats = 2*variants, overview = 16*repeats,
       calls = overview*8*(1+2+2+3) + 16*8 };
_Static_assert(overview/repeats < 32, "one failure bit per mode plus the overview");

static void shape(void *dc, int x, int y, int w, int h)
{
    if (!Ellipse(dc,x,y,x+w,y+h)) fail(0xf41);
}

static void paint(void *dc, unsigned stage)
{
    static const int sizes[8][2] = {
        {22,6}, {21,21}, {22,22}, {3,24}, {24,3}, {15,18}, {23,10}, {9,23}
    };
    int saved = SaveDC(dc);
    unsigned v = stage%variants, filled = (stage/variants)&1;
    unsigned colour = v==4 ? 0 : v==5 ? 0xffffff : 0xf76d23;
    void *ground = CreateSolidBrush(0x8124ab);
    void *brush = CreateSolidBrush(colour), *pen = CreatePen(0,1,colour);
    void *hollow = GetStockObject(5), *none = GetStockObject(8);
    if (!saved || !ground || !brush || !pen || !hollow || !none ||
        !SelectObject(dc,ground) || !PatBlt(dc,0,0,width,height,patcopy)) fail(0xf42);
    if (stage == overview) {
        // Each pair shows the same mix on the contour and on the solid.
        for (int i=0; i<16; ++i) {
            if (!SetROP2(dc,i+1)) fail(0xf43);
            for (int j=0; j<8; ++j) {
                if (!SelectObject(dc,j&1 ? brush : hollow) || !SelectObject(dc,j&1 ? none : pen))
                    fail(0xf44);
                shape(dc,5+j*28,4+i*8,22,6);
            }
        }
    } else {
        if (!SelectObject(dc,filled ? brush : hollow) || !SelectObject(dc,filled ? none : pen) ||
            !SetROP2(dc,1+stage/repeats)) fail(0xf45);
        if (v==1 && !IntersectClipRect(dc,14,10,212,121)) fail(0xf46);
        if (v==2 && (ExcludeClipRect(dc,29,12,103,92)!=3 ||
                     ExcludeClipRect(dc,141,40,207,111)!=3)) fail(0xf47);
        if (v==3 && !SetArcDirection(dc,2)) fail(0xf48);
        if (v>=4) {
            static const float mirror[2][6] = {
                {-1,0,0,1,width-1,0}, {1,0,0,-1,0,height-1}
            };
            if (!SetGraphicsMode(dc,2) || !SetWorldTransform(dc,mirror[v-4])) fail(0xf49);
        }
        for (int i=0; i<8; ++i) {
            int x=5+i*28, w=sizes[i][0], h=sizes[i][1];
            if (v>=4) { --w; --h; } // GM_ADVANCED includes both edges.
            // Single, translated overlap, exact retrace twice, then three times.
            shape(dc,x,4,w,h);
            shape(dc,x,38,w,h);
            shape(dc,x+2,41,w,h);
            for (int n=0; n<2; ++n) shape(dc,x,72,w,h);
            for (int n=0; n<3; ++n) shape(dc,x,106,w,h);
        }
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(ground) ||
        !DeleteObject(pen) || !DeleteObject(brush)) fail(0xf4a);
}

void mainCRTStartup(void)
{
    check_shapes(0x52534f4d,calls,overview+1,repeats,paint);
}
