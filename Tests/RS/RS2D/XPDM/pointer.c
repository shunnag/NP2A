/* Exercise the real NT5 pointer packer and paged decoder without the DDK.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "nd2.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t ULONG, DWORD, FLONG;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef uintptr_t ULONG_PTR;
typedef int32_t LONG;
typedef int RECTL, BOOL;
typedef void *DHPDEV;
#define APIENTRY
enum { FALSE, TRUE, SPS_DECLINE = 1, SPS_ACCEPT_NOEXCLUDE = 3, SPS_ALPHA = 16,
       STYPE_BITMAP = 0, BMF_1BPP, BMF_4BPP, BMF_8BPP, BMF_16BPP, BMF_24BPP, BMF_32BPP,
       XO_TRIVIAL = 1, XO_TABLE = 2, XO_TO_MONO = 4, XO_FROM_CMYK = 8, XO_DEVICE_ICM = 16 };
typedef struct {
    struct { LONG cx,cy; } sizlBitmap;
    ULONG iType, iBitmapFormat, cjBits;
    void *pvBits, *pvScan0;
    LONG lDelta;
    void *hsurf, *dhpdev;
} SURFOBJ;
typedef struct { ULONG flXlate, cEntries, *pulXlate; } XLATEOBJ;
static ULONG XLATEOBJ_iXlate(XLATEOBJ *x, ULONG value)
{
    assert(!x->flXlate);
    return value == 0xabc123 ? 0x07e0 : UINT32_MAX;
}

static ND2 device;
static ULONG registers[32];
static struct { ULONG *registers; void *surface; ULONG bpp; } display, *primary;
static int lock;
static bool no_memory;
#define EngAcquireSemaphore(x) assert((x)++ == 0)
#define EngReleaseSemaphore(x) assert(--(x) == 0)
#define EngAllocMem(flags,size,tag) (no_memory ? NULL : calloc(1,size))
#define EngFreeMem(p) free(p)
static uint8_t ram[ND2_PAGE * 70];
static uint8_t *page(void *ctx, uint32_t a, bool writing)
{
    assert(ctx == ram && !(a % ND2_PAGE) && !writing);
    return a < sizeof ram ? ram+a : NULL;
}
static void put(unsigned offset, ULONG value)
{
    nd2_write(&device, ND2_CONTROL+offset, 4, value);
}
static BOOL packet8(volatile ULONG *port, DWORD op, const void *p)
{
    assert(lock == 1 && port == registers && op == ND2_SET_POINTER);
    const unsigned base = ND2_PAGE-3;
    ULONG size;
    memcpy(&size, (const BYTE *)p+4, 4);
    assert(size <= sizeof(ram)-base);
    memcpy(ram+base,p,size);
    put(0x34,base);
    put(0x38,op);
    return nd2_read(&device,ND2_CONTROL+0x3c,4) == ND2_OK;
}
#include "pointer.inc"

static SURFOBJ bitmap(void *data, unsigned fmt, LONG w, LONG h, LONG pitch)
{
    LONG bytes = (pitch < 0 ? -pitch : pitch) * h;
    return (SURFOBJ){{w,h},STYPE_BITMAP,fmt,(ULONG)bytes,data,
                     (BYTE *)data+(pitch < 0 ? bytes+pitch : 0),pitch,0,0};
}
static void check(SURFOBJ *mask, SURFOBJ *color, XLATEOBJ *xl, unsigned flags, unsigned expected)
{
    SURFOBJ screen = {.hsurf = display.surface, .dhpdev = &display};
    BOOL decline = expected == UINT32_MAX;
    assert(DrvSetPointerShape(&screen,mask,color,xl,0,0,0,0,NULL,flags) ==
           (decline ? SPS_DECLINE : SPS_ACCEPT_NOEXCLUDE));
    assert(!lock && !device.pixels[0] && !!device.shape == !decline);
    assert(nd2_scanout(&device)[0] == (decline ? 0 : expected));
    if (decline) return;
    DrvMovePointer(&screen,2,3,NULL);
    const uint32_t *out = nd2_scanout(&device);
    assert(!out[0] && out[3*640+2] == expected);
    DrvMovePointer(&screen,-1,3,NULL);
    assert(!nd2_scanout(&device)[3*640+2] && !device.pixels[0]);
}

int main(void)
{
    assert(nd2_create(&device,page,ram));
    device.gpu = calloc(1,ND2_GPU_BYTES);
    assert(device.gpu);
    display.registers = registers;
    display.surface = &device;
    display.bpp = 16;
    primary = &display;
    put(8,640); put(12,480); put(16,16); put(20,1280); put(24,ND2_RGB565);
    BYTE plane[8] = {0,0,0,0,0x80};
    SURFOBJ mono = bitmap(plane,BMF_1BPP,1,2,4);
    check(&mono,NULL,NULL,0,UINT32_MAX); // older host
    registers[ND2_GPU_FEATURES3/4] = nd2_read(&device,ND2_CONTROL+ND2_GPU_FEATURES3,4);
    check(&mono,NULL,NULL,0,0xffffff);
    SURFOBJ mask = bitmap(plane,BMF_1BPP,1,1,4);
    ULONG palette[] = {0,0xf800};
    XLATEOBJ table = {XO_TABLE,2,palette}, xlate = {0};
    for (unsigned fmt=BMF_1BPP; fmt<=BMF_8BPP; ++fmt) {
        BYTE indices[4] = {fmt==BMF_1BPP ? 128 : fmt==BMF_4BPP ? 16 : 1};
        SURFOBJ index = bitmap(indices,fmt,1,1,4);
        check(&mask,&index,&table,0,0xff0000);
        indices[0] = 255;
        if (fmt!=BMF_1BPP) check(&mask,&index,&table,0,UINT32_MAX);
        check(&mask,&index,NULL,0,UINT32_MAX);
    }
    ULONG colors[] = {0x001f,0xabc123};
    SURFOBJ color = bitmap(colors,BMF_16BPP,1,1,4);
    check(&mask,&color,NULL,0,0xff);
    check(&mask,&color,NULL,SPS_ALPHA,UINT32_MAX);
    color = bitmap(colors+1,BMF_24BPP,1,1,4);
    check(&mask,&color,NULL,0,0xabc123);
    check(&mask,&color,&xlate,0,0x00ff00);
    color = bitmap(colors,BMF_32BPP,1,1,4);
    check(&mask,&color,&xlate,0,UINT32_MAX);
    colors[1]=0x80201008;
    color = bitmap(colors,BMF_32BPP,1,2,-4);
    check(NULL,&color,NULL,SPS_ALPHA,0x201008);
    no_memory = true;
    check(NULL,&color,NULL,SPS_ALPHA,UINT32_MAX);
    no_memory = false;
    color.pvScan0 = colors;
    check(NULL,&color,NULL,SPS_ALPHA,UINT32_MAX);
    color.lDelta = INT32_MIN;
    check(NULL,&color,NULL,SPS_ALPHA,UINT32_MAX);
    color.lDelta = 4;
    color.cjBits = 7;
    check(NULL,&color,NULL,SPS_ALPHA,UINT32_MAX);
    static ULONG large[256*256] = {0xdeadbeef};
    color = bitmap(large,BMF_32BPP,256,256,1024);
    check(NULL,&color,NULL,SPS_ALPHA,0xadbeef);
    color.sizlBitmap.cx++;
    check(NULL,&color,NULL,SPS_ALPHA,UINT32_MAX);
    nd2_destroy(&device);
    puts("RS-GPU NT5 pointer: mono, indexed, translated, 565, BGR, alpha, move, hide and fallback OK");
    return 0;
}
