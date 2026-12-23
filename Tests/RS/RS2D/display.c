/* NT5 test display DLL. Use a GDI-managed 32-bit bitmap and punt all
 * operations unless the destination and the parameters are supported.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <stddef.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddvdeo.h>
#ifdef RS_XPDM_LAB
#define DIRECT3D_VERSION 0x0700
#define DIRECTDRAW_VERSION 0x0700
#include <initguid.h>
#endif
#include <winddi.h>
#include "lab.h"

typedef struct {
    HANDLE port;
    HDEV device;
    HSURF surface;
    HPALETTE palette;
    void *bits;
    volatile ULONG *registers;
} Display;

/* One adapter, a single physical command address register. Never follow
 * an arbitrary DIB or another driver's dhpdev. Serialize only our packet
 * and mapping lifetimes. GDI fallback runs after releasing the lock. */
static HSEMAPHORE lock;
static Display *primary;
#ifdef RS_XPDM_LAB
static void clear_context(void);
#endif

static BOOL request(HANDLE port, ULONG code, void *in, ULONG n, void *out, ULONG size)
{
    ULONG done = 0;
    ULONG error = EngDeviceIoControl(port, code, in, n, out, size, &done);
    return !error && done >= size;
}

ULONG APIENTRY DrvGetModes(HANDLE port, ULONG bytes, DEVMODEW *m)
{
    if (!m) return sizeof(*m);
    if (bytes < sizeof(*m)) return 0;
    *m = (DEVMODEW){0};
    m->dmDeviceName[0] = 'R';
    m->dmDeviceName[1] = 'S';
    m->dmDeviceName[2] = '2';
    m->dmDeviceName[3] = 'D';
    m->dmSpecVersion = DM_SPECVERSION;
    m->dmDriverVersion = 1;
    m->dmSize = sizeof(*m);
    m->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
    m->dmBitsPerPel = 32;
    m->dmPelsWidth = XRES;
    m->dmPelsHeight = YRES;
    m->dmDisplayFrequency = 60;
    return sizeof(*m);
}

DHPDEV APIENTRY DrvEnablePDEV(DEVMODEW *m, LPWSTR address, ULONG count, HSURF *patterns,
                              ULONG caps, ULONG *out, ULONG bytes, DEVINFO *di, HDEV device,
                              LPWSTR name, HANDLE port)
{
    if ((m->dmPelsWidth && m->dmPelsWidth != XRES) ||
        (m->dmPelsHeight && m->dmPelsHeight != YRES) ||
        (m->dmBitsPerPel && m->dmBitsPerPel != 32)) return NULL;
    VIDEO_MODE_INFORMATION info;
    if (!request(port, IOCTL_VIDEO_QUERY_AVAIL_MODES, NULL, 0, &info, sizeof(info)) ||
        info.VisScreenWidth != XRES || info.VisScreenHeight != YRES || info.BitsPerPlane != 32 ||
        info.ScreenStride != STRIDE) return NULL;
    GDIINFO g = {0};
    g.ulVersion = GDI_DRIVER_VERSION;
    g.ulTechnology = DT_RASDISPLAY;
    g.ulHorzSize = info.XMillimeter;
    g.ulVertSize = info.YMillimeter;
    g.ulHorzRes = g.ulPanningHorzRes = XRES;
    g.ulVertRes = g.ulPanningVertRes = YRES;
    g.cBitsPixel = 32;
    g.cPlanes = 1;
    g.ulNumColors = (ULONG)-1;
    g.ulLogPixelsX = g.ulLogPixelsY = m->dmLogPixels ? m->dmLogPixels : 96;
    g.ulDACRed = g.ulDACGreen = g.ulDACBlue = 8;
    g.ulAspectX = g.ulAspectY = 36;
    g.ulAspectXY = 51;
    g.xStyleStep = g.yStyleStep = 1;
    g.denStyleStep = 3;
    g.ulPrimaryOrder = PRIMARY_ORDER_CBA;
    g.ulHTPatternSize = HT_PATSIZE_4x4_M;
    g.ulHTOutputFormat = HT_FORMAT_32BPP;
    g.flHTFlags = HT_FLAG_ADDITIVE_PRIMS;
    g.ulVRefresh = 60;
    DEVINFO d = {0};
    d.iDitherFormat = BMF_32BPP;
    d.lfDefaultFont.lfHeight = 16;
    d.lfDefaultFont.lfWeight = FW_NORMAL;
    d.lfDefaultFont.lfCharSet = DEFAULT_CHARSET;
    d.lfAnsiVarFont = d.lfDefaultFont;
    d.lfAnsiFixFont = d.lfDefaultFont;
    d.lfAnsiFixFont.lfPitchAndFamily = FIXED_PITCH;
    if (caps < offsetof(GDIINFO, ulVRefresh)+sizeof(ULONG) || bytes < offsetof(DEVINFO, flGraphicsCaps2))
        return NULL;
    Display *p = EngAllocMem(FL_ZERO_MEMORY, sizeof(Display), 0x44325352u);
    if (!p) return NULL;
    d.hpalDefault = p->palette = EngCreatePalette(PAL_BITFIELDS, 0, NULL, 0xff0000, 0xff00, 0xff);
    if (!p->palette) { EngFreeMem(p); return NULL; }
    p->port = port;
    /* Build the DLL against win32k.sys only. In particular, an additional
     * ntoskrnl.exe!memcpy import prevented W2K from loading the DLL. */
    for (ULONG i = 0; i < min(caps, sizeof(g)); ++i) ((BYTE *)out)[i] = ((BYTE *)&g)[i];
    for (ULONG i = 0; i < min(bytes, sizeof(d)); ++i) ((BYTE *)di)[i] = ((BYTE *)&d)[i];
    return (DHPDEV)p;
}

void APIENTRY DrvCompletePDEV(DHPDEV display, HDEV dev)
{
    ((Display *)display)->device = dev;
}

BOOL APIENTRY DrvAssertMode(DHPDEV display, BOOL enable)
{
    Display *p = (Display *)display;
    VIDEO_MODE mode = {0};
    return enable ? request(p->port, IOCTL_VIDEO_SET_CURRENT_MODE, &mode, sizeof(mode), NULL, 0) :
                    request(p->port, IOCTL_VIDEO_RESET_DEVICE, NULL, 0, NULL, 0);
}

void APIENTRY DrvDisableSurface(DHPDEV display)
{
    Display *p = (Display *)display;
    EngAcquireSemaphore(lock);
    if (primary == p) {
#ifdef RS_XPDM_LAB
        clear_context();
#endif
        primary = NULL;
    }
    EngReleaseSemaphore(lock);
    if (p->surface) EngDeleteSurface(p->surface);
    if (p->registers) {
        VIDEO_MEMORY m = {(PVOID)p->registers};
        request(p->port, IOCTL_VIDEO_FREE_PUBLIC_ACCESS_RANGES, &m, sizeof(m), NULL, 0);
    }
    if (p->bits) {
        VIDEO_MEMORY m = {p->bits};
        request(p->port, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY, &m, sizeof(m), NULL, 0);
    }
    p->surface = NULL;
    p->registers = NULL;
    p->bits = NULL;
}

HSURF APIENTRY DrvEnableSurface(DHPDEV display)
{
    Display *p = (Display *)display;
    VIDEO_MEMORY req = {0};
    VIDEO_MEMORY_INFORMATION memory;
    VIDEO_PUBLIC_ACCESS_RANGES ranges;
    SIZEL size = {XRES,YRES};
    if (!DrvAssertMode(display, TRUE)) return NULL;
    if (!request(p->port, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &req, sizeof(req), &memory, sizeof(memory))) goto fail;
    p->bits = memory.FrameBufferBase;
    if (!p->bits || memory.FrameBufferLength != VRAM) goto fail;
    if (!request(p->port, IOCTL_VIDEO_QUERY_PUBLIC_ACCESS_RANGES, NULL, 0, &ranges, sizeof(ranges))) goto fail;
    p->registers = ranges.VirtualAddress;
    if (!p->registers || p->registers[0] != 0x3244504e) goto fail;
    p->surface = (HSURF)EngCreateBitmap(size, STRIDE, BMF_32BPP, BMF_TOPDOWN, p->bits);
    if (!p->surface || !EngAssociateSurface(p->surface, p->device, HOOK_BITBLT | HOOK_COPYBITS)) goto fail;
    EngAcquireSemaphore(lock);
    primary = p;
    EngReleaseSemaphore(lock);
    return p->surface;
fail:
    DrvDisableSurface(display);
    DrvAssertMode(display, FALSE);
    return NULL;
}

void APIENTRY DrvDisablePDEV(DHPDEV display)
{
    Display *p = (Display *)display;
    EngDeletePalette(p->palette);
    EngFreeMem(p);
}

void APIENTRY DrvDisableDriver(void)
{
    if (lock) EngDeleteSemaphore(lock);
    lock = NULL;
}
#include "blt.h"
#ifdef RS_XPDM_LAB
#include "XPDM/ddraw.inc"
#endif
BOOL APIENTRY DrvEnableDriver(ULONG version, ULONG size, DRVENABLEDATA *out)
{
    /* The NT5 dispatch table erases the individual winddi.h signatures. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-mismatch"
    static DRVFN entry[] = {
#define DRIVER(name) {INDEX_##name, (PFN)name}
        DRIVER(DrvEnablePDEV), DRIVER(DrvCompletePDEV), DRIVER(DrvDisablePDEV),
        DRIVER(DrvEnableSurface), DRIVER(DrvDisableSurface), DRIVER(DrvAssertMode),
#ifdef RS_XPDM_LAB
        DRIVER(DrvEnableDirectDraw), DRIVER(DrvDisableDirectDraw), DRIVER(DrvGetDirectDrawInfo),
#endif
        DRIVER(DrvDisableDriver), DRIVER(DrvGetModes), DRIVER(DrvBitBlt), DRIVER(DrvCopyBits)
#undef DRIVER
    };
#pragma clang diagnostic pop
    if (!test_machine()) return FALSE;
    if (version < DDI_DRIVER_VERSION_NT5 || size < sizeof(*out)) return FALSE;
    lock = EngCreateSemaphore();
    if (!lock) return FALSE;
    out->iDriverVersion = DDI_DRIVER_VERSION_NT5;
    out->c = sizeof(entry) / sizeof(entry[0]);
    out->pdrvfn = entry;
    return TRUE;
}
