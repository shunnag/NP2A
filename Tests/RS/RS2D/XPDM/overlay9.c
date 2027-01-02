/* Exercise the NT5 overlay callbacks against the host packet validator.
 * Keep pointer lifetimes inside one callback. No Windows installation
 * or DDK is needed. Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "nd2.h"
#include "nd2_rect.h"
#include "flip8.h"

typedef uint32_t DWORD, ULONG;
typedef int32_t LONG, HRESULT;
typedef uint8_t UCHAR, BYTE;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } GUID;
typedef int BOOL;
enum { TRUE = 1, FALSE = 0, XRES = 1024, YRES = 768, STRIDE = 4096, FB_SIZE = STRIDE * YRES };
#include "channel.h"
#define APIENTRY
enum {
    DD_OK, DDERR_WASSTILLDRAWING, DDERR_NOOVERLAYHW, DDERR_UNSUPPORTED, DDERR_NOTAOVERLAYSURFACE,
    DDERR_INVALIDPARAMS, DDERR_NOOVERLAYDEST, DDERR_OVERLAYNOTVISIBLE, DDERR_OUTOFCAPS,
    DDERR_INVALIDRECT, DDERR_NOCOLORKEY, DDERR_GENERIC,
    DDFLIP_WAIT = 1, DDFLIP_NOVSYNC = 8, DDFLIP_DONOTWAIT = 32, DDHAL_DRIVER_NOTHANDLED = 0, DDHAL_DRIVER_HANDLED = 1,
    DDSCAPS_FLIP = 16, DDSCAPS_OFFSCREENPLAIN = 64, DDSCAPS_OVERLAY = 128, DDSCAPS_PRIMARYSURFACE = 512,
    DDSCAPS_SYSTEMMEMORY = 2048, DDSCAPS_TEXTURE = 4096, DDSCAPS_3DDEVICE = 8192, DDSCAPS_VIDEOMEMORY = 16384,
    DDSCAPS_ZBUFFER = 0x20000, DDSCAPS_MIPMAP = 0x400000, DDSCAPS_NONLOCALVIDMEM = 0x20000000,
    DDRAWISURF_HASPIXELFORMAT = 8192, DDPF_FOURCC = 4, DDPF_YUV = 512,
    DDOVER_SHOW = 0x4000, DDOVER_HIDE = 0x200, DDOVER_KEYDEST = 0x400, DDOVER_KEYDESTOVERRIDE = 0x800,
    DDCKEY_DESTOVERLAY = 4, DDCKEY_COLORSPACE = 1
};
typedef struct { LONG left, top, right, bottom; } RECTL;
typedef struct { DWORD dwSize, dwFlags, dwFourCC; } DDPIXELFORMAT;
typedef struct { DWORD dwColorSpaceLowValue, dwColorSpaceHighValue; } DDCOLORKEY;
typedef struct {
    DWORD fpVidMem, wWidth, wHeight;
    LONG lPitch;
    DDPIXELFORMAT ddpfSurface;
} Image, *PDD_SURFACE_GLOBAL;
typedef struct {
    struct { DWORD dwCaps; } ddsCaps;
    DWORD dwFlags, samples;
    Image *lpGbl;
    DDCOLORKEY ddckCKDestOverlay;
} Surface, *PDD_SURFACE_LOCAL;
typedef struct {
    DWORD width, height, pitch, bpp, registers[64];
    BOOL ddi9, video_uses_key, raster;
    DWORD video_blank;
    ND2Overlay video;
} Display;
typedef struct { Display *dhpdev; } Device;
typedef struct {
    Device *lpDD;
    Surface *lpDDSrcSurface, *lpDDDestSurface, *lpSurfCurr, *lpSurfTarg, *lpDDSurface;
    RECTL rSrc, rDest;
    DWORD dwFlags;
    LONG lXPos, lYPos;
    struct { DDCOLORKEY dckDestColorkey; } overlayFX;
    DDCOLORKEY ckNew;
    HRESULT ddRVal;
} Event, *PDD_UPDATEOVERLAYDATA, *PDD_SETOVERLAYPOSITIONDATA, *PDD_FLIPDATA, *PDD_SETCOLORKEYDATA;

static Display *primary;
static BOOL locked, fail;
static unsigned packets;
static int lock;
static void EngAcquireSemaphore(int l) { assert(!locked && l == lock); locked = TRUE; }
static void EngReleaseSemaphore(int l) { assert(locked && l == lock); locked = FALSE; }
static DWORD sample_type8(Surface *s) { return s->samples; }
static BOOL can_flip(const Display *p) { return p && p == primary; }
static BOOL yuv_available9(void) { return primary && primary->ddi9; }
static Image *video_surface(Display *p, Surface *s, const RECTL *area)
{
    assert(p == primary && !area->left && !area->top && area->right == 640 && area->bottom == 480);
    return s->lpGbl;
}
static BOOL packet8(volatile ULONG *port, DWORD op, const void *v)
{
    assert(locked && port == primary->registers);
    ++packets;
    if (op == ND2_HIDE_OVERLAY) assert(!v);
    else {
        assert(op == ND2_SET_OVERLAY && v);
        ND2State state = {.active = primary->bpp == 16 ? ND2_RGB565 : ND2_XRGB};
        assert(nd2_overlay_valid(&state, port[ND2_SCAN / 4], v));
    }
    return !fail;
}

static DWORD sample;
static unsigned waits;
static BOOL stopped_clock;
static DWORD raster_sample(Display *p)
{
    assert(p == primary && p->raster && locked);
    return sample;
}
static DWORD wait_edge(Display *p, DWORD first, BOOL begin)
{
    assert(p == primary && locked && begin && sample == first);
    ++waits;
    if (stopped_clock) return 0;
    if (sample & ND2_VBLANK) sample += 1u << 16;
    sample |= ND2_VBLANK;
    return sample;
}

#include "packed9.inc"
#include "overlay9.inc"

static void update(Event *e, HRESULT hr)
{
    ND2Overlay before = primary->video;
    assert(rs_update_overlay9(e) == DDHAL_DRIVER_HANDLED && !locked && e->ddRVal == hr);
    if (hr != DD_OK) assert(!memcmp(&before, &primary->video, sizeof before));
}

static void exercise(unsigned bpp, DWORD format)
{
    Display p = {.width = 640, .height = 480, .pitch = 640*bpp/8, .bpp = bpp, .ddi9 = TRUE, .raster = TRUE};
    primary = &p;
    Device dd = {&p};
    Image screen = {0, 640, 480, p.pitch, {0}};
    Image first = {FB_SIZE, 160, 96, 320, {sizeof(DDPIXELFORMAT), DDPF_FOURCC, format}};
    Image second = first;
    second.fpVidMem += 320*96;
    Surface dest = {.ddsCaps = {DDSCAPS_PRIMARYSURFACE}, .lpGbl = &screen, .ddckCKDestOverlay = {71, 71}};
    Surface a = {.ddsCaps = {DDSCAPS_VIDEOMEMORY | DDSCAPS_OVERLAY | DDSCAPS_FLIP},
                 .dwFlags = DDRAWISURF_HASPIXELFORMAT, .lpGbl = &first};
    Surface b = a;
    b.lpGbl = &second;
    Event e = {.lpDD = &dd, .lpDDSrcSurface = &a, .lpDDDestSurface = &dest, .lpDDSurface = &dest,
               .lpSurfCurr = &a, .lpSurfTarg = &b, .rSrc = {3, 2, 131, 66}, .rDest = {-9, 8, 247, 136},
               .dwFlags = DDOVER_SHOW};
    ND2Overlay *v = &p.video;
    unsigned start = packets;
    update(&e, DDERR_NOOVERLAYHW);
    p.registers[ND2_GPU_FEATURES9/4] = ND2_DD_OVERLAY;
    update(&e, DDERR_NOOVERLAYHW);
    p.registers[ND2_GPU_FEATURES9/4] |= ND2_FEATURE_TAG9;
    p.ddi9 = FALSE;
    update(&e, DDERR_NOOVERLAYHW);
    p.ddi9 = TRUE;
    assert(!packed_surface9(a.ddsCaps.dwCaps | DDSCAPS_SYSTEMMEMORY, 160, 96));
    assert(!packed_surface9(a.ddsCaps.dwCaps | DDSCAPS_NONLOCALVIDMEM, 160, 96));
    assert(!packed_surface9(a.ddsCaps.dwCaps | DDSCAPS_TEXTURE, 160, 96));
    assert(!packed_surface9(a.ddsCaps.dwCaps, 159, 96));
    assert(packed_surface9(DDSCAPS_OFFSCREENPLAIN, 160, 96));
    assert(!packed_surface9(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_FLIP, 160, 96));
    a.samples = 1;
    update(&e, DDERR_NOTAOVERLAYSURFACE);
    a.samples = 0;
    --first.fpVidMem;
    update(&e, DDERR_NOTAOVERLAYSURFACE);
    ++first.fpVidMem;
    first.lPitch = -320;
    update(&e, DDERR_NOTAOVERLAYSURFACE);
    first.lPitch = 320;
    ++screen.fpVidMem;
    update(&e, DDERR_NOOVERLAYDEST);
    --screen.fpVidMem;
    e.rSrc.right = 161;
    update(&e, DDERR_INVALIDRECT);
    e.rSrc.right = 131;
    RECTL dst = e.rDest;
    e.rDest = (RECTL){INT32_MIN, 0, INT32_MAX, 128};
    update(&e, DDERR_INVALIDRECT);
    // Each axis has a separate 1/8 .. 8 limit on the unclipped rectangle.
    const RECTL outside[] = {{0, 0, 15, 8}, {0, 0, 16, 7}, {0, 0, 1025, 512}, {0, 0, 1024, 513}};
    for (unsigned i = 0; i < sizeof outside / sizeof outside[0]; ++i) {
        e.rDest = outside[i];
        update(&e, DDERR_INVALIDRECT);
    }
    e.rDest = dst;
    e.dwFlags = 0;
    update(&e, DDERR_OVERLAYNOTVISIBLE);
    assert(packets == start);
    e.dwFlags = DDOVER_SHOW;
    const RECTL inside[] = {{0, 0, 16, 8}, {-20, -10, 1004, 502}, {0, 0, 768, 13}, {0, 0, 26, 384}};
    for (unsigned i = 0; i < sizeof inside / sizeof inside[0]; ++i) {
        e.rDest = inside[i];
        update(&e, DD_OK);
        assert(v->dest_width == (DWORD)(e.rDest.right - e.rDest.left));
        assert(v->dest_height == (DWORD)(e.rDest.bottom - e.rDest.top));
    }
    assert(packets == start + 4);
    start = packets;
    e.rDest = dst;
    update(&e, DD_OK);
    assert(v->x == -9 && v->y == 8 && v->dest_width == 256 && v->dest_height == 128);
    assert(v->base == FB_SIZE && v->left == 3 && v->columns == 128 && v->format == format);
    e.lpDDSrcSurface = &b;
    update(&e, DDERR_OUTOFCAPS);
    e.dwFlags = DDOVER_HIDE;
    update(&e, DD_OK);
    assert(v->format == format && packets == start + 1);
    e.lpDDSrcSurface = &a;
    e.lXPos = 116;
    e.lYPos = -19;
    fail = TRUE;
    assert(rs_move_overlay9(&e) && e.ddRVal == DDERR_WASSTILLDRAWING && v->x == -9 && !locked);
    fail = FALSE;
    assert(rs_move_overlay9(&e) && e.ddRVal == DD_OK && v->x == 116 && v->y == -19 && !locked);
    e.dwFlags = DDOVER_KEYDEST | DDOVER_KEYDESTOVERRIDE;
    update(&e, DDERR_INVALIDPARAMS);
    e.dwFlags = DDOVER_KEYDESTOVERRIDE;
    e.overlayFX.dckDestColorkey = (DDCOLORKEY){44, 45};
    update(&e, DDERR_NOCOLORKEY);
    e.overlayFX.dckDestColorkey = (DDCOLORKEY){44, 44};
    update(&e, DD_OK);
    assert(v->flags == ND2_OVERLAY_DEST_KEY && v->key == 44);
    e.dwFlags = DDCKEY_DESTOVERLAY;
    e.ckNew = (DDCOLORKEY){54, 54};
    assert(rs_overlay_key9(&e) && e.ddRVal == DD_OK && v->key == 44 && !locked);
    e.dwFlags = DDOVER_KEYDEST;
    update(&e, DD_OK);
    assert(v->key == 71 && p.video_uses_key);
    e.dwFlags = DDCKEY_DESTOVERLAY;
    assert(rs_overlay_key9(&e) && e.ddRVal == DD_OK && v->key == 54 && !locked);
    e.ckNew = (DDCOLORKEY){1u << (bpp == 16 ? 16 : 24), 1u << (bpp == 16 ? 16 : 24)};
    assert(rs_overlay_key9(&e) && e.ddRVal == DDERR_NOCOLORKEY && v->key == 54 && !locked);
    second.fpVidMem -= 4;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DDERR_INVALIDPARAMS && !locked);
    second.fpVidMem += 4;
    // A visible chain gets its own retrace phase. A nonblocking
    // flip outside blank must not publish an image or wait.
    e.dwFlags = DDFLIP_DONOTWAIT;
    sample = ND2_RASTER_VALID | (65534u << 16);
    waits = 0;
    unsigned before = packets;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DDERR_WASSTILLDRAWING && packets == before && !locked);
    assert(v->base == FB_SIZE && !waits && !p.video_blank);
    e.dwFlags = DDFLIP_WAIT;
    stopped_clock = TRUE;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DDERR_GENERIC && packets == before && !locked);
    assert(v->base == FB_SIZE && waits == 1 && !p.video_blank);
    stopped_clock = FALSE;
    fail = TRUE;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DDERR_WASSTILLDRAWING && v->base == FB_SIZE && !locked);
    assert(!p.video_blank && waits == 2);
    fail = FALSE;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DD_OK && v->base == second.fpVidMem && !locked);
    assert(p.video_blank == sample && waits == 2);
    // Simulate the NT5 exchange of surface addresses. Test sequence
    // wrap, an early retry and an immediate flip with no clock.
    for (unsigned i = 1; i <= 4; ++i) {
        e.lpSurfCurr = i & 1 ? &b : &a;
        e.lpSurfTarg = i & 1 ? &a : &b;
        before = packets;
        unsigned n = waits;
        DWORD prior = p.video_blank;
        e.dwFlags = DDFLIP_DONOTWAIT | (i << 24);
        assert(flip_overlay9(&p, &e) && e.ddRVal == DDERR_WASSTILLDRAWING && packets == before && !locked);
        assert(p.video_blank == prior && waits == n);
        e.dwFlags = DDFLIP_WAIT | (i << 24);
        assert(flip_overlay9(&p, &e) && e.ddRVal == DD_OK && waits == n+i && !locked);
        assert(p.video_blank == prior + (i << 16) && v->base == e.lpSurfTarg->lpGbl->fpVidMem);
    }
    sample = 0;
    e.dwFlags = DDFLIP_NOVSYNC;
    e.lpSurfCurr = &b;
    e.lpSurfTarg = &a;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DD_OK && v->base == FB_SIZE && !p.video_blank && !locked);
    sample = ND2_RASTER_VALID | ND2_VBLANK;
    e.dwFlags = DDFLIP_DONOTWAIT;
    e.lpSurfCurr = &a;
    e.lpSurfTarg = &b;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DD_OK && v->base == second.fpVidMem && !locked);
    assert(p.video_blank == sample);
    e.lpDDSrcSurface = &b;
    e.lpDDDestSurface = NULL;
    e.dwFlags = DDOVER_HIDE;
    fail = TRUE;
    update(&e, DDERR_WASSTILLDRAWING);
    fail = FALSE;
    update(&e, DD_OK);
    assert(!v->format && !p.video_uses_key);
    assert(!p.video_blank);
    unsigned stopped = packets;
    e.dwFlags = DDFLIP_WAIT;
    assert(flip_overlay9(&p, &e) && e.ddRVal == DD_OK && packets == stopped && !locked);
    primary = NULL;
}

int main(void)
{
    for (unsigned bpp = 16; bpp <= 32; bpp += 16) {
        exercise(bpp, ND2_RECT_YUY2);
        exercise(bpp, ND2_RECT_UYVY);
    }
    printf("NT5 video overlay: 4 formats, clipping, keys, retrace intervals and failed submissions OK\n");
    return 0;
}
