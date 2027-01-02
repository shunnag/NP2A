/* Pass the NT5 text callback through a 32-bit guest address space to
 * the real host decoder. No installed font or Windows SDK required.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "nd2.h"
#include "nd2_modes.h"
#include "nd2_rect.h"
#include <stdlib.h>
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef int BOOL;
typedef uint32_t ULONG, MIX;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG;
typedef int64_t LONGLONG;
typedef void *DHPDEV;
typedef struct { LONG x,y; } POINTL;
typedef struct { LONG left,top,right,bottom; } RECTL;
typedef struct { ULONG hg, pgdf; POINTL ptl; } GLYPHPOS;
typedef struct { POINTL origin, size; uint8_t aj[2]; } GLYPHBITS;
typedef struct { ULONG flAccel, cGlyphs, ulCharInc; GLYPHPOS *pgp; } STROBJ;
typedef struct { ULONG flFontType; } FONTOBJ;
// Keep the value available to the GDI stubs. Detect a driver read
// even when the operation is subsequently declined without a packet.
typedef union { ULONG iSolidColor, colour[1]; } BRUSHOBJ;
static BOOL unused_brush;
static unsigned brush_index(void) { assert(!unused_brush); return 0; }
typedef struct { void *dhpdev, *hsurf, *pvScan0; } SURFOBJ;
typedef struct { ULONG *registers; void *surface, *bits; } Display;
typedef struct { ULONG iDComplexity; RECTL rclBounds; } CLIPOBJ;
#define APIENTRY
enum { FALSE, TRUE, DC_TRIVIAL = 0, DC_RECT, DC_COMPLEX = 3, CT_RECTANGLES = 0, CD_ANY = 4,
       SO_HORIZONTAL = 2, SO_VERTICAL = 4, SO_REVERSED = 8, SO_DXDY = 1024,
       FO_TYPE_RASTER = 1, FO_GRAY16 = 0x10000, FO_CLEARTYPE_X = 0x10000000, FO_CLEARTYPE_Y = 0x20000000 };
enum { BASE = ND2_PAGE - 3, OPAQUE = 3*ND2_PAGE-6, DEF = 4*ND2_PAGE-2, GLYPH = 5*ND2_PAGE-17,
       FG = 0x123456, BG = 0xabcdef, KEEP = 0x998877, MIX_COPY = 0x0d0d };
static ND2 device;
static ULONG regs[64];
static Display display, *primary;
static int lock, fallback, requests, pos, batches, limit;
static unsigned width = 640;
static GLYPHPOS input[257];
static RECTL opaque = {1,1,32,32};
static uint8_t ram[ND2_PAGE*8];
#define EngAcquireSemaphore(x) assert((x)++ == 0)
#define EngReleaseSemaphore(x) assert(--(x) == 0)
static void STROBJ_vEnumStart(STROBJ *s)
{
    assert(!s->pgp);
    pos = 0;
}
static BOOL STROBJ_bEnum(STROBJ *s, ULONG *count, GLYPHPOS **batch)
{
    assert(lock && !s->pgp && !pos);
    pos++;
    *batch = input;
    *count = s->cGlyphs - !!batches;
    return batches;
}
static BOOL EngTextOut(SURFOBJ *dst, STROBJ *s, FONTOBJ *font, CLIPOBJ *clip,
                       RECTL *extra, RECTL *bg, BRUSHOBJ *fore, BRUSHOBJ *back, POINTL *origin, MIX mix)
{
    (void)dst; (void)font; (void)clip; (void)extra; (void)bg;
    (void)fore; (void)back; (void)origin; (void)mix;
    assert(!lock && (s->pgp || !pos));
    fallback++;
    return FALSE;
}
static int cursor;
static void CLIPOBJ_cEnumStart(CLIPOBJ *c, BOOL all, ULONG type, ULONG direction, ULONG max)
{
    assert(lock && c->iDComplexity == DC_COMPLEX && !all && !type && direction == CD_ANY && !max);
    cursor = -1;
}
static BOOL CLIPOBJ_bEnum(CLIPOBJ *c, ULONG length, ULONG *data)
{
    (void)c;
    assert(length >= 4 + 8*sizeof(RECTL));
    if (cursor < 0 || limit < 0) { cursor = 0; *data = 0; return TRUE; }
    *data = 0;
    while (cursor < limit && *data < 8) {
        RECTL box = {4*cursor,0,4*cursor+3,32};
        memcpy((uint8_t *)(data+1)+(*data)++*sizeof(box), &box, sizeof(box));
        cursor++;
    }
    return cursor < limit;
}
#include "../cliplist.h"

static unsigned reads[8];
static uint8_t *page(void *ctx, uint32_t address, bool writing)
{
    assert(ctx == ram && !(address % ND2_PAGE) && !writing);
    if (address >= sizeof ram) return NULL;
    ++reads[address / ND2_PAGE];
    return ram+address;
}
static void put(unsigned offset, ULONG value)
{
    nd2_write(&device, ND2_CONTROL+offset, 4, value);
}
static BOOL send_gdi(Display *d, const void *p, ULONG command)
{
    assert(lock && d == primary && command == 0x12);
    const ULONG *q = p;
    assert(q[1] <= OPAQUE-BASE);
    memcpy(ram+BASE,p,q[1]);
    if (q[20]) {
        assert(q[20] == (ULONG)(uintptr_t)&opaque);
        ULONG addr = OPAQUE;
        memcpy(ram+BASE+80,&addr,4);
        memcpy(ram+addr,&opaque,sizeof(opaque));
    }
    assert(q[26] == (ULONG)(uintptr_t)input && q[32] == ND2_TEXT_POSITIONED && q[37] <= 256);
    ULONG addr = ND2_PAGE*7-5;
    memcpy(ram+BASE+104,&addr,4);
    memcpy(ram+addr,input,q[37]*sizeof(*input));
    requests++;
    put(0x34,BASE);
    put(0x38,command);
    return nd2_read(&device, ND2_CONTROL+0x3c, 4) == ND2_OK;
}
#define iSolidColor colour[brush_index()]
#include "../text.h"
#undef iSolidColor

static SURFOBJ screen;
static STROBJ run;
static FONTOBJ font = {FO_TYPE_RASTER};
static BRUSHOBJ fg = {FG}, bg = {BG};
static CLIPOBJ clip = {DC_TRIVIAL,{4,3,19,20}};

static BOOL paint(RECTL *extra, RECTL *fill, MIX mix)
{
    return DrvTextOut(&screen,&run,&font,&clip,extra,fill,&fg,&bg,NULL,mix);
}

static void clear(void)
{
    for (unsigned i = 0; i < width*35; ++i) device.pixels[i] = KEEP;
    pos = 0;
    fallback = requests = 0;
}

/* A 5x2 glyph offset by (-2,-1). The last three padding bits must
 * never be visible. Derive the reference positions independently. */
static unsigned check_positions(void)
{
    unsigned checked = 0;
    int clips[] = {DC_TRIVIAL, DC_RECT, DC_COMPLEX};
    for (int direct = 0; direct < 2; ++direct)
    for (int kind = 0; kind < 3; ++kind)
    for (int fill = 0; fill < 2; ++fill)
    for (int direction = 0; direction < 5; ++direction)
    for (int step = 0; step <= (direction ? 1 : 0); ++step) {
        clear();
        clip.iDComplexity = clips[kind];
        limit = 64;
        BOOL horizontal = direction == 1 || direction == 2;
        BOOL vertical = direction == 3 || direction == 4;
        int sign = direction && !(direction & 1) ? -1 : 1;
        run = (STROBJ){(horizontal ? SO_HORIZONTAL : vertical ? SO_VERTICAL : 0) |
                      (sign < 0 ? SO_REVERSED : 0), 4, step ? 6 : 0, direct ? input : NULL};
        POINTL origins[4];
        for (int i = 0; i < 4; ++i) {
            int d = step ? 6*i : i*5+(i&1);
            int x = vertical ? 10 : sign < 0 ? 19-d : 1+d;
            int y = horizontal ? 11 : sign < 0 ? 19-d : 1+d;
            origins[i] = (POINTL){x,y};
            input[i] = (GLYPHPOS){(ULONG)i,DEF,{i && (vertical || step) ? INT32_MAX : x,
                                                i && (horizontal || step) ? INT32_MIN : y}};
        }
        GLYPHPOS original[4];
        memcpy(original,input,sizeof original);
        assert(paint(NULL,fill ? &opaque : NULL,MIX_COPY));
        assert(!fallback && !lock && requests == 1 && !memcmp(original,input,sizeof original));
        for (int y = 0; y < 35; ++y) for (int x = 0; x < (int)width; ++x) {
            ULONG expect = KEEP;
            if (!kind || (kind == 1 ? x >= 4 && x < 19 && y >= 3 && y < 20 :
                          x < 256 && (x&3) != 3 && y < 32)) {
                if (fill && x && x < 32 && y && y < 32) expect = BG;
                for (int i = 0; i < 4; ++i) {
                    int u = x - origins[i].x + 2, v = y - origins[i].y + 1;
                    if (u >= 0 && u < 5 && v >= 0 && v < 2 && (u&1) == v) expect = FG;
                }
            }
            assert(device.pixels[width*y+x] == expect);
            checked++;
        }
    }
    return checked;
}

static void declined(RECTL *extra, MIX mix, int submitted)
{
    clear();
    assert(!paint(extra,&opaque,mix));
    assert(fallback == 1 && requests == submitted && !lock);
    for (unsigned i = 0; i < width*35; ++i) assert(device.pixels[i] == KEEP);
}

static void check_repeated(const GLYPHBITS *first)
{
    // GLYPH ends on page 5. No other part of this request uses that page.
    clip.iDComplexity = DC_TRIVIAL;
    run = (STROBJ){SO_HORIZONTAL,256,1,input};
    for (unsigned i = 0; i < run.cGlyphs; ++i) input[i] = (GLYPHPOS){9,DEF,{8,4}};
    clear();
    memset(reads, 0, sizeof reads);
    assert(paint(NULL,&opaque,MIX_COPY) && !fallback && reads[5] == 1);
    for (unsigned x = 6; x < 266; ++x) assert(device.pixels[3*width+x] == FG);

    // One handle, two definitions in the same cache slot. A changed
    // bitmap at the old address must also be read on the next request.
    ULONG second = GLYPH+64;
    memcpy(ram+DEF+8,&second,4);
    memcpy(ram+second,first,sizeof *first);
    ram[GLYPH+16] = 0x50;
    run.cGlyphs = 6;
    run.ulCharInc = 8;
    input[2].pgdf = input[3].pgdf = DEF+8;
    clear();
    assert(paint(NULL,NULL,MIX_COPY) && !fallback);
    for (unsigned i = 0; i < run.cGlyphs; ++i) {
        unsigned x = 6 + 8*i;
        BOOL original = i == 2 || i == 3;
        assert(device.pixels[3*width+x] == (original ? FG : KEEP));
        assert(device.pixels[3*width+x+1] == (original ? KEEP : FG));
    }
    // Losing access to a later definition leaves the whole string untouched.
    second = sizeof ram - 1;
    memcpy(ram+DEF+8,&second,4);
    declined(NULL,MIX_COPY,1);

    // The 1 MiB work limit still applies to repeated glyphs.
    ULONG large = 4*ND2_PAGE+64;
    GLYPHBITS huge = {{0,0},{256,256},{0x80,0}};
    memset(ram+large,0,16+8192);
    memcpy(ram+large,&huge,sizeof huge);
    memcpy(ram+DEF,&large,4);
    run.cGlyphs = 129;
    input[2].pgdf = input[3].pgdf = DEF;
    declined(NULL,MIX_COPY,1);
    ULONG restore = GLYPH;
    memcpy(ram+DEF,&restore,4);
    memcpy(ram+GLYPH,first,sizeof *first);
}

// Compare each bit individually, including the unused end of a row.
// Every pair of first and last bit positions occurs for every byte span.
static unsigned check_text_edges(const GLYPHBITS *restore)
{
    unsigned checked = 0;
    clear();
    run = (STROBJ){0,1,0,input};
    input[0] = (GLYPHPOS){7,DEF,{0,4}};
    clip.iDComplexity = DC_RECT;
    for (int w = 1; w <= 256; ++w) {
        int stride = (w + 7) / 8;
        for (int left = 0; left < 8; ++left) for (int right = 0; right < 8; ++right) {
            if (left + right >= w) continue;
            // Include clipped glyph origins to the left of the display.
            int x = (right & 1) ? -left : 8;
            clip.rclBounds = (RECTL){x+left,4,x+w-right,6};
            GLYPHBITS g = {{x,0},{w,2},{0,0}};
            memcpy(ram+GLYPH,&g,16);
            uint8_t *p = ram+GLYPH+16;
            for (int i = 0; i < stride; ++i) {
                p[i] = (uint8_t)(w + left*31 + right*19 + i*7);
                p[i+stride] = (uint8_t)~p[i];
            }
            for (unsigned i = 0; i < 4*width; ++i) device.pixels[3*width+i] = KEEP;
            assert(paint(NULL,NULL,MIX_COPY) && !fallback);
            for (int y = -1; y <= 2; ++y) for (int col = 0; col < 265; ++col) {
                int bit = col - x;
                BOOL ink = y >= 0 && y < 2 && bit >= left && bit < w-right &&
                    (p[y*stride+bit/8] & (128 >> (bit%8)));
                assert(device.pixels[(4+y)*width+col] == (ink ? FG : KEEP));
                ++checked;
            }
        }
    }
    clip = (CLIPOBJ){DC_TRIVIAL,{4,3,19,20}};
    memcpy(ram+GLYPH,restore,sizeof *restore);
    return checked;
}

/* Keep the optional layout separate from the unextended NPDISP ABI.
 * Replay the real request with just one field changed at a time. */
static void replay(GdiPacket *q, ULONG expected)
{
    clear();
    memcpy(ram+BASE,q,q->size);
    put(0x34,BASE);
    put(0x38,0x12);
    assert(nd2_read(&device,ND2_CONTROL+0x3c,4) == expected);
    if (expected != ND2_OK) {
        for (unsigned i = 0; i < width*35; ++i) assert(device.pixels[i] == KEEP);
    } else {
        assert(device.pixels[width+1] == BG);
        assert(device.pixels[3*width+6] == FG);
    }
}

static void check_layout(void)
{
    GdiPacket q = {0};
    memcpy(&q,ram+BASE,offsetof(GdiPacket,rectangles));
    assert(!q.count && q.value[4] == ND2_TEXT_POSITIONED && q.glyphs == 256);
    replay(&q,ND2_OK);
    q.value[5] |= 0x80000000;
    replay(&q,ND2_UNSUPPORTED);
    q.value[5] = ND2_TEXT_HORIZONTAL;
    q.value[6] = UINT32_MAX;
    replay(&q,ND2_UNSUPPORTED);
    q.value[6] = 1;
    q.value[1] = q.glyphs = 0;
    replay(&q,ND2_UNSUPPORTED);
    q.value[1] = q.glyphs = 256;
    q.value[4] = 2;
    replay(&q,ND2_UNSUPPORTED);
    q.value[4] = ND2_TEXT_POSITIONED;
    void *gpu = device.gpu;
    device.gpu = NULL;
    replay(&q,ND2_UNSUPPORTED);
    q.value[4] = 1;
    replay(&q,ND2_OK);
    /* The unextended direct packet already has final positions. */
    assert(device.pixels[3*width+14] == BG);
    device.gpu = gpu;
}

static uint64_t clock60(uint32_t *hz, unsigned wait)
{
    (void)wait;
    *hz = 1000000;
    return 0;
}

static unsigned check_modes(void)
{
    unsigned checked = 0;
    const unsigned modes[][2] = {
        {640,480}, {800,600}, {1024,768},
#define MODE(i,id,w,h,ht,vt) {w,h},
        ND2_EXTRA_MODES(MODE)
#undef MODE
    };
    device.display_clock = clock60;
    for (unsigned i = 0; i < sizeof modes/sizeof modes[0]; ++i) {
        width = modes[i][0];
        unsigned height = modes[i][1];
        put(8,width); put(12,height); put(16,32); put(20,4*width); put(24,ND2_XRGB);
        unsigned w, h;
        assert(nd2_geometry(&device,&w,&h) && w == width && h == height && device.state.active == ND2_XRGB);
        regs[10] = nd2_read(&device,ND2_CONTROL+0x28,4);
        checked += check_positions();
        device.scan_base = ND2_DD_FIRST;
        declined(NULL,MIX_COPY,1);
        device.scan_base = 0;

        put(16,16); put(20,2*width); put(24,ND2_RGB565);
        assert(device.state.active == ND2_RGB565);
        regs[10] = nd2_read(&device,ND2_CONTROL+0x28,4);
        declined(NULL,MIX_COPY,0);
    }
    return checked;
}

int main(void)
{
    assert(nd2_create(&device,page,ram));
    assert(!nd2_read(&device,ND2_CONTROL+ND2_GPU_FEATURES7,4));
    device.gpu = calloc(1,ND2_GPU_BYTES);
    assert(device.gpu);
    assert(nd2_features7(nd2_read(&device,ND2_CONTROL+ND2_GPU_FEATURES7,4), ND2_TEXT_ADVANCE));
    put(8,640); put(12,480); put(16,32); put(20,2560); put(24,1);
    regs[10] = nd2_read(&device,ND2_CONTROL+0x28,4);
    display = (Display){regs,&device,device.pixels};
    primary = &display;
    screen = (SURFOBJ){primary,&device,device.pixels};
    ULONG base = GLYPH;
    memcpy(ram+DEF,&base,4);
    GLYPHBITS bits = {{-2,-1},{5,2},{0xaf,0x57}};
    memcpy(ram+GLYPH,&bits,sizeof bits);
    unsigned checked = check_positions();
    check_repeated(&bits);
    checked += check_text_edges(&bits);

    run = (STROBJ){SO_HORIZONTAL,256,1,NULL};
    for (int i = 0; i < 256; ++i) input[i] = (GLYPHPOS){(ULONG)i,DEF,{8,4}};
    clip.iDComplexity = DC_TRIVIAL;
    clear();
    assert(paint(NULL,&opaque,MIX_COPY) && requests == 1 && !lock);
    check_layout();
    input[255].pgdf = sizeof ram - 1;
    declined(NULL,MIX_COPY,1); /* The last bad glyph must not even clear the background. */
    input[255].pgdf = 0;
    declined(NULL,MIX_COPY,1);
    input[255].pgdf = DEF;
    run.cGlyphs = 257;
    declined(NULL,MIX_COPY,0);
    run.cGlyphs = 2;
    batches = 1;
    declined(NULL,MIX_COPY,0);
    batches = -1;
    declined(NULL,MIX_COPY,0);
    batches = 0;
    input[0].ptl.x = INT32_MAX;
    declined(NULL,MIX_COPY,1);
    input[0].ptl.x = INT32_MIN;
    run.flAccel |= SO_REVERSED;
    declined(NULL,MIX_COPY,1);
    input[0].ptl.x = 8;
    run.flAccel = 0;
    declined(NULL,MIX_COPY,1);
    run.flAccel = SO_DXDY;
    declined(NULL,MIX_COPY,0);
    run.flAccel = SO_VERTICAL | SO_HORIZONTAL;
    declined(NULL,MIX_COPY,1);
    run.flAccel = SO_HORIZONTAL;
    clip.iDComplexity = DC_COMPLEX;
    limit = -1;
    declined(NULL,MIX_COPY,0);
    limit = 65;
    declined(NULL,MIX_COPY,0);
    limit = 0;
    clear();
    assert(paint(NULL,&opaque,MIX_COPY) && !fallback && !requests && !lock);
    clip.iDComplexity = DC_TRIVIAL;
    declined(&opaque,MIX_COPY,0);
    declined(NULL,0x0d07,0);
    unused_brush = TRUE;
    declined(NULL,0x0101,0);
    declined(NULL,0x0606,0);
    declined(NULL,0x0b0b,0);
    declined(NULL,0x1010,0);
    unused_brush = FALSE;
    fg.iSolidColor = UINT32_MAX;
    declined(NULL,MIX_COPY,0);
    fg.iSolidColor = FG;
    bg.iSolidColor = UINT32_MAX;
    declined(NULL,MIX_COPY,0);
    bg.iSolidColor = BG;
    ULONG rejected[] = {0,FO_TYPE_RASTER | FO_GRAY16,FO_TYPE_RASTER | FO_CLEARTYPE_Y,
                        FO_TYPE_RASTER | FO_CLEARTYPE_X};
    for (int i = 0; i < 4; ++i) {
        font.flFontType = rejected[i];
        declined(NULL,MIX_COPY,0);
    }
    font.flFontType = FO_TYPE_RASTER;
    screen.pvScan0 = NULL;
    declined(NULL,MIX_COPY,0);
    screen.pvScan0 = device.pixels;
    regs[10] &= ~0x40u;
    declined(NULL,MIX_COPY,0);
    checked += check_modes();
    device.text = false;
    assert(!nd2_features7(nd2_read(&device,ND2_CONTROL+ND2_GPU_FEATURES7,4), ND2_TEXT_ADVANCE));
    nd2_destroy(&device);
    printf("NT5 text: %u pixels, direct and enumerated runs, opaque and complex clips, fallback OK\n",checked);
}
