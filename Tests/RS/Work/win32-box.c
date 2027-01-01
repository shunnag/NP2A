/* Windows 2000 cosmetic rectangles and near misses on screen and DIB.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

typedef struct { int x,y; } Vertex;
API int Rectangle(void *,int,int,int,int);
API int Polygon(void *,const Vertex *,int);
API int Polyline(void *,const Vertex *,int);
API int SetROP2(void *,int);

enum { repeats = 6, stages = 16*repeats, shapes = 12 };

static void paint(void *dc, unsigned stage)
{
    unsigned style = stage/repeats, split = stage%repeats;
    unsigned colour = (0xc38531 + split*0x531197) & 0xffffff;
    int hollow = style==1 || style>=10;
    void *brush = hollow ? GetStockObject(5) : CreateSolidBrush(style==2 ? colour : 0x235ad6);
    void *pen = CreatePen(style==5 ? 5 : style==6 ? 1 : 0,
                          style==3 ? 0 : style==4 ? 3 : 1,colour);
    int saved = SaveDC(dc);
    if (!pen || !brush || !saved || !SelectObject(dc,brush) || !SelectObject(dc,pen) ||
        !PatBlt(dc,0,0,width,height,0x42)) fail(0xe01);
    if (split==2 && !IntersectClipRect(dc,27,13,194,124)) fail(0xe02);
    if (split==3 && (!ExcludeClipRect(dc,19,9,53,105) || !ExcludeClipRect(dc,94,66,221,99))) fail(0xe03);
    if (style==7 && !SetROP2(dc,7)) fail(0xe04); // R2_XORPEN
    static const int sizes[shapes][2] = {
        {33,32}, {32,31}, {2,17}, {19,2}, {35,33}, {14,9},
        {37,11}, {23,23}, {3,34}, {39,3}, {44,27}, {33,36}
    };
    for (int i=0; i<shapes; ++i) {
        int l = 7+(i%4)*58, t = 6+(i/4)*46;
        if (split==1) { l += 3; t += 3; }
        if (split==4) { l += 19; t += 20; }
        if (split==5) { l -= 18; t -= 11; }
        int r = l+sizes[i][0]-1, b = t+sizes[i][1]-1;
        if (style<8) {
            if (!Rectangle(dc,l,t,r+1,b+1)) fail(0xe05);
        } else {
            Vertex corner[4] = {{l,t},{r,t},{r,b},{l,b}}, path[5];
            if (style==12) corner[2].x -= 3;        // Trapezoid
            if (style==13) { corner[2].x = l; corner[3].x = r; } // Crossed
            for (unsigned j=0; j<5; ++j)
                path[j] = corner[(i+(style&1 ? 3*j : j))&3];
            if (!(style<14 ? Polygon(dc,path,4) : Polyline(dc,path,style==15 ? 5 : 4)))
                fail(0xe06);
        }
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(pen) ||
        (!hollow && !DeleteObject(brush))) fail(0xe07);
}

void mainCRTStartup(void)
{
    check_shapes(0x52534258,shapes*stages,stages,repeats,paint);
}
