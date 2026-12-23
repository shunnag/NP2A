/* NT5 HAL. Expose off-screen heap memory and report acceleration only
 * after a round trip through all started WDM devices.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static void zero_bytes(void *p, unsigned n)
{
    unsigned char *v = p;
    while (n--) *v++ = 0;
}
static DWORD APIENTRY rs_map(PDD_MAPMEMORYDATA q)
{
    Display *p = q->lpDD->dhpdev;
    VIDEO_SHARE_MEMORY in = {0};
    VIDEO_SHARE_MEMORY_INFORMATION out;
    in.ProcessHandle = q->hProcess;
    in.ViewSize = VRAM;
    BOOL ok;
    if (q->bMap) {
        ok = request(p->port, IOCTL_VIDEO_SHARE_VIDEO_MEMORY, &in, sizeof(in), &out, sizeof(out));
        q->fpProcess = ok ? (FLATPTR)out.VirtualAddress : 0;
    } else {
        in.RequestedVirtualAddress = (PVOID)q->fpProcess;
        ok = request(p->port, IOCTL_VIDEO_UNSHARE_VIDEO_MEMORY, &in, sizeof(in), NULL, 0);
    }
    xpdm_report(q->bMap ? XP_MAP : XP_UNMAP, !!ok);
    q->ddRVal = ok ? DD_OK : DDERR_GENERIC;
    return DDHAL_DRIVER_HANDLED;
}
static BOOL is_z16(const DDPIXELFORMAT *p)
{
    return p->dwSize == sizeof(*p) && p->dwFlags == DDPF_ZBUFFER && p->dwZBufferBitDepth == 16 &&
           p->dwZBitMask == 65535;
}
static BOOL is_image(const DDPIXELFORMAT *p, DWORD w, DWORD h)
{
    return w == 256 && h == 256 && p->dwSize == sizeof(*p) && p->dwFlags == DDPF_RGB &&
           p->dwRGBBitCount == 16 && p->dwRBitMask == 0xf800 && p->dwGBitMask == 0x07e0 &&
           p->dwBBitMask == 0x1f && !p->dwRGBAlphaBitMask;
}
static DWORD APIENTRY rs_can(PDD_CANCREATESURFACEDATA d)
{
    const DDSURFACEDESC *s = d->lpDDSurfaceDesc;
    if (s && (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE))
        d->ddRVal = is_image(&s->ddpfPixelFormat, s->dwWidth, s->dwHeight) &&
                            !(s->ddsCaps.dwCaps & (DDSCAPS_MIPMAP | DDSCAPS_ZBUFFER | DDSCAPS_PRIMARYSURFACE))
                        ? DD_OK
                        : DDERR_INVALIDPIXELFORMAT;
    else if (s && (s->ddsCaps.dwCaps & DDSCAPS_ZBUFFER))
        d->ddRVal = is_z16(&s->ddpfPixelFormat) ? DD_OK : DDERR_INVALIDPIXELFORMAT;
    else
        d->ddRVal = d->bIsDifferentPixelFormat ? DDERR_INVALIDPIXELFORMAT : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_create(PDD_CREATESURFACEDATA d)
{
    for (unsigned i = 0; i < d->dwSCnt; i++) {
        PDD_SURFACE_LOCAL p = d->lplpSList[i];
        PDD_SURFACE_GLOBAL g = p->lpGbl;
        if (p->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_SYSTEMMEMORY)) continue;
        if (!g->wWidth || !g->wHeight || g->wWidth > XRES || g->wHeight > YRES) {
            d->ddRVal = DDERR_INVALIDPARAMS;
            return DDHAL_DRIVER_HANDLED;
        }
        BOOL z = !!(p->ddsCaps.dwCaps & DDSCAPS_ZBUFFER);
        BOOL tex = !!(p->ddsCaps.dwCaps & DDSCAPS_TEXTURE);
        if ((tex && (z || !(p->dwFlags & DDRAWISURF_HASPIXELFORMAT) ||
                     !is_image(&g->ddpfSurface, g->wWidth, g->wHeight))) ||
            (z && (!(p->dwFlags & DDRAWISURF_HASPIXELFORMAT) || !is_z16(&g->ddpfSurface)))) {
            d->ddRVal = DDERR_INVALIDPIXELFORMAT;
            return DDHAL_DRIVER_HANDLED;
        }
        g->lPitch = (g->wWidth * (z || tex ? 2 : 4) + 15) & ~15;
        g->fpVidMem = DDHAL_PLEASEALLOC_BLOCKSIZE;
        g->dwBlockSizeX = g->lPitch;
        g->dwBlockSizeY = g->wHeight;
    }
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_NOTHANDLED;
}

// Only same-format unscaled rectangles in this adapter's VRAM.
// Never follow a DD application address or use a primary's pitch for a
// different surface. Unknown operations return to the runtime.
static PDD_SURFACE_GLOBAL video_surface(PDD_SURFACE_LOCAL s, const RECTL *r)
{
    if (!s || !s->lpGbl || !(s->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) ||
        (s->ddsCaps.dwCaps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE)))
        return NULL;
    PDD_SURFACE_GLOBAL g = s->lpGbl;
    if (r->left < 0 || r->top < 0 || r->right <= r->left || r->bottom <= r->top ||
        (DWORD)r->right > g->wWidth || (DWORD)r->bottom > g->wHeight)
        return NULL;
    if (s->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE)
        return !g->fpVidMem && g->lPitch == STRIDE && g->wWidth == XRES && g->wHeight == YRES ? g : NULL;
    return window_valid(g->fpVidMem, g->wWidth, g->wHeight, g->lPitch) ? g : NULL;
}
static ULONG *pixel(Display *p, PDD_SURFACE_GLOBAL g, LONG x, LONG y)
{
    return (ULONG *)((BYTE *)p->bits + g->fpVidMem + y * g->lPitch) + x;
}
static DWORD APIENTRY rs_blt(PDD_BLTDATA d)
{
    Display *p = d->lpDD->dhpdev;
    DWORD format = d->dwFlags & ~DDBLT_WAIT;
    if (!p || p != primary || !p->bits || d->IsClipped) return DDHAL_DRIVER_NOTHANDLED;
    RECTL r = d->rDest;
    PDD_SURFACE_GLOBAL target = video_surface(d->lpDDDestSurface, &r);
    if (!target) return DDHAL_DRIVER_NOTHANDLED;
    LONG w = r.right - r.left, h = r.bottom - r.top;
    if (format == DDBLT_COLORFILL) {
        for (LONG y = 0; y < h; y++) {
            ULONG *row = pixel(p, target, r.left, r.top + y);
            for (LONG x = 0; x < w; x++) row[x] = d->bltFX.dwFillColor;
        }
    } else if (format == DDBLT_ROP &&
               (d->bltFX.dwROP == SRCCOPY || d->bltFX.dwROP == (SRCCOPY & 0xffff0000u))) {
        // The NT 5 runtime can pass just the ROP3 byte (0xcc0000).
        RECTL s = d->rSrc;
        PDD_SURFACE_GLOBAL source = video_surface(d->lpDDSrcSurface, &s);
        if (!source || s.right - s.left != w || s.bottom - s.top != h) return DDHAL_DRIVER_NOTHANDLED;
        if (source->fpVidMem == target->fpVidMem && source->lPitch != target->lPitch)
            return DDHAL_DRIVER_NOTHANDLED;
        BOOL backwards =
            source->fpVidMem == target->fpVidMem && (s.top < r.top || (s.top == r.top && s.left < r.left));
        for (LONG i = 0; i < h; i++) {
            LONG y = backwards ? h - i - 1 : i;
            ULONG *out = pixel(p, target, r.left, r.top + y);
            const ULONG *in = pixel(p, source, s.left, s.top + y);
            if (backwards)
                for (LONG x = w; x > 0; --x) out[x - 1] = in[x - 1];
            else {
                LONG count = w;
                __asm__ volatile("rep movsl" : "+D"(out), "+S"(in), "+c"(count) : : "memory");
            }
        }
        if (!target->fpVidMem) xpdm_report(XP_PRESENT, ((ULONG)h << 16) | (ULONG)w);
    } else
        return DDHAL_DRIVER_NOTHANDLED;
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
#include "d3d.inc"
BOOL APIENTRY DrvGetDirectDrawInfo(DHPDEV dh, DD_HALINFO *info, DWORD *n, VIDEOMEMORY *mem, DWORD *fourcc,
                                   DWORD *codes)
{
    Display *p = (Display *)dh;
    if (!p || p != primary || !p->bits) return FALSE;
    ULONG cards = 0;
    BOOL yes = request(p->port, TEST_QUERY, NULL, 0, &cards, 4);
    if (!yes || !cards || cards > 2) return FALSE;
    *n = 1;
    *fourcc = 0;
    if (mem) {
        zero_bytes(mem, sizeof(*mem));
        mem->dwFlags = VIDMEM_ISLINEAR;
        mem->fpStart = FB_SIZE;
        mem->fpEnd = VRAM - 1;
    }
    zero_bytes(info, sizeof(*info));
    info->dwSize = sizeof(*info);
    VIDEOMEMORYINFO *v = &info->vmiData;
    v->fpPrimary = 0;
    v->pvPrimary = p->bits;
    v->dwDisplayWidth = XRES;
    v->dwDisplayHeight = YRES;
    v->lDisplayPitch = STRIDE;
    v->dwOffscreenAlign = v->dwZBufferAlign = v->dwTextureAlign = v->dwOverlayAlign = v->dwAlphaAlign = 16;
    v->ddpfDisplay.dwSize = sizeof(DDPIXELFORMAT);
    v->ddpfDisplay.dwFlags = DDPF_RGB;
    v->ddpfDisplay.dwRGBBitCount = 32;
    v->ddpfDisplay.dwRBitMask = 0xff0000;
    v->ddpfDisplay.dwGBitMask = 0x00ff00;
    v->ddpfDisplay.dwBBitMask = 0x0000ff;
    DDNTCORECAPS *c = &info->ddCaps;
    c->dwSize = sizeof(*c);
    c->dwCaps = DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_3D;
    c->dwCaps2 = DDCAPS2_CANRENDERWINDOWED;
    c->dwZBufferBitDepths = DDBD_16;
    c->ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                        DDSCAPS_VIDEOMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE;
    c->dwVidMemTotal = VRAM;
    c->dwVidMemFree = VRAM - FB_SIZE;
    c->dwRops[0xcc >> 5] |= 1u << (0xcc & 31);
    init_d3d(info);
    return TRUE;
}
BOOL APIENTRY DrvEnableDirectDraw(DHPDEV dh, DD_CALLBACKS *drv, DD_SURFACECALLBACKS *surface,
                                  DD_PALETTECALLBACKS *palette)
{
    drv->dwSize = sizeof(*drv);
    drv->dwFlags = DDHAL_CB32_MAPMEMORY | DDHAL_CB32_CANCREATESURFACE | DDHAL_CB32_CREATESURFACE;
    drv->MapMemory = rs_map;
    drv->CanCreateSurface = rs_can;
    drv->CreateSurface = rs_create;
    surface->dwSize = sizeof(*surface);
    surface->dwFlags = DDHAL_SURFCB32_BLT | DDHAL_SURFCB32_DESTROYSURFACE;
    surface->DestroySurface = rs_destroy;
    surface->Blt = rs_blt;
    palette->dwSize = sizeof(*palette);
    return TRUE;
}
void APIENTRY DrvDisableDirectDraw(DHPDEV dh)
{
    EngAcquireSemaphore(lock);
    if (primary == (Display *)dh) clear_context();
    EngReleaseSemaphore(lock);
}
