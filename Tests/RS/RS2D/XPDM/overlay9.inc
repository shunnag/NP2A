/* NT5 DirectDraw packed video plane, DDI 9 only.
 * Access the current display under the display semaphore. Retain only
 * validated byte offsets and values, never a DirectDraw surface pointer.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
// DirectDraw reports one range for both axes. Check the source
// crop and destination before clipping, in the same ratio as GetCaps.
enum { OVERLAY_SCALE9 = 8 };

static BOOL overlay_primary9(Display *p, PDD_SURFACE_LOCAL s)
{
    if (!s || !(s->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE)) return FALSE;
    RECTL full = {0, 0, (LONG)p->width, (LONG)p->height};
    PDD_SURFACE_GLOBAL g = video_surface(p, s, &full);
    return g && g->wWidth == p->width && g->wHeight == p->height && g->lPitch == (LONG)p->pitch &&
           g->fpVidMem == p->registers[ND2_SCAN / 4];
}

static PDD_SURFACE_GLOBAL overlay_source9(PDD_SURFACE_LOCAL s)
{
    if (!s || !s->lpGbl || !(s->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) ||
        !(s->ddsCaps.dwCaps & DDSCAPS_OVERLAY) || !local_yuv9(s) || sample_type8(s))
        return NULL;
    PDD_SURFACE_GLOBAL g = s->lpGbl;
    return packed_surface9(s->ddsCaps.dwCaps, g->wWidth, g->wHeight) &&
           heap_rows_valid(g->fpVidMem, g->wWidth, g->wHeight, g->lPitch, 2, YRES) ? g : NULL;
}

static BOOL overlay_matches9(const ND2Overlay *v, PDD_SURFACE_GLOBAL g)
{
    return v->format && g && v->base == g->fpVidMem && v->format == g->ddpfSurface.dwFourCC &&
           v->pitch == (DWORD)g->lPitch && v->width == g->wWidth && v->height == g->wHeight;
}

static BOOL overlay_key9(const Display *p, const DDCOLORKEY *k)
{
    return k->dwColorSpaceLowValue == k->dwColorSpaceHighValue &&
           k->dwColorSpaceLowValue <= (p->bpp == 16 ? 65535u : 0xffffffu);
}

static HRESULT overlay_show9(Display *p, const ND2Overlay *v)
{
    if (!packet8(p->registers, ND2_SET_OVERLAY, v)) return DDERR_WASSTILLDRAWING;
    p->video = *v;
    return DD_OK;
}

static HRESULT overlay_hide9(Display *p)
{
    if (p->video.format && !packet8(p->registers, ND2_HIDE_OVERLAY, NULL))
        return DDERR_WASSTILLDRAWING;
    p->video.format = 0;
    p->video_uses_key = FALSE;
    p->video_blank = 0;
    return DD_OK;
}

static HRESULT overlay_update9(Display *p, PDD_UPDATEOVERLAYDATA d)
{
    if (!overlay_available9(p)) return DDERR_NOOVERLAYHW;
    DWORD flags = d->dwFlags;
    if (flags & ~(DDOVER_HIDE | DDOVER_SHOW | DDOVER_KEYDEST | DDOVER_KEYDESTOVERRIDE))
        return DDERR_UNSUPPORTED;
    PDD_SURFACE_GLOBAL g = overlay_source9(d->lpDDSrcSurface);
    if (!g) return DDERR_NOTAOVERLAYSURFACE;
    BOOL same = overlay_matches9(&p->video, g);
    // DirectDraw may omit the destination and both rectangles on hide.
    if (flags & DDOVER_HIDE) {
        if (flags & DDOVER_SHOW) return DDERR_INVALIDPARAMS;
        return same ? overlay_hide9(p) : DD_OK;
    }
    if (!overlay_primary9(p, d->lpDDDestSurface)) return DDERR_NOOVERLAYDEST;
    if ((flags & DDOVER_KEYDEST) && (flags & DDOVER_KEYDESTOVERRIDE)) return DDERR_INVALIDPARAMS;
    if (!same && !(flags & DDOVER_SHOW)) return DDERR_OVERLAYNOTVISIBLE;
    if (!same && p->video.format) return DDERR_OUTOFCAPS;
    RECTL a = d->rSrc, b = d->rDest;
    if (a.left < 0 || a.top < 0 || a.right <= a.left || a.bottom <= a.top ||
        (DWORD)a.right > g->wWidth || (DWORD)a.bottom > g->wHeight || b.right <= b.left || b.bottom <= b.top)
        return DDERR_INVALIDRECT;
    // Subtract as unsigned after ordering the endpoints. A clipped
    // window can start off-screen, including at a negative coordinate.
    DWORD w = (DWORD)b.right - (DWORD)b.left, h = (DWORD)b.bottom - (DWORD)b.top;
    DWORD columns = a.right - a.left, rows = a.bottom - a.top;
    if (w > ND2_OVERLAY_EDGE || h > ND2_OVERLAY_EDGE ||
        OVERLAY_SCALE9*w < columns || OVERLAY_SCALE9*h < rows ||
        w > OVERLAY_SCALE9*columns || h > OVERLAY_SCALE9*rows) return DDERR_INVALIDRECT;
    ND2Overlay v = {sizeof v, g->ddpfSurface.dwFourCC, g->fpVidMem, g->lPitch, g->wWidth, g->wHeight,
                    a.left, a.top, columns, rows, b.left, b.top, w, h, 0, 0};
    BOOL keyed = !!(flags & DDOVER_KEYDEST);
    if (keyed || (flags & DDOVER_KEYDESTOVERRIDE)) {
        const DDCOLORKEY *k = keyed ? &d->lpDDDestSurface->ddckCKDestOverlay :
                                      &d->overlayFX.dckDestColorkey;
        if (!overlay_key9(p, k)) return DDERR_NOCOLORKEY;
        v.flags = ND2_OVERLAY_DEST_KEY;
        v.key = k->dwColorSpaceLowValue;
    }
    HRESULT hr = overlay_show9(p, &v);
    if (hr == DD_OK) p->video_uses_key = keyed;
    return hr;
}

static DWORD APIENTRY rs_update_overlay9(PDD_UPDATEOVERLAYDATA d)
{
    EngAcquireSemaphore(lock);
    d->ddRVal = overlay_update9(d->lpDD->dhpdev, d);
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY rs_move_overlay9(PDD_SETOVERLAYPOSITIONDATA d)
{
    EngAcquireSemaphore(lock);
    Display *p = d->lpDD->dhpdev;
    d->ddRVal = DDERR_OVERLAYNOTVISIBLE;
    if (overlay_available9(p) && overlay_primary9(p, d->lpDDDestSurface) &&
        overlay_matches9(&p->video, overlay_source9(d->lpDDSrcSurface))) {
        ND2Overlay v = p->video;
        v.x = d->lXPos;
        v.y = d->lYPos;
        d->ddRVal = overlay_show9(p, &v);
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY rs_overlay_key9(PDD_SETCOLORKEYDATA d)
{
    if ((d->dwFlags & ~DDCKEY_COLORSPACE) != DDCKEY_DESTOVERLAY)
        return DDHAL_DRIVER_NOTHANDLED;
    EngAcquireSemaphore(lock);
    Display *p = d->lpDD->dhpdev;
    d->ddRVal = DDERR_NOCOLORKEY;
    if (overlay_available9(p) && overlay_primary9(p, d->lpDDSurface) && overlay_key9(p, &d->ckNew)) {
        d->ddRVal = DD_OK;
        if (p->video.format && p->video_uses_key) {
            ND2Overlay v = p->video;
            v.key = d->ckNew.dwColorSpaceLowValue;
            d->ddRVal = overlay_show9(p, &v);
        }
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}

// The video plane and the primary share the beam, but each Flip
// advances only its own chain. Do not use the primary scanout queue.
static HRESULT overlay_swap9(Display *p, DWORD base, DWORD flags)
{
    DWORD blank = 0;
    if (p->raster && !(flags & DDFLIP_NOVSYNC)) {
        unsigned interval = flags >> 24; // validated by rs_flip
        if (!interval) interval = 1;
        blank = raster_sample(p);
        for (unsigned i = 0; i < interval && (blank & ND2_RASTER_VALID) && !(flags & DDFLIP_DONOTWAIT) &&
             !rs_blank_due(p->video_blank, blank, interval); ++i)
            blank = wait_edge(p, blank, TRUE);
        if (!rs_blank_due(p->video_blank, blank, interval))
            return (blank & ND2_RASTER_VALID) ? DDERR_WASSTILLDRAWING : DDERR_GENERIC;
    }
    ND2Overlay v = p->video;
    v.base = base;
    HRESULT hr = overlay_show9(p, &v);
    if (hr == DD_OK) p->video_blank = blank;
    return hr;
}

// NT5 exchanges the two fpVidMem values after a successful DdFlip.
// A hidden chain can rotate without changing the visible plane.
static DWORD flip_overlay9(Display *p, PDD_FLIPDATA d)
{
    EngAcquireSemaphore(lock);
    d->ddRVal = DDERR_INVALIDPARAMS;
    if (overlay_available9(p)) {
        PDD_SURFACE_GLOBAL a = overlay_source9(d->lpSurfCurr);
        PDD_SURFACE_GLOBAL b = overlay_source9(d->lpSurfTarg);
        if (a && b && a->wWidth == b->wWidth && a->wHeight == b->wHeight &&
            a->lPitch == b->lPitch && a->ddpfSurface.dwFourCC == b->ddpfSurface.dwFourCC) {
            DWORD size = a->lPitch*a->wHeight;
            if (a->fpVidMem + size <= b->fpVidMem || b->fpVidMem + size <= a->fpVidMem) {
                if (overlay_matches9(&p->video, a)) {
                    d->ddRVal = overlay_swap9(p, b->fpVidMem, d->dwFlags);
                } else if (!p->video.format ||
                           (p->video.base != a->fpVidMem && p->video.base != b->fpVidMem))
                    d->ddRVal = DD_OK;
            }
        }
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
