/* Pass the six NT5 GDI callbacks through the 32-bit NPDISP protocol.
 * Test fallback separately from the pixel oracle. This needs no guest OS.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "nd2.h"
#include "nd2_modes.h"
#include "nd2_rect.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, COLORADJUSTMENT;
typedef uint32_t DWORD, ULONG, MIX;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG;
typedef void *DHPDEV;
typedef struct { LONG x,y; } POINTL;
typedef struct { LONG left,top,right,bottom; } RECTL;
// Keep the value available to the GDI stubs. Detect a driver read
// even when the operation is subsequently declined without a packet.
typedef union { ULONG iSolidColor, colour[1]; } BRUSHOBJ;
static BOOL unused_brush;
static unsigned brush_index(void) { assert(!unused_brush); return 0; }
typedef struct { ULONG flXlate; ULONG *pulXlate; } XLATEOBJ;
typedef struct { uint8_t op,flags,opacity,alpha; } BLENDFUNCTION;
typedef struct { BLENDFUNCTION BlendFunction; } BLENDOBJ;
typedef struct { LONG x, y; uint16_t r,g,b,a; } TRIVERTEX;
typedef struct { ULONG first, last; } GRADIENT_RECT;
typedef struct { LONG cx, cy; } SIZEL;
typedef struct { void *dhpdev, *hsurf, *pvScan0; ULONG iType,iBitmapFormat; SIZEL sizlBitmap; LONG lDelta; } SURFOBJ;
typedef struct { ULONG *registers; void *surface, *bits, *oval_bitmap; } Display;
typedef struct { ULONG iDComplexity; RECTL rclBounds; } CLIPOBJ;
#define APIENTRY
enum { FALSE, TRUE, DC_TRIVIAL = 0, DC_RECT, DC_COMPLEX = 3, CT_RECTANGLES = 0, CD_ANY = 4,
       STYPE_BITMAP = 0, BMF_1BPP = 1, BMF_8BPP = 3, BMF_32BPP = 6, XO_TRIVIAL = 1, XO_TABLE = 2,
       BLACKONWHITE = 1, WHITEONBLACK = 2, COLORONCOLOR = 3, GRADIENT_FILL_RECT_V = 1 };
enum { W=640, H=480, SW=32, SH=24, GUEST=ND2_PAGE-5, IMAGE=3*ND2_PAGE-11, DATA=4*ND2_PAGE-33 };
static ND2 device;
static ULONG regs[64], before[W*H], dib[SH][SW];
static Display display, *primary;
static int lock, cursor, clips, fallback, requests, bad_source;
static uint8_t ram[6*ND2_PAGE];
static SURFOBJ screen, memory;
static RECTL target, source;
static CLIPOBJ clip;
static BLENDOBJ blend;
static TRIVERTEX vertices[2];
static GRADIENT_RECT mesh;
static BRUSHOBJ pen;
static ULONG colours[256];
static XLATEOBJ table = {XO_TABLE, colours};

#define EngAcquireSemaphore(x) assert((x)++ == 0)
#define EngReleaseSemaphore(x) assert(--(x) == 0)
static BOOL punt(int op, SURFOBJ *dst, CLIPOBJ *c)
{
    assert(!lock && !fallback && dst == &screen && c == &clip);
    assert(!memcmp(before,device.pixels,sizeof(before)));
    fallback = op;
    return FALSE;
}
#define EngStretchBlt(d,s,m,c,x,a,h,t,b,p,i) ((void)(h),(void)(p),punt(2,d,c))
#define EngStretchBltROP(d,s,m,c,x,a,h,t,b,p,i,r,o) ((void)(h),(void)(p),(void)(r),punt(3,d,c))
#define EngLineTo(d,c,b,x,y,u,v,r,m) ((void)(r),punt(4,d,c))
#define EngTransparentBlt(d,s,c,x,t,r,k,u) punt(6,d,c)
#define EngAlphaBlend(d,s,c,x,t,r,b) punt(7,d,c)
#define EngGradientFill(d,c,x,v,n,m,k,b,o,t) ((void)(b),(void)(o),punt(8,d,c))

static void CLIPOBJ_cEnumStart(CLIPOBJ *c, BOOL all, ULONG type, ULONG dir, ULONG max)
{
    assert(lock && c == &clip && !all && !type && dir == CD_ANY && !max);
    cursor = -1;
}
static BOOL CLIPOBJ_bEnum(CLIPOBJ *c, ULONG length, ULONG *data)
{
    assert(c == &clip && length >= 4+sizeof(RECTL));
    if (cursor < 0) { cursor = 0; *data = 0; return TRUE; }
    *data = cursor < clips;
    if (*data) {
        RECTL box = {cursor*7,2,cursor*7+5,21};
        memcpy(data+1,&box,sizeof box);
        cursor++;
    }
    return cursor < clips;
}
#include "../cliplist.h"
#include "../gdi.h"

static uint8_t *page(void *ctx, uint32_t address, bool write)
{
    assert(ctx == ram && !(address % ND2_PAGE) && !write);
    return address < sizeof ram ? ram+address : NULL;
}
static void put(unsigned offset, ULONG value)
{
    nd2_write(&device,ND2_CONTROL+offset,4,value);
}

/* Substitute guest addresses only after identifying each actual argument.
 * Cross a page in the command prefix, SURFOBJ, rectangle and bitmap data. */
#define ID(p) ((ULONG)(uintptr_t)(p))
static int box_error, line_error;
static void wire_rows(GdiPacket *);
static BOOL send_gdi(Display *d, const void *packet, ULONG command)
{
    if (command == 0x11) {
        ULONG q[29+4*MAX_RECTS];
        assert(lock && d == primary);
        memcpy(q,packet,116);
        assert(q[1] == 116 + 16*q[8] && q[1] <= sizeof q && q[2] == command);
        assert(q[3] == 1 && q[4] == 1 && q[13] == 4 && q[24] == 1);
        assert(q[25] == !unused_brush && q[20] == (unused_brush ? 0 : 0x112233));
        memcpy(q,packet,q[1]);
        if (box_error == 1) q[3] = 3;
        if (box_error == 2) q[5] = 1;
        if (box_error == 3) q[13] |= 8;
        if (box_error == 4) q[1]--;
        memcpy(ram+GUEST,q,q[1]);
        requests++;
        put(0x34,GUEST);
        put(0x38,command);
        return nd2_read(&device,ND2_CONTROL+0x3c,4) == ND2_OK;
    }
    assert(lock && d == primary && command == 0x12);
    GdiPacket q = *(const GdiPacket *)packet;
    assert(q.arg[0] == ID(&screen) && q.count <= MAX_RECTS);
    assert(q.size == 156+16*q.count && q.offset == 156);
    if (q.operation == 9 || q.operation == 10) {
        if (q.operation == 10) {
            assert((q.arg[2] != 0) == !unused_brush);
            if (unused_brush) assert(!q.value[4]);
        }
        wire_rows(&q);
    } else if (q.operation == 4) {
        assert(q.arg[1] == (unused_brush ? 0 : ID(&pen)));
        if (unused_brush) assert(!q.value[5]);
        assert(q.value[4] == (q.value[4] & 255)*257);
        if (line_error == 1) q.value[4] = 0x070d;
        if (line_error == 2) q.value[4] ^= 0x010000;
        if (line_error == 3) q.value[4] = 0;
        if (line_error == 4) q.value[4] = 0x1111;
        if (line_error == 5) q.value[4] = 0x07;
        if (line_error == 6) q.surfaces |= 2;
        if (line_error == 7) q.value[5] |= 0x01000000;
        if (line_error == 8) q.arg[1] = 0;
        if (line_error == 9) q.rectangles[1] = q.rectangles[0];
    } else if (q.operation == 8) {
        assert(q.arg[2] == ID(vertices) && q.arg[3] == ID(&mesh));
        memcpy(ram+160,&vertices,sizeof vertices);
        memcpy(ram+240,&mesh,sizeof mesh);
        q.arg[2] = 160; q.arg[3] = 240;
    } else {
        if (q.surfaces & 2) {
            assert(q.arg[1] == ID(&screen));
        } else {
            assert(q.arg[1] == ID(&memory));
            /* Bottom-up SURFOBJ and palette, independent of native pointer size. */
            ULONG surface[13] = {[4]=SW,[5]=SH,[8]=DATA+4*SW*(SH-1),[9]=(ULONG)(-4*SW),[11]=6};
            if (bad_source) {
                surface[8] = sizeof ram - 5*4*SW;
                surface[9] = 4*SW;
            }
            if (memory.iBitmapFormat == BMF_8BPP) {
                assert(q.surfaces == 1 && q.arg[3] == ID(&table));
                ULONG xlate[5] = {0,XO_TABLE,0,256,1081};
                q.arg[3] = 241;
                memcpy(ram+241,xlate,sizeof xlate);
                memcpy(ram+1081,colours,sizeof colours);
                surface[11] = BMF_8BPP;
                for (int y=0; y<SH; ++y) for (int x=0; x<SW; ++x)
                    ram[DATA+4*SW*(SH-y-1)+x] = (uint8_t)(y*SW+x);
            } else {
                assert(q.surfaces == 9);
                if (q.operation == 2 || q.operation == 3) assert(!q.arg[3]);
                for (int i=0; i<SH; i++) memcpy(ram+DATA+4*SW*(SH-i-1),dib[i],4*SW);
            }
            memcpy(ram+IMAGE,surface,sizeof surface);
            q.arg[1] = IMAGE;
        }
        int i = q.operation <= 3 ? 6 : 3;
        assert(q.arg[i] == ID(&target) && q.arg[i+1] == ID(&source));
        q.arg[i] = 2*ND2_PAGE-7; q.arg[i+1] = 40;
        memcpy(ram+q.arg[i],&target,sizeof target);
        memcpy(ram+40,&source,sizeof source);
        if (q.operation == 7) {
            assert(q.arg[5] == ID(&blend));
            memcpy(ram+100,&blend,4);
            q.arg[5] = 100;
        }
    }
    memcpy(ram+GUEST,&q,q.size);
    requests++;
    put(0x34,GUEST);
    put(0x38,command);
    return nd2_read(&device,ND2_CONTROL+0x3c,4) == ND2_OK;
}
#define iSolidColor colour[brush_index()]
#include "../effects.h"
#undef iSolidColor

/* Unhooked bitmap stub. A deliberately asymmetric contour makes any
 * analytic substitute, including a reflected row, fail this test. */
typedef uint16_t USHORT;
typedef ULONG FLONG;
typedef void *HSURF, XFORMOBJ;
typedef struct { ULONG fl; struct { LONG l; } elWidth; } LINEATTRS;
typedef struct { LONG xLeft, yTop, xRight, yBottom; } RECTFX;
typedef struct { ULONG fl, cCurves; RECTFX box; } PATHOBJ;
enum { XRES = W, YRES = H, PO_ELLIPSE = 2, PO_ALL_INTEGERS = 4, BMF_TOPDOWN = 1, BMF_NOZEROINIT = 2 };
static ULONG sample[W*H];
static SURFOBJ scratch = {NULL,NULL,sample,0,6,{W,H},W*4};
static int created, allocations, pinned, sampled, invalid;
enum { PO_BEZIERS = 1 };
static int cubic, double_hit;
static unsigned pen_rop(unsigned mode, unsigned p, unsigned d);
typedef POINTL POINTFIX;
typedef struct { ULONG flags, count; POINTFIX *pptfx; } PATHDATA;
enum { PD_BEGINSUBPATH = 1, PD_ENDSUBPATH = 2, PD_RESETSTYLE = 4, PD_CLOSEFIGURE = 8 };
static PATHDATA record;
static BOOL enumerated, extra_record, split_record;
static unsigned contour_variant;
static void PATHOBJ_vEnumStart(PATHOBJ *p) { assert(!lock && p); enumerated = FALSE; }
static BOOL PATHOBJ_bEnum(PATHOBJ *p, PATHDATA *data)
{
    assert(!lock && p);
    *data = record;
    if (split_record) {
        assert(record.count == 4 && record.pptfx);
        data->count = 2;
        data->flags = enumerated ? PD_ENDSUBPATH | PD_CLOSEFIGURE : PD_BEGINSUBPATH;
        if (enumerated) data->pptfx += 2;
        enumerated = !enumerated;
        return enumerated;
    }
    assert(!enumerated);
    enumerated = TRUE;
    return extra_record;
}
static void PATHOBJ_vGetBounds(PATHOBJ *p, RECTFX *r) { *r = p->box; }
static HSURF EngCreateBitmap(SIZEL size, LONG pitch, ULONG fmt, ULONG flags, void *bits)
{
    assert(!lock && !created && !pinned && size.cx == W && size.cy == H);
    assert(pitch == W*4 && fmt == 6 && flags == (BMF_TOPDOWN|BMF_NOZEROINIT) && !bits);
    if (invalid == 1) return NULL;
    memset(sample,0xa5,sizeof(sample)); // GDI need not initialize scratch memory.
    ++allocations;
    created = 1;
    return &scratch;
}
static SURFOBJ *EngLockSurface(HSURF surface)
{
    assert(!lock && surface == &scratch && created && !pinned);
    if (invalid == 2) return NULL;
    pinned = 1;
    return &scratch;
}
static void EngUnlockSurface(SURFOBJ *surface)
{
    assert(!lock && surface == &scratch && created && pinned);
    pinned = 0;
}
static void EngDeleteSurface(HSURF surface)
{
    assert(!lock && surface == &scratch && created && !pinned);
    created = 0;
}
static BOOL EngStrokeAndFillPath(SURFOBJ *dst, PATHOBJ *p, CLIPOBJ *c, XFORMOBJ *xf, BRUSHOBJ *stroke,
                                 LINEATTRS *attrs, BRUSHOBJ *brush, POINTL *origin, MIX mix, FLONG options)
{
    assert(!lock && !xf && !origin && stroke == &pen && attrs && c == &clip);
    if (dst == &screen) return punt(9, dst, c);
    assert(dst == &scratch && created && pinned && options == (brush ? 1u : 0u));
    assert(!attrs->fl && p->fl == PO_ELLIPSE);
    sampled++;
    ULONG *ptr = sample+(p->box.yTop/16)*W+p->box.xLeft/16;
    if (invalid == 3) return FALSE;
    if (invalid == 4) ptr[-1] = stroke->iSolidColor;
    LONG h = (p->box.yBottom - p->box.yTop)/16 + 1;
    LONG w = (p->box.xRight - p->box.xLeft)/16 + 1;
    for (int y=0; y<h; ++y) {
        if (!y) continue;
        int left = y % 3, right = w-1-y%4;
        for (int x=left; x<=right; ++x) {
            if (x == left || x == right || y == 1) {
                ptr[y*W+x] = pen_rop(mix & 255,stroke->iSolidColor,ptr[y*W+x]);
                if (double_hit && x == 4 && y == 1)
                    ptr[y*W+x] = pen_rop(mix & 255,stroke->iSolidColor,ptr[y*W+x]);
            }
            else if (brush) ptr[y*W+x] = brush->iSolidColor;
        }
    }
    if (invalid == 5) ptr[3*W+5] = 0x746573;
    return TRUE;
}
#define EngStrokePath(d,p,c,x,b,o,a,m) EngStrokeAndFillPath(d,p,c,x,b,a,NULL,o,m,0)
static BOOL EngFillPath(SURFOBJ *dst, PATHOBJ *p, CLIPOBJ *c, BRUSHOBJ *brush,
                        POINTL *origin, MIX mix, FLONG options)
{
    assert(!lock && !origin && brush && c == &clip);
    if (dst == &screen) return punt(9,dst,c);
    assert(dst == &scratch && created && pinned && options == 1);
    sampled++;
    ULONG *ptr = sample+(p->box.yTop/16)*W+p->box.xLeft/16;
    LONG h = (p->box.yBottom - p->box.yTop)/16 + 1;
    LONG w = (p->box.xRight - p->box.xLeft)/16 + 1;
    for (int y=1; y<h; ++y)
        for (int x=1+y%3; x<w-1-y%4; ++x)
            ptr[y*W+x] = pen_rop(mix & 255,brush->iSolidColor,ptr[y*W+x]);
    return TRUE;
}
#define iSolidColor colour[brush_index()]
#include "../oval.h"
#undef iSolidColor

static void wire_rows(GdiPacket *q)
{
    Outline *o = NULL;
    for (int i=0; i<OV_SLOTS; ++i)
        if (ID(outlines[i].rows) == q->arg[1]) o = &outlines[i];
    assert(o && o->state == OV_READY && q->surfaces == 9 && q->value[3] == o->height);
    q->arg[1] = DATA;
    memcpy(ram+DATA, o->rows, o->height*sizeof(Scan));
    if (invalid == 6) { // The last row must be checked before any earlier write.
        Scan last = {0,1,3,OV_LIMIT+1};
        memcpy(ram+DATA+(o->height-1)*sizeof last,&last,sizeof last);
    } else if (invalid == 7) q->arg[1] = sizeof ram - 10;
    else if (invalid == 8) q->value[0] = INT32_MAX;
    else if (invalid == 9) q->value[3] = OV_LIMIT+1;
    else if (invalid == 10) q->value[5] = 0x01000000;
    else if (invalid == 11) q->dstOrigin.x = 1;
    else if (invalid == 12) q->surfaces |= 2;
    else if (invalid == 13) q->value[5] = 0x070d;
    else if (invalid == 14) q->value[5] = 0x010707;
    else if (invalid == 15) q->value[5] = 0;
    else if (invalid == 16) q->value[5] = 0x1111;
    else if (invalid == 17) q->arg[2] = 0;
    else if (invalid == 18) q->rectangles[1] = q->rectangles[0];
    else if (invalid == 19) q->value[4] |= 0x1000000;
}

static unsigned long checked;
static void reset(ULONG complexity)
{
    fallback = requests = bad_source = 0;
    memcpy(device.pixels,before,sizeof before);
    source = (RECTL){0,0,32,16};
    target = (RECTL){3,4,35,20};
    clip = (CLIPOBJ){complexity,{8,7,31,16}};
    clips = 5;
    blend = (BLENDOBJ){{0,0,119,0}};
    mesh = (GRADIENT_RECT){0,1};
    vertices[0] = (TRIVERTEX){3,4,0,0xf000,0,0};
    vertices[1] = (TRIVERTEX){35,20,0x8000,0,0x4000,0};
    pen.iSolidColor = 0x112233;
}
static unsigned mixed(ULONG src, ULONG dest)
{
    unsigned result = 0;
    for (int n=0; n<32; n+=8) {
        unsigned s = src>>n & 255, d = dest>>n & 255;
        unsigned t = blend.BlendFunction.alpha ? 255 - (src>>24) : 255 - blend.BlendFunction.opacity;
        unsigned v = (unsigned)((s*blend.BlendFunction.opacity+d*t)/255.0 + 0.5);
        result |= (v>255 ? 255 : v)<<n;
    }
    return result;
}
static void verify(int op, BOOL same)
{
    assert(!lock && !fallback && requests == 1);
    for (int y=0; y<H; y++) for (int x=0; x<W; x++) {
        int i = y*W+x, a = x-target.left, b = y-target.top;
        ULONG want = before[i];
        BOOL visible = !clip.iDComplexity || (clip.iDComplexity==DC_RECT ?
            (x>=8 && x<31 && y>=7 && y<16) : (x<7*clips && x%7<5 && y>=2 && y<21));
        if (visible && a>=0 && b>=0 && x<target.right && y<target.bottom) {
            int u = (2*a+1)*32/(2*(target.right-target.left));
            int v = (2*b+1)*16/(2*(target.bottom-target.top));
            ULONG c = same ? before[v*W+u] : dib[v][u];
            if (memory.iBitmapFormat == BMF_8BPP) c = colours[(v*SW+u)&255];
            switch (op) {
            case FX_STRETCH: case FX_STRETCH_ROP: want = c; break;
            case FX_ALPHA: want = mixed(c,want); break;
            case FX_TRANSPARENT: if ((c&0xffffff)!=0x30507) want=c&0xffffff; break;
            case FX_LINE: if (b==4) want = pen.iSolidColor; break;
            case FX_GRADIENT: {
                int u8 = same ? 2*b : a;
                want = (4*u8<<16) | (((7680-240*u8)/32)<<8) | (2*u8);
                break;
            }
            default: abort();
            }
        }
        assert(device.pixels[i]==want);
        checked++;
    }
}

static void paint(ULONG complexity)
{
    XLATEOBJ identity = {XO_TRIVIAL,NULL};
    memory.iBitmapFormat = BMF_8BPP;
    reset(complexity);
    target = (RECTL){-4,-3,38,24};
    assert(DrvStretchBlt(&screen,&memory,NULL,&clip,&table,NULL,NULL,&target,&source,NULL,BLACKONWHITE));
    verify(FX_STRETCH,FALSE);
    reset(complexity);
    target = (RECTL){0,0,63,16};
    assert(DrvStretchBltROP(&screen,&memory,NULL,&clip,&table,NULL,NULL,&target,&source,NULL,
                            WHITEONBLACK,NULL,0xcccc));
    verify(FX_STRETCH_ROP,FALSE);
    memory.iBitmapFormat = BMF_32BPP;
    for (int same = 0; same <= 1; same++) {
        SURFOBJ *src = same ? &screen : &memory;
        reset(complexity);
        target = (RECTL){-4,-3,38,24};
        assert(DrvStretchBlt(&screen,src,NULL,&clip,&identity,NULL,NULL,&target,&source,NULL,3));
        verify(FX_STRETCH,same);
        reset(complexity);
        target = (RECTL){2,2,18,10};
        assert(DrvStretchBltROP(&screen,src,NULL,&clip,NULL,NULL,NULL,&target,&source,NULL,3,NULL,0xcccc));
        verify(FX_STRETCH_ROP,same);
        reset(complexity);
        assert(DrvAlphaBlend(&screen,src,&clip,NULL,&target,&source,&blend));
        verify(FX_ALPHA,same);
        reset(complexity);
        blend = (BLENDOBJ){{0,0,255,1}};
        assert(DrvAlphaBlend(&screen,src,&clip,NULL,&target,&source,&blend));
        verify(FX_ALPHA,same);
        reset(complexity);
        assert(DrvTransparentBlt(&screen,src,&clip,NULL,&target,&source,0x30507,0));
        verify(FX_TRANSPARENT,same);
        reset(complexity);
        assert(DrvGradientFill(&screen,&clip,NULL,vertices,2,&mesh,1,&target,NULL,same));
        verify(FX_GRADIENT,same);
    }
    reset(complexity);
    assert(DrvLineTo(&screen,&clip,&pen,3,8,35,8,&target,0x0d0d));
    verify(FX_LINE,0);
}

#define EXPECT_GDI(op,sent,call) do { \
    assert(!(call)); \
    assert(!lock && requests==(sent) && fallback==(op)); \
    reset(DC_TRIVIAL); \
} while (0)
#define STRETCH(src,mask,xlate,adjust,mode) \
    DrvStretchBlt(&screen,src,mask,&clip,xlate,adjust,NULL,&target,&source,NULL,mode)
#define ALPHA() DrvAlphaBlend(&screen,&memory,&clip,NULL,&target,&source,&blend)
static void declined(void)
{
    XLATEOBJ convert = {0};
    COLORADJUSTMENT adjust = {0};
    reset(DC_TRIVIAL);
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,&convert,NULL,3));
    EXPECT_GDI(2,0,STRETCH(&screen,NULL,&table,NULL,3));
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,&table,NULL,3));
    memory.iBitmapFormat = BMF_8BPP;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,NULL,NULL,3));
    EXPECT_GDI(6,0,DrvTransparentBlt(&screen,&memory,&clip,&table,&target,&source,0,0));
    target.right--;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,&table,NULL,1));
    target.bottom--;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,&table,NULL,2));
    target.left = INT32_MAX; target.right = INT32_MIN;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,&table,NULL,1));
    memory.iBitmapFormat = BMF_32BPP;
    EXPECT_GDI(2,0,STRETCH(&memory,&memory,NULL,NULL,3));
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,NULL,&adjust,3));
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,NULL,NULL,4));
    memory.iBitmapFormat = 5;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,NULL,NULL,3));
    memory.iBitmapFormat = 6;
    source.right = -8;
    EXPECT_GDI(2,1,STRETCH(&memory,NULL,NULL,NULL,3));
    bad_source = 1;
    EXPECT_GDI(2,1,STRETCH(&memory,NULL,NULL,NULL,3));
    EXPECT_GDI(3,0,DrvStretchBltROP(&screen,&memory,NULL,&clip,NULL,NULL,NULL,&target,&source,NULL,3,NULL,0x6666));
    EXPECT_GDI(4,1,DrvLineTo(&screen,&clip,&pen,INT32_MIN,0,INT32_MAX,31,NULL,0x0d0d));
    EXPECT_GDI(4,0,DrvLineTo(&screen,&clip,&pen,0,0,10,0,NULL,0x0707));
    PATHOBJ oval = {PO_ELLIPSE, 4, {16, 16, 257, 257}};
    LINEATTRS attrs = {0, {1}};
    // R2_BLACK, R2_NOT, R2_NOP and R2_WHITE ignore the brush.
    static const MIX mixes[] = {0x0101, 0x0606, 0x0b0b, 0x1010};
    unused_brush = TRUE;
    for (unsigned i = 0; i < sizeof mixes / sizeof *mixes; ++i) {
        MIX mix = mixes[i];
        EXPECT_GDI(4,0,DrvLineTo(&screen,&clip,&pen,0,0,10,0,NULL,mix));
        EXPECT_GDI(9,0,DrvFillPath(&screen,&oval,&clip,&pen,NULL,mix,1));
        EXPECT_GDI(9,0,DrvStrokePath(&screen,&oval,&clip,NULL,&pen,NULL,&attrs,mix));
        EXPECT_GDI(9,0,DrvStrokeAndFillPath(&screen,&oval,&clip,NULL,&pen,&attrs,&pen,NULL,mix,1));
    }
    unused_brush = FALSE;
    EXPECT_GDI(6,0,DrvTransparentBlt(&screen,&memory,&clip,NULL,&target,&source,0,1));
    blend.BlendFunction.alpha = 1;
    EXPECT_GDI(7,1,ALPHA());
    source.right++;
    EXPECT_GDI(7,1,ALPHA());
    EXPECT_GDI(8,0,DrvGradientFill(&screen,&clip,NULL,vertices,2,&mesh,1,&target,NULL,2));
    mesh.last = 2;
    EXPECT_GDI(8,1,DrvGradientFill(&screen,&clip,NULL,vertices,2,&mesh,1,&target,NULL,0));
    clip.iDComplexity = DC_COMPLEX; clips = MAX_RECTS+1;
    EXPECT_GDI(7,0,ALPHA());
    clip.iDComplexity = DC_COMPLEX; clips = 0;
    assert(ALPHA() && !requests && !fallback && !lock);
    assert(!memcmp(before,device.pixels,sizeof before));
    regs[10] &= ~0x100u;
    reset(DC_TRIVIAL);
    EXPECT_GDI(7,0,ALPHA());
    regs[10] = 0;
    EXPECT_GDI(2,0,STRETCH(&memory,NULL,NULL,NULL,3));
}

static void draw_oval(int x, int y, int w, int h, int kind, ULONG complexity, int expect, int packets,
                      MIX mix, ULONG colour)
{
    reset(complexity);
    pen.iSolidColor = colour;
    BRUSHOBJ brush = {kind == 1 || kind == 3 ? pen.iSolidColor : 0};
    if (kind == 2 && !pen.iSolidColor) brush.iSolidColor = 1;
    PATHOBJ path = {PO_ELLIPSE, 4, {16*x,16*y,16*(x+w-1)+1,16*(y+h-1)+1}};
    // Supply the points for this call only. Never borrow storage
    // from an earlier rectangle or keep it across a translation.
    LONG l = 16*x, t = 16*y, r = l+16*(w-1), b = t+16*(h-1);
    POINTFIX points[] = {{l,(t+b)/2}, {(l+r)/2,t}, {r,(t+b)/2}, {(l+r)/2,b}};
    record = (PATHDATA){PD_BEGINSUBPATH|PD_ENDSUBPATH|PD_CLOSEFIGURE,4,points};
    if (contour_variant == 1) points[3].x++;
    if (contour_variant == 2) {
        POINTFIX tmp = points[1]; points[1] = points[3]; points[3] = tmp;
    }
    if (contour_variant == 3) record.pptfx = NULL;
    if (contour_variant == 4) record.count = OV_POINTS+1;
    if (contour_variant == 5) record.flags &= ~PD_CLOSEFIGURE;
    if (contour_variant == 6) points[1].y--;
    if (cubic) { path.fl |= PO_BEZIERS; path.cCurves = 5; }
    LINEATTRS attrs = {0,{1}};
    unsigned mode = mix & 255;
    unused_brush = mode == 1 || mode == 6 || mode == 11 || mode == 16;
    BOOL result = kind == 3 ? DrvFillPath(&screen,&path,&clip,&brush,NULL,mix,1) :
                  kind ? DrvStrokeAndFillPath(&screen,&path,&clip,NULL,&pen,&attrs,&brush,NULL,mix,1)
                       : DrvStrokePath(&screen,&path,&clip,NULL,&pen,NULL,&attrs,mix);
    unused_brush = FALSE;
    assert(!enumerated);
    record = (PATHDATA){0};
    if (requests != packets || !!result != expect)
        fprintf(stderr, "ellipse (%d,%d) %dx%d, kind %d, clip %u, error %d, packets %d, result %d\n",
                x,y,w,h,kind,complexity,invalid,requests,result);
    assert(created == !!display.oval_bitmap);
    assert(!pinned && !lock && requests == packets && !!result == expect);
    if (!expect) { assert(fallback == 9); return; }
    assert(!fallback);
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) {
        int a = i-x, b = j-y, n = j*W+i;
        ULONG expected = before[n];
        BOOL visible = !complexity || (complexity == DC_RECT ?
            (i>=8 && i<31 && j>=7 && j<16) : (i<7*clips && i%7<5 && j>=2 && j<21));
        if (visible && b>0 && b<h && a>=b%3 && a<w-b%4) {
            if (kind == 3) {
                if (a > b%3 && a < w-1-b%4) expected = pen_rop(mode,brush.iSolidColor,expected);
            } else if (a == b%3 || a == w-1-b%4 || b == 1) {
                expected = pen_rop(mode,pen.iSolidColor,expected);
                if (double_hit && a == 4 && b == 1) expected = pen_rop(mode,pen.iSolidColor,expected);
            } else if (kind) expected = brush.iSolidColor;
        }
        assert(device.pixels[n] == expected);
    }
}

static void check_oval(int x, int y, int w, int h, int kind, ULONG complexity, int expect, int packets)
{
    draw_oval(x,y,w,h,kind,complexity,expect,packets,0x0d0d,(unsigned)(x+31*y)&0xffffff);
}
static unsigned pen_rop(unsigned mode, unsigned p, unsigned d)
{
    const unsigned results[] = {0, ~(p|d), ~p&d, ~p, p&~d, ~d, p^d, ~(p&d),
                                p&d, ~(p^d), d, ~p|d, p, p|~d, p|d, ~0u};
    return results[mode-1];
}

static void boxes(void)
{
    const unsigned reg = ND2_GPU_FEATURES7 / 4;
    assert(nd2_features7(regs[reg], ND2_BOX_STROKE));
    PATHOBJ path = {PO_ALL_INTEGERS,4,{0}};
    POINTFIX p[4];
    LINEATTRS attrs = {0,{1}};
    const unsigned reg9 = ND2_GPU_FEATURES9 / 4;
    regs[reg9] = nd2_read(&device,ND2_CONTROL+4*reg9,4);
    assert(nd2_features9(regs[reg9], ND2_GDI_BOX_MIX));
    MIX mix = 0;
    #define STROKE() DrvStrokePath(&screen,&path,&clip,NULL,&pen,NULL,&attrs,mix)
    unsigned total = 0;
    // Every start point and both directions. Boundaries are inclusive,
    // and a clip must not add new edges to the original stroke.
    for (unsigned n=0; n<48; ++n) {
        int l = (n&8) ? -7 : 12, t = (n&8) ? -8 : 9, r = 27, b = 15;
        POINTFIX corners[] = {{l*16,t*16},{r*16,t*16},{r*16,b*16},{l*16,b*16}};
        for (int i=0; i<4; ++i) p[i] = corners[(n + (n&4 ? -i : i)) & 3];
        path.fl = n&2 ? PO_ALL_INTEGERS : 0;
        record = (PATHDATA){(n&1) ? 15u : 11u,4,p};
        for (unsigned mode=1; mode<=16; ++mode) {
            reset(n<16 ? DC_TRIVIAL : n<32 ? DC_RECT : DC_COMPLEX);
            mix = mode * 257;
            unused_brush = mode==1 || mode==6 || mode==11 || mode==16;
            device.dirty = false;
            assert(STROKE() && !lock && !fallback && requests == 1 && !enumerated);
            unused_brush = FALSE;
            if (mode==11) assert(!device.dirty);
            for (int y=0; y<H; ++y) for (int x=0; x<W; ++x) {
                unsigned i = y*W+x;
                BOOL visible = n<16 || (n<32 ? (x>=8 && x<31 && y>=7 && y<16)
                                             : (x<7*clips && x%7<5 && y>=2 && y<21));
                BOOL edge = ((x==l || x==r) && y>=t && y<=b) ||
                            ((y==t || y==b) && x>=l && x<=r);
                unsigned expected = visible && edge ? pen_rop(mode,0x112233,before[i]) : before[i];
                assert(device.pixels[i] == expected);
            }
            ++total;
        }
    }
    assert(device.output_calls.accepted == total && !device.output_calls.declined);
    #define MISS(packets) do { reset(DC_RECT); assert(!STROKE() && !lock && !enumerated && \
        requests == (packets) && fallback == 9); } while(0)
    mix = 0x0707;
    regs[reg9] ^= ND2_GDI_BOX_MIX; MISS(0);
    regs[reg9] ^= ND2_GDI_BOX_MIX;
    mix = 0x070d; MISS(0);
    mix = 0x1111; MISS(0);
    mix = 0x0d0d;
    extra_record = 1; MISS(0); extra_record = 0;
    record.flags = 3; MISS(0);
    record.flags = 27; MISS(0); record.flags = 11;
    record.count = 3; MISS(0); record.count = 4;
    record.pptfx = NULL; MISS(0); record.pptfx = p;
    path.fl = 0;
    p[2].x++; MISS(0); p[2].x--;
    // A genuine four-sided rectangle with fractional corners is not
    // covered by the integer transport, even without a flag hint.
    for (int i=0; i<4; ++i) ++p[i].y;
    MISS(0);
    for (int i=0; i<4; ++i) --p[i].y;
    p[3].x += 16; MISS(0); p[3].x -= 16;
    POINTFIX temp = p[0]; p[0] = p[1]; p[1] = temp; MISS(0); p[1] = p[0]; p[0] = temp;
    attrs.fl = 1; MISS(0); attrs.fl = 0;
    attrs.elWidth.l = 2; MISS(0); attrs.elWidth.l = 1;
    path.fl = 12; MISS(0); path.fl = PO_ALL_INTEGERS;
    regs[reg] ^= ND2_BOX_STROKE; MISS(0); regs[reg] ^= ND2_BOX_STROKE;
    for (box_error=1; box_error<=4; ++box_error) MISS(1);
    box_error = 0;
    assert(device.output_calls.declined == 4);
    device.scan_base = W*H*4; MISS(1); device.scan_base = 0;
    put(16,16); put(20,W*2); put(24,ND2_RGB565); MISS(1);
    put(16,32); put(20,W*4); put(24,ND2_XRGB);
    device.effects = false; MISS(1); device.effects = true;
    assert(device.output_calls.accepted == total && device.output_calls.declined == 4);
    #undef MISS
    #undef STROKE
    record = (PATHDATA){0};
    printf("NT5 rectangle strokes: %u pixels, 16 mixes, both windings, clips, rollback and old hosts OK\n", total*W*H);
}

static void ovals(void)
{
    assert(!device.gpu);
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    regs[10] = nd2_read(&device, ND2_CONTROL+0x28, 4); // Re-enable after declined().
    unsigned reg = ND2_GPU_FEATURES7 / 4;
    regs[reg] = nd2_read(&device, ND2_CONTROL+4*reg, 4);
    assert(nd2_features7(regs[reg], ND2_OVAL_ROWS));
    // The miniport sets 0x888 for the ordinary 32-bit desktop. The
    // capability has to survive the transition from pre-mode queries.
    put(24,ND2_XRGB);
    assert(device.state.active == ND2_XRGB && !device.scan_base);
    regs[reg] = nd2_read(&device, ND2_CONTROL+4*reg, 4);
    assert(nd2_features7(regs[reg], ND2_OVAL_ROWS));
    boxes();
    for (int k=0; k<4; ++k) {
        int n = sampled;
        check_oval(3,4,31,20,k,DC_TRIVIAL,0,0);
        check_oval(2,2,31,20,k,DC_RECT,0,0);
        assert(sampled == n);
        check_oval(2,3,31,20,k,DC_TRIVIAL,1,1);
        check_oval(-4,-3,31,20,k,DC_TRIVIAL,1,1);
        check_oval(W-7,H-9,31,20,k,DC_TRIVIAL,1,1);
        check_oval(5,6,31,20,k,DC_RECT,1,1);
        check_oval(6,5,31,20,k,DC_COMPLEX,1,1);
        assert(sampled == n+1);
    }
    // A record boundary can move without changing the shape. The
    // last point can differ by just 1/16, or the winding can change.
    split_record = TRUE;
    check_oval(3,4,31,20,0,DC_TRIVIAL,1,1);
    for (contour_variant = 1; contour_variant <= 2; ++contour_variant)
        check_oval(3,4,31,20,0,DC_TRIVIAL,0,0);
    split_record = FALSE;
    for (contour_variant = 3; contour_variant <= 6; ++contour_variant)
        check_oval(3,4,31,20,0,DC_TRIVIAL,0,0);
    contour_variant = 0;
    // A fill with both flags may also prepare the contour for a
    // subsequent geometric stroke. Leave it to GDI, even on a repeat.
    int n = sampled;
    cubic = 1;
    check_oval(3,4,31,20,3,DC_TRIVIAL,0,0);
    check_oval(5,6,31,20,3,DC_TRIVIAL,0,0);
    assert(sampled == n);
    cubic = 0;
    // A single bitmap was shared by four styles. A concurrent caller
    // borrows it under the lock. The next sample must work without it.
    assert(allocations == 1 && created && display.oval_bitmap == &scratch);
    HSURF prior = display.oval_bitmap;
    display.oval_bitmap = NULL;
    EngDeleteSurface(prior);
    assert(!created);
    for (invalid=1; invalid<=5; ++invalid) {
        check_oval(2,3,31+invalid,20,2,0,0,0);
        check_oval(4,6,31+invalid,20,2,0,0,0);
    }
    for (invalid=6; invalid<=12; ++invalid) check_oval(4,6,31,20,2,0,0,1);
    invalid = 0;
    // The device still advertises the operation while a back buffer is
    // visible. The common GDI gate must punt without touching the front.
    device.scan_base = W*H*4;
    check_oval(5,5,31,20,2,0,0,1);
    device.scan_base = 0;
    put(16,16); put(20,W*2); put(24,ND2_RGB565);
    assert(device.state.active == ND2_RGB565);
    check_oval(5,5,31,20,2,0,0,1);
    put(16,32); put(20,W*4); put(24,1);
    device.effects = false;
    assert(!nd2_features7(nd2_read(&device, ND2_CONTROL+4*reg, 4), ND2_OVAL_ROWS));
    check_oval(5,5,31,20,2,0,0,1);
    device.effects = true;
    regs[reg] ^= ND2_FEATURE_TAG7;
    check_oval(5,5,31,20,2,0,0,0);
    assert(device.gdi_calls[9].accepted == 21 && device.gdi_calls[9].declined == 8);
    puts("NT5 ellipse rows: 6451200 pixels, 4 styles, ordered points, split paths, cubic fallback, late errors and unlocked fallback OK");
}

static void oval_mixes(void)
{
    const unsigned reg = ND2_GPU_FEATURES9 / 4;
    put(24,ND2_XRGB);
    regs[ND2_GPU_FEATURES7/4] = nd2_read(&device,ND2_CONTROL+ND2_GPU_FEATURES7,4);
    unsigned features = nd2_read(&device,ND2_CONTROL+4*reg,4);
    assert(nd2_features9(features, ND2_GDI_OVAL_MIX));
    regs[reg] = features;
    static const ULONG colours[] = {0x112233,0,0xffffff};
    unsigned draws = 0;
    for (int kind=0; kind<=3; kind+=3) for (unsigned mode=1; mode<=16; ++mode)
        for (int i=0; i<3; ++i) {
            memset(outlines,0,sizeof outlines);
            replaceOutline = 0;
            int n = sampled;
            ULONG colour = colours[i];
            MIX mix = mode * 257;
            int identity = !pen_rop(mode,colour,0) && pen_rop(mode,colour,~0u) == ~0u;
            draw_oval(3,4,31,20,kind,DC_TRIVIAL,identity,0,mix,colour);
            assert(sampled == n);
            draw_oval(2,3,31,20,kind,DC_TRIVIAL,1,!identity,mix,colour);
            draw_oval(-4,-3,31,20,kind,DC_TRIVIAL,1,!identity,mix,colour);
            draw_oval(5,6,31,20,kind,DC_RECT,1,!identity,mix,colour);
            draw_oval(6,5,31,20,kind,DC_COMPLEX,1,!identity,mix,colour);
            assert(sampled == n+!identity);
            draws += 4 + identity;
        }

    // The same outline crosses one pixel twice. AND needs the union,
    // XOR needs the odd visits. NAND with a nonuniform pen leaves
    // three distinct values on the sampling bitmap and must punt.
    memset(outlines,0,sizeof outlines);
    replaceOutline = 0;
    double_hit = 1;
    int n = sampled;
    draw_oval(3,4,31,20,0,0,0,0,0x0909,0x112233);
    draw_oval(4,3,31,20,0,0,1,1,0x0909,0x112233);
    draw_oval(4,3,31,20,0,0,0,0,0x0707,0x112233);
    draw_oval(3,4,31,20,0,0,1,1,0x0707,0x112233);
    draw_oval(2,3,31,20,0,0,0,0,0x0808,0x112233);
    draw_oval(3,4,31,20,0,0,0,0,0x0808,0x112233);
    draw_oval(4,5,31,20,0,0,0,0,0x0808,0x224466);
    draw_oval(5,6,31,20,0,0,1,1,0x0808,0);
    draw_oval(5,6,31,20,0,0,1,1,0x0606,0);
    assert(sampled == n+3);

    for (invalid=6; invalid<=19; ++invalid)
        draw_oval(5,4,31,20,0,DC_COMPLEX,0,1,0x0707,0x112233);
    invalid = 0;
    cubic = 1;
    draw_oval(3,4,31,20,0,0,0,0,0x0707,0x112233);
    cubic = 0;
    draw_oval(3,4,31,20,2,0,0,0,0x0707,0x112233);
    regs[reg] = ~0u;
    draw_oval(3,4,31,20,0,0,0,0,0x0707,0x112233);
    regs[reg] = features & ~ND2_GDI_OVAL_MIX;
    draw_oval(3,4,31,20,0,0,0,0,0x0707,0x112233);
    regs[reg] = features;
    device.effects = false;
    assert(!nd2_features9(nd2_read(&device,ND2_CONTROL+4*reg,4), ND2_GDI_OVAL_MIX));
    draw_oval(3,4,31,20,0,0,0,1,0x0707,0x112233);
    device.effects = true;
    draw_oval(3,4,31,20,0,0,1,1,0x0707,0x112233);
    assert(sampled == n+3 && device.gdi_calls[10].declined == 15);
    double_hit = 0;
    printf("NT5 ellipse mixes: %u full-frame checks, 16 ROP2 modes, re-traces and rollback OK\n",draws);
}

static void line_mixes(void)
{
    put(24,ND2_XRGB);
    assert(device.state.active == ND2_XRGB);
    const unsigned reg = ND2_GPU_FEATURES9 / 4;
    unsigned features = nd2_read(&device, ND2_CONTROL+4*reg, 4);
    assert(nd2_features9(features, ND2_GDI_LINE_MIX));
    regs[reg] = features;
    static const ULONG levels[] = {DC_TRIVIAL, DC_RECT, DC_COMPLEX};
    static const int step[][2] = {{32,0}, {0,18}, {16,16}, {32,12}, {10,18}};
    static ULONG want[H*W];
    for (unsigned level=0; level<3; ++level)
        for (unsigned mode=1; mode<=16; ++mode)
            for (unsigned k=0; k<5; ++k) for (int dir=0; dir<4; ++dir) {
                reset(levels[level]);
                int u = step[k][0], v = step[k][1];
                int x0 = 2 + (dir&1 ? u : 0), y0 = 2 + (dir&2 ? v : 0);
                int x1 = 4 + u - x0, y1 = 4 + v - y0;
                int n = u > v ? u : v;
                memcpy(want,before,sizeof want);
                for (int i=0; i<n; ++i) {
                    // Interpolate in absolute coordinates, rounding halves down.
                    int x = (x0*(n-i)+x1*i+(n-1)/2)/n;
                    int y = (y0*(n-i)+y1*i+(n-1)/2)/n;
                    if (level==1 && !(x>=8 && x<31 && y>=7 && y<16)) continue;
                    if (level==2 && !(x<7*clips && x%7<5 && y>=2 && y<21)) continue;
                    want[y*W+x] = pen_rop(mode,pen.iSolidColor,before[y*W+x]);
                }
                unused_brush = mode==1 || mode==6 || mode==11 || mode==16;
                device.dirty = false;
                assert(DrvLineTo(&screen,&clip,&pen,x0,y0,x1,y1,&target,mode*257));
                unused_brush = FALSE;
                assert(!lock && !fallback && requests==1);
                assert(!memcmp(want,device.pixels,sizeof want));
                if (mode==11) assert(!device.dirty);
            }
    reset(DC_TRIVIAL);
    #define LINE(p,m) DrvLineTo(&screen,&clip,p,0,0,34,12,&target,m)
    static const MIX invalid_mix[] = {0,7,0x70707,0x070d,0x1111,0xffff};
    for (unsigned i=0; i<sizeof invalid_mix/sizeof *invalid_mix; ++i)
        EXPECT_GDI(4,0,LINE(&pen,invalid_mix[i]));
    pen.iSolidColor = ~0u;
    EXPECT_GDI(4,0,LINE(&pen,0x0707));
    EXPECT_GDI(4,0,LINE(NULL,0x0707));
    regs[reg] = ~0u;
    EXPECT_GDI(4,0,LINE(&pen,0x0707));
    regs[reg] = features & ~ND2_GDI_LINE_MIX;
    EXPECT_GDI(4,0,LINE(&pen,0x0707));
    regs[reg] = features;
    for (line_error=1; line_error<=9; ++line_error) {
        reset(DC_COMPLEX);
        EXPECT_GDI(4,1,LINE(&pen,0x0707));
    }
    line_error = 0;
    device.effects = false;
    assert(!nd2_features9(nd2_read(&device, ND2_CONTROL+4*reg, 4), ND2_GDI_LINE_MIX));
    EXPECT_GDI(4,1,LINE(&pen,0x0707));
    device.effects = true;
    device.scan_base = W*H*4;
    EXPECT_GDI(4,1,LINE(&pen,0x0707));
    device.scan_base = 0;
    #undef LINE
    puts("NT5 lines: 16 ROP2 modes, 960 clipped draws, stale capabilities and unlocked fallback OK");
}

int main(void)
{
    assert(nd2_create(&device,page,ram));
    device.track_gdi = true;
    put(8,W); put(12,H); put(16,32); put(20,W*4); put(24,1);
    regs[10] = nd2_read(&device,ND2_CONTROL+0x28,4);
    display = (Display){regs,&device,device.pixels,NULL};
    primary = &display;
    screen = (SURFOBJ){primary,&device,device.pixels,0,6,{W,H},W*4};
    memory = (SURFOBJ){NULL,dib,dib,0,6,{SW,SH},SW*4};
    for (int i=0; i<W*H; i++)
        before[i] = i%7 ? 0xd0000000u|((i*1234567u)&0x7f7f7f) : 0x80030507u;
    for (int y=0; y<SH; y++) for (int x=0; x<SW; x++)
        dib[y][x] = (3*x+y)%5 ? 0x80000000u|(x<<16)|(y<<8)|(x+y) : 0x80030507u;
    for (unsigned i=0; i<256; ++i) colours[i] = (i*0x196857u+113)&0xffffffu;
    paint(DC_TRIVIAL);
    paint(DC_RECT);
    paint(DC_COMPLEX);
    declined();
    // An Eng* fallback with no command must not count as a host decline.
    static const unsigned accepted[] = {0,0,9,9,3,0,6,12,6};
    static const unsigned rejected[] = {0,0,2,0,1,0,0,2,1};
    for (unsigned i = 0; i < 9; ++i) {
        assert(device.gdi_calls[i].accepted == accepted[i]);
        assert(device.gdi_calls[i].declined == rejected[i]);
    }
    ovals();
    oval_mixes();
    line_mixes();
    nd2_destroy(&device);
    assert(!device.gdi_calls[FX_ALPHA].accepted && !device.gdi_calls[FX_STRETCH].declined);
    printf("NT5 GDI: %lu pixels, six callbacks, overlapping and bottom-up sources, fallback OK\n", checked);
}
