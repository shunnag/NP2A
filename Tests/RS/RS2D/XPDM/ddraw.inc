/* NT5 HAL. Expose off-screen heap memory and report acceleration only
 * after a round trip through all started WDM devices.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "nd2_rect.h"
#ifdef RS_XPDM_DDI9
#include "../../ND2/restore-blt.h"
#endif
#ifdef RS_XPDM_DDI9
#define display_bytes(p) ((p)->videoBytes)
static inline DWORD texture_end9(void)
{
    return primary ? primary->videoBytes : VRAM;
}
#endif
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
    in.ViewSize = display_bytes(p);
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
#ifdef RS_XPDM_DDI9
// NT5 can pass floating-point depth as a FOURCC with a zero bit
// count. Both formats still need four bytes in the DirectDraw heap.
enum { D32_9 = 71, D32F_LOCKABLE9 = 82, D24FS8_9 = 83 };
static BOOL unorm_depth32(const DDPIXELFORMAT *p)
{
    return p->dwSize == sizeof(*p) && p->dwFlags == DDPF_ZBUFFER &&
           p->dwZBufferBitDepth == 32 && p->dwZBitMask == 0xffffffffu &&
           !p->dwStencilBitDepth && !p->dwStencilBitMask;
}
static BOOL float_stencil9(const DDPIXELFORMAT *p)
{
    return p->dwSize == sizeof(*p) && p->dwFlags == DDPF_FOURCC && p->dwFourCC == D24FS8_9;
}
static BOOL float_depth9(const DDPIXELFORMAT *p)
{
    return p->dwSize == sizeof(*p) && p->dwFlags == DDPF_FOURCC && p->dwFourCC == D32F_LOCKABLE9;
}
#endif
static unsigned depth_size8(const DDPIXELFORMAT *p)
{
#ifdef RS_XPDM_DDI9
    if (float_depth9(p) || float_stencil9(p)) return 4;
#endif
    return p->dwZBufferBitDepth / 8;
}
static BOOL depth_format(const DDPIXELFORMAT *p)
{
#ifdef RS_XPDM_DDI9
    if (primary && primary->d32f && float_depth9(p)) return TRUE;
    if (primary && primary->d32 && unorm_depth32(p)) return TRUE;
    if (primary && primary->d24fs8 && float_stencil9(p)) return TRUE;
    if (primary && primary->d15s1 && p->dwSize == sizeof(*p) &&
        p->dwFlags == (DDPF_ZBUFFER | DDPF_STENCILBUFFER) && p->dwZBufferBitDepth == 16)
        return p->dwZBitMask == 0xfffe && p->dwStencilBitDepth == 1 && p->dwStencilBitMask == 1;
    if (primary && primary->d24s8 && p->dwSize == sizeof(*p) &&
        p->dwZBufferBitDepth == 32 && p->dwZBitMask == 0xffffff00u) {
        // NT5 puts depth in the high 24 bits. D24X8 has no
        // stencil plane, even though each sample still spans a DWORD.
        if (p->dwFlags == DDPF_ZBUFFER) return !p->dwStencilBitDepth && !p->dwStencilBitMask;
        if (p->dwFlags != (DDPF_ZBUFFER | DDPF_STENCILBUFFER)) return FALSE;
        return (p->dwStencilBitDepth == 8 && p->dwStencilBitMask == 255) ||
               (primary->d24x4s4 && p->dwStencilBitDepth == 4 && p->dwStencilBitMask == 15);
    }
#endif
    return p->dwSize == sizeof(*p) && p->dwFlags == DDPF_ZBUFFER && p->dwZBufferBitDepth == 16 &&
           p->dwZBitMask == 65535;
}
#ifdef RS_XPDM_DX8
#include "images8.inc"
#ifdef RS_XPDM_DDI9
#include "packed9.inc"

static BOOL automatic9(PDD_SURFACE_LOCAL s);
static DWORD cube_flags8(PDD_SURFACE_LOCAL s);
static void reserve_mips9(Display *display, PDD_SURFACE_LOCAL s, DWORD format);
static BOOL reserve_volume9(Display *display, PDD_SURFACE_LOCAL s);
#endif
#define UNSUPPORTED_IMAGE_CAPS (DDSCAPS_ZBUFFER | DDSCAPS_PRIMARYSURFACE)
#else
#define UNSUPPORTED_IMAGE_CAPS (DDSCAPS_MIPMAP | DDSCAPS_ZBUFFER | DDSCAPS_PRIMARYSURFACE)
static BOOL is_image(const DDPIXELFORMAT *p, DWORD w, DWORD h)
{
    return w == 256 && h == 256 && p->dwSize == sizeof(*p) && p->dwFlags == DDPF_RGB &&
           p->dwRGBBitCount == 16 && p->dwRBitMask == 0xf800 && p->dwGBitMask == 0x07e0 &&
           p->dwBBitMask == 0x1f && !p->dwRGBAlphaBitMask;
}
static BOOL texture_surface(const Display *p, PDD_SURFACE_LOCAL s)
{
    const DD_SURFACE_GLOBAL *g = s->lpGbl;
    // DirectDraw omits the optional format on a display-native surface.
    // Do not even access ddpfSurface unless it is present.
    if (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) return is_image(&g->ddpfSurface, g->wWidth, g->wHeight);
    return p && p->bpp == 16 && g->wWidth == 256 && g->wHeight == 256;
}
#endif
// Only independent heap surfaces may be taller than the reserved
// desktop. Keep display chains and multisample planes at the old limit.
#ifdef RS_XPDM_DDI9
static unsigned surface_rows9(const Display *p)
{
    if (p && p->tall_targets) return p->large_targets ? 2048 : XRES;
    return YRES;
}
#else
#define surface_rows9(p) YRES
#endif

#ifdef RS_XPDM_DDI9
static BOOL shadow_view9(const Display *p, const DDPIXELFORMAT *fmt);

// Depth textures share the single-sample depth allocation. They must
// fit both the raster target and the texture descriptor for that target.
static BOOL depth_texture9(const Display *p, const DDPIXELFORMAT *fmt, DWORD caps, DWORD w, DWORD h)
{
    return p && p->shadow_depths && w && h && w <= xpdm_columns(surface_rows9(p)) &&
           h <= surface_rows9(p) && !(caps & (DDSCAPS_MIPMAP | DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE |
                                             DDSCAPS_SYSTEMMEMORY | DDSCAPS_NONLOCALVIDMEM)) &&
           depth_format(fmt) && shadow_view9(p, fmt);
}
#endif

static DWORD APIENTRY rs_can(PDD_CANCREATESURFACEDATA d)
{
    const DDSURFACEDESC *s = d->lpDDSurfaceDesc;
#ifdef RS_XPDM_DDI9
    if (s && (s->ddsCaps.dwCaps & DDSCAPS_OVERLAY))
        d->ddRVal = packed_yuv9(&s->ddpfPixelFormat) &&
                    packed_surface9(s->ddsCaps.dwCaps, s->dwWidth, s->dwHeight) ? DD_OK : DDERR_INVALIDPIXELFORMAT;
    else if (s && (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE) && (s->ddsCaps.dwCaps & DDSCAPS_ZBUFFER))
        d->ddRVal = depth_texture9(primary, &s->ddpfPixelFormat, s->ddsCaps.dwCaps, s->dwWidth, s->dwHeight)
                        ? DD_OK : DDERR_INVALIDPIXELFORMAT;
    else
#endif
    if (s && (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE))
        d->ddRVal = is_image(&s->ddpfPixelFormat, s->dwWidth, s->dwHeight) &&
                            !(s->ddsCaps.dwCaps & UNSUPPORTED_IMAGE_CAPS)
                        ? DD_OK
                        : DDERR_INVALIDPIXELFORMAT;
    else if (s && (s->ddsCaps.dwCaps & DDSCAPS_ZBUFFER))
        d->ddRVal = depth_format(&s->ddpfPixelFormat) ? DD_OK : DDERR_INVALIDPIXELFORMAT;
#ifdef RS_XPDM_DDI9
    else if (s && packed_yuv9(&s->ddpfPixelFormat))
        d->ddRVal = packed_surface9(s->ddsCaps.dwCaps, s->dwWidth, s->dwHeight) ? DD_OK : DDERR_INVALIDPIXELFORMAT;
    else if (s && primary && primary->fp_targets &&
             (s->ddsCaps.dwCaps & (DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN)) &&
             !(s->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP)) &&
             local_target_bytes9(format8(&s->ddpfPixelFormat)))
        d->ddRVal = DD_OK;
    else if (s && primary && primary->argb && primary->bpp == 32 &&
             (s->ddsCaps.dwCaps & (DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN)) &&
             !(s->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP)) &&
             format8(&s->ddpfPixelFormat) == RS8_8888)
        d->ddRVal = DD_OK;
#endif
    else
        d->ddRVal = d->bIsDifferentPixelFormat ? DDERR_INVALIDPIXELFORMAT : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
#ifdef RS_XPDM_GPU
static DWORD sample_type8(PDD_SURFACE_LOCAL s)
{
    return s && s->lpSurfMore ? s->lpSurfMore->ddsCapsEx.dwCaps3 & 255 : 0;
}

// DirectDraw allocates the actual block. Preserve the native pitch for
// the resolved scan page, then append hidden planes in the same heap.
static BOOL sample_allocation8(const Display *p, PDD_SURFACE_LOCAL s, BOOL depth)
{
    DWORD type = sample_type8(s);
    if (!type) return TRUE;
    PDD_SURFACE_GLOBAL g = s->lpGbl;
    DWORD n = xpdm_sample_count(type);
    if (!p || !p->multisample || !n || !g || g->lPitch <= 0 ||
#ifdef RS_XPDM_DDI9
        g->wHeight > YRES || (n == 9 && !p->samples9) ||
#endif
        g->fpVidMem < XPDM_HEAP || g->fpVidMem >= VRAM) return FALSE;
    unsigned rows = (xpdm_sample_planes(n) + !depth) * g->wHeight;
    return g->dwBlockSizeY >= rows && rows <= (VRAM - g->fpVidMem) / (DWORD)g->lPitch;
}
#endif
static DWORD APIENTRY rs_create(PDD_CREATESURFACEDATA d)
{
    Display *display = d->lpDD->dhpdev;
    if (!display || display != primary) return DDHAL_DRIVER_NOTHANDLED;
    for (unsigned i = 0; i < d->dwSCnt; i++) {
        PDD_SURFACE_LOCAL p = d->lplpSList[i];
        PDD_SURFACE_GLOBAL g = p->lpGbl;
#ifdef RS_XPDM_DDI9
        if ((p->ddsCaps.dwCaps & DDSCAPS_OVERLAY) &&
            (!local_yuv9(p) || !packed_surface9(p->ddsCaps.dwCaps, g->wWidth, g->wHeight))) {
            d->ddRVal = DDERR_INVALIDPIXELFORMAT;
            return DDHAL_DRIVER_HANDLED;
        }
#endif
        if (p->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_SYSTEMMEMORY)) continue;
        unsigned max_x = XRES, max_y = YRES;
#ifdef RS_XPDM_TL
        if (p->ddsCaps.dwCaps & DDSCAPS_TEXTURE) max_x = max_y = image_limit8();
#ifdef RS_XPDM_DDI9
        else if (!(p->ddsCaps.dwCaps & (DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER)) &&
                 (p->ddsCaps.dwCaps & (DDSCAPS_ZBUFFER | DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN)) &&
                 !sample_type8(p)) {
            max_y = surface_rows9(display);
            max_x = xpdm_columns(max_y);
        }
#endif
#endif
        if (!g->wWidth || !g->wHeight || g->wWidth > max_x || g->wHeight > max_y) {
            d->ddRVal = DDERR_INVALIDPARAMS;
            return DDHAL_DRIVER_HANDLED;
        }
        BOOL z = !!(p->ddsCaps.dwCaps & DDSCAPS_ZBUFFER);
        BOOL tex = !!(p->ddsCaps.dwCaps & DDSCAPS_TEXTURE);
#ifdef RS_XPDM_DDI9
        if (z && tex && (p->dwFlags & DDRAWISURF_HASPIXELFORMAT) && !sample_type8(p) &&
            !(cube_flags8(p) & (DDSCAPS2_VOLUME | DDSCAPS2_CUBEMAP)) && !automatic9(p) &&
            depth_texture9(display, &g->ddpfSurface, p->ddsCaps.dwCaps, g->wWidth, g->wHeight))
            tex = FALSE; // Allocate a depth surface, with no colour mip tail.
        if (p->lpSurfMore && (p->lpSurfMore->ddsCapsEx.dwCaps2 & DDSCAPS2_VOLUME)) {
            if (!tex || z || !reserve_volume9(display, p)) {
                d->ddRVal = DDERR_INVALIDPIXELFORMAT;
                return DDHAL_DRIVER_HANDLED;
            }
            continue;
        }
#endif
        if ((tex && (z || !texture_surface(display, p))) ||
            (z && (!(p->dwFlags & DDRAWISURF_HASPIXELFORMAT) || !depth_format(&g->ddpfSurface)))) {
            d->ddRVal = DDERR_INVALIDPIXELFORMAT;
            return DDHAL_DRIVER_HANDLED;
        }
        unsigned bytes = z ? depth_size8(&g->ddpfSurface) : (tex || display->bpp == 16 ? 2 : 4);
#ifdef RS_XPDM_DDI9
        if (!tex && local_yuv9(p)) {
            if (!packed_surface9(p->ddsCaps.dwCaps, g->wWidth, g->wHeight) || sample_type8(p)) {
                d->ddRVal = DDERR_INVALIDPIXELFORMAT;
                return DDHAL_DRIVER_HANDLED;
            }
            bytes = 2;
        } else if (!tex && !z && display->fp_targets && local_target_bytes9(local_format(display, p))) {
            if ((sample_type8(p) && (local_format(display, p) != RS8_565 || !samples565_9())) ||
                (p->ddsCaps.dwCaps & DDSCAPS_FLIP)) {
                d->ddRVal = DDERR_INVALIDPIXELFORMAT;
                return DDHAL_DRIVER_HANDLED;
            }
            bytes = rs8_target_bytes(local_format(display, p));
        }
#endif
#ifdef RS_XPDM_DX8
        if (tex) {
            DWORD format = local_format(display, p);
#ifdef RS_XPDM_DDI9
            if ((rs8_index_bytes(format) || rs8_pair_format(format)) &&
                ((rs8_pair_format(format) && sample_type8(p)) || automatic9(p) ||
                 (cube_flags8(p) & (DDSCAPS2_VOLUME | DDSCAPS2_CUBEMAP)) ||
                 (p->ddsCaps.dwCaps & DDSCAPS_3DDEVICE))) {
                d->ddRVal = DDERR_INVALIDPIXELFORMAT;
                return DDHAL_DRIVER_HANDLED;
            }
#endif
#ifdef RS_XPDM_TL
            unsigned block = rs8_block_bytes(format);
            if (block) {
                // One allocation per mip in the DirectDraw local heap.
                g->fpVidMem = DDHAL_PLEASEALLOC_BLOCKSIZE;
                g->lPitch = ((g->wWidth + 3) / 4) * block;
                g->dwBlockSizeX = g->lPitch;
                g->dwBlockSizeY = rs8_rows(format, g->wHeight);
#ifdef RS_XPDM_DDI9
                reserve_mips9(display, p, format);
#endif
                continue;
            }
#endif
            bytes = rs8_pixel_bytes(format);
        }
#endif
        g->lPitch = (g->wWidth * bytes + 15) & ~15;
        g->fpVidMem = DDHAL_PLEASEALLOC_BLOCKSIZE;
        g->dwBlockSizeX = g->lPitch;
        g->dwBlockSizeY = g->wHeight;
#ifdef RS_XPDM_GPU
        DWORD type = sample_type8(p);
        if (!tex && type) {
            unsigned n = xpdm_sample_count(type);
            if (!display->multisample || !n ||
#ifdef RS_XPDM_DDI9
                (z && (float_depth9(&g->ddpfSurface) ||
                       (!display->d24fs8_ms && float_stencil9(&g->ddpfSurface)))) ||
                (n == 9 && !display->samples9) ||
#endif
                (!z && !(p->ddsCaps.dwCaps & DDSCAPS_3DDEVICE))) {
                d->ddRVal = DDERR_INVALIDPARAMS;
                return DDHAL_DRIVER_HANDLED;
            }
            g->dwBlockSizeY *= xpdm_sample_planes(n) + !z;
        }
#endif
#ifdef RS_XPDM_DDI9
        if (tex) reserve_mips9(display, p, local_format(display, p));
#endif
    }
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_NOTHANDLED;
}

#ifdef RS_XPDM_DDI9
// A windowed back buffer can have alpha while the 32-bit desktop
// ignores its high byte. Keep this exception off both scan pages.
static BOOL window_argb9(const Display *p, PDD_SURFACE_LOCAL s)
{
    DWORD caps = s->ddsCaps.dwCaps;
    return p->argb && p->bpp == 32 && s->lpGbl->fpVidMem >= XPDM_HEAP &&
           (caps & DDSCAPS_3DDEVICE) && !(caps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP)) &&
           local_format(p, s) == RS8_8888;
}
#endif

// Only native RGB rectangles in this adapter's VRAM.
// Never follow a DD application address or use a primary's pitch for a
// different surface. Unknown operations return to the runtime.
static PDD_SURFACE_GLOBAL video_surface(const Display *p, PDD_SURFACE_LOCAL s, const RECTL *r)
{
    if (!s || !s->lpGbl || !(s->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) ||
        (s->ddsCaps.dwCaps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE)))
        return NULL;
    PDD_SURFACE_GLOBAL g = s->lpGbl;
    if (r->left < 0 || r->top < 0 || r->right <= r->left || r->bottom <= r->top ||
        (DWORD)r->right > g->wWidth || (DWORD)r->bottom > g->wHeight)
        return NULL;
    if ((s->dwFlags & DDRAWISURF_HASPIXELFORMAT) &&
        (g->ddpfSurface.dwFlags != DDPF_RGB || g->ddpfSurface.dwRGBBitCount != p->bpp)) {
#ifdef RS_XPDM_DDI9
        if (!window_argb9(p, s)) return NULL;
#else
        return NULL;
#endif
    }
    if (!g->fpVidMem) {
        // A flip can put the initial primary address on a back buffer.
        if (!(s->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP))) return NULL;
        return g->lPitch == (LONG)p->pitch && g->wWidth == p->width && g->wHeight == p->height ? g : NULL;
    }
    return heap_rows_valid(g->fpVidMem, g->wWidth, g->wHeight, g->lPitch, p->bpp / 8,
                           surface_rows9(p)) ? g : NULL;
}
static BYTE *pixel(Display *p, PDD_SURFACE_GLOBAL g, LONG x, LONG y)
{
    return (BYTE *)p->bits + g->fpVidMem + y * g->lPitch + x * (p->bpp / 8);
}
static BOOL can_flip(const Display *p)
{
    return p && p == primary && p->registers &&
           (p->bpp == 16 || (p->bpp == 32 && p->registers[19] == 0x888));
}
static BOOL scan_page(Display *p, DWORD base)
{
    if (!can_flip(p)) return FALSE;
    p->registers[17] = base;
    return p->registers[17] == base;
}
#ifdef RS_XPDM_GPU
#include "flip8.h"
#include "glide8.h"

static DWORD glide_swap_for(DWORD target);

static DWORD raster_sample(Display *p)
{
    return can_flip(p) && p->raster ? p->registers[ND2_RASTER_STATUS / 4] : 0;
}

static BOOL queue_supported(const Display *p)
{
    return can_flip(p) && p->wait_flip && p->raster && p->registers[ND2_QUEUE_FLIP / 4] == ND2_QUEUE_V1;
}

// DirectDraw exchanges the surface addresses immediately after DdFlip.
// Neither page is available for locking or blitting until the old front
// has left scanout. Unrelated surfaces keep the normal runtime mapping.
static BOOL flip_surface(PDD_SURFACE_LOCAL s)
{
    return s && (s->ddsCaps.dwCaps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP |
                                      DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER));
}

static BOOL flip_busy_locked(Display *p, BOOL poll)
{
    if (!p || p != primary || !p->pending_flip || !can_flip(p)) return FALSE;
    // Only one device read per callback. Let the runtime retry a
    // busy page. Explicit nonblocking requests never idle the CPU.
    if (p->registers[(poll ? ND2_FLIP_POLL : ND2_GPU_STATE) / 4] == ND2_GPU_FLIP) return TRUE;
    p->pending_flip = FALSE;
    return FALSE;
}

static BOOL flip_busy(Display *p, BOOL poll)
{
    EngAcquireSemaphore(lock);
    BOOL busy = flip_busy_locked(p, poll);
    EngReleaseSemaphore(lock);
    return busy;
}

#ifdef RS_XPDM_DDI9
static void lock_auto9(PDD_SURFACE_LOCAL s);
static DWORD lock_texture9(PDD_LOCKDATA d);
#endif

static DWORD APIENTRY rs_lock(PDD_LOCKDATA d)
{
#ifdef RS_XPDM_DDI9
    PDD_SURFACE_LOCAL s = d->lpDDSurface;
    if (s && s->lpGbl && (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) &&
        (s->ddsCaps.dwCaps & DDSCAPS_ZBUFFER) &&
        (float_stencil9(&s->lpGbl->ddpfSurface) || unorm_depth32(&s->lpGbl->ddpfSurface))) {
        d->ddRVal = DDERR_CANTLOCKSURFACE;
        return DDHAL_DRIVER_HANDLED;
    }
    if (d->bHasRect && s && s->lpGbl && (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) &&
        (s->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) && !(s->ddsCaps.dwCaps & DDSCAPS_TEXTURE) &&
        (local_yuv9(s) || float_depth9(&s->lpGbl->ddpfSurface))) {
        // DirectDraw does not know the left offset of a FOURCC subrect.
        PDD_SURFACE_GLOBAL g = s->lpGbl;
        RECTL r = d->rArea;
        d->ddRVal = DDERR_INVALIDPARAMS;
        BOOL depth = float_depth9(&g->ddpfSurface);
        DWORD bytes = depth ? 4 : 2;
        DWORD caps = s->ddsCaps.dwCaps;
        BOOL valid = depth ? primary && primary->d32f && (caps & DDSCAPS_ZBUFFER) &&
                             !(caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_NONLOCALVIDMEM)) && !sample_type8(s)
                           : packed_surface9(caps, g->wWidth, g->wHeight);
        if (valid && heap_rows_valid(g->fpVidMem, g->wWidth, g->wHeight, g->lPitch,
                                     bytes, depth ? surface_rows9(primary) : YRES) &&
            r.left >= 0 && r.right > r.left && (DWORD)r.right <= g->wWidth &&
            r.top >= 0 && r.bottom > r.top && (DWORD)r.bottom <= g->wHeight &&
            d->fpProcess >= 0x10000 && d->fpProcess <= 0x7fff0000u - VRAM) {
            d->lpSurfData = (LPVOID)(d->fpProcess + g->fpVidMem + r.top*g->lPitch + bytes*r.left);
            d->ddRVal = DD_OK;
        }
        return DDHAL_DRIVER_HANDLED;
    }
    if (d->bHasRect && s && s->lpGbl && (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) &&
        (s->lpGbl->ddpfSurface.dwFlags & DDPF_FOURCC) &&
        (s->ddsCaps.dwCaps & (DDSCAPS_VIDEOMEMORY | DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY |
                              DDSCAPS_NONLOCALVIDMEM)) == (DDSCAPS_VIDEOMEMORY | DDSCAPS_TEXTURE))
        return lock_texture9(d);
    if (s && s->lpSurfMore && s->lpGbl && !(d->dwFlags & DDLOCK_READONLY) &&
        (s->ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY) &&
        (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_AUTOGENMIPMAP))
        lock_auto9(s);
#endif
    if (!flip_surface(d->lpDDSurface) || !flip_busy(d->lpDD->dhpdev, !(d->dwFlags & DDLOCK_DONOTWAIT)))
        return DDHAL_DRIVER_NOTHANDLED;
    d->ddRVal = DDERR_WASSTILLDRAWING;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD wait_edge(Display *p, DWORD first, BOOL begin)
{
    // Keep a lost mode or a stopped device from hanging the desktop.
    if (!(first & ND2_RASTER_VALID)) return 0;
    for (unsigned n = 0; n < 131072; ++n) {
        DWORD sample = p->registers[ND2_RASTER_POLL / 4];
        if (!(sample & ND2_RASTER_VALID)) break;
        if (rs_raster_edge(first, sample, begin)) return sample;
    }
    return 0;
}

static DWORD APIENTRY rs_scan_line(PDD_GETSCANLINEDATA d)
{
    EngAcquireSemaphore(lock);
    DWORD sample = raster_sample(d->lpDD->dhpdev);
    EngReleaseSemaphore(lock);
    if (!(sample & ND2_RASTER_VALID)) return DDHAL_DRIVER_NOTHANDLED;
    d->dwScanLine = (sample & ND2_VBLANK) ? 0 : sample & ND2_LINE;
    d->ddRVal = (sample & ND2_VBLANK) ? DDERR_VERTICALBLANKINPROGRESS : DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY rs_wait_blank(PDD_WAITFORVERTICALBLANKDATA d)
{
    Display *p = d->lpDD->dhpdev;
    if (d->dwFlags != DDWAITVB_I_TESTVB && d->dwFlags != DDWAITVB_BLOCKBEGIN &&
        d->dwFlags != DDWAITVB_BLOCKEND) return DDHAL_DRIVER_NOTHANDLED;
    EngAcquireSemaphore(lock);
    DWORD sample = raster_sample(p);
    if (d->dwFlags != DDWAITVB_I_TESTVB)
        sample = wait_edge(p, sample, d->dwFlags == DDWAITVB_BLOCKBEGIN);
    EngReleaseSemaphore(lock);
    d->bIsInVB = !!(sample & ND2_VBLANK);
    d->ddRVal = sample & ND2_RASTER_VALID ? DD_OK : DDERR_GENERIC;
    return DDHAL_DRIVER_HANDLED;
}
#endif
#ifdef RS_XPDM_GPU
#include "flip8.inc"
#ifdef RS_XPDM_DDI9
static BOOL packet8(volatile ULONG *port, DWORD op, const void *p);
#include "overlay9.inc"
#endif
#endif
static void flip_target(DWORD nextBack, DWORD newFront, DWORD backHandle, DWORD frontHandle, BOOL rotating);
static DWORD APIENTRY rs_flip(PDD_FLIPDATA d)
{
    Display *p = d->lpDD->dhpdev;
    if (!can_flip(p)) return DDHAL_DRIVER_NOTHANDLED;
    DWORD allowed = DDFLIP_WAIT | DDFLIP_DONOTWAIT | DDFLIP_NOVSYNC;
#ifdef RS_XPDM_GPU
    unsigned interval = d->dwFlags >> 24;
    // The NT5 runtime also sends 1 << 24 for DEFAULT and ONE when
    // FLIPINTERVAL is enabled. Some SDKs name only intervals 2..4.
    if (p->raster && !(d->dwFlags & DDFLIP_NOVSYNC) && interval >= 1 && interval <= 4)
        allowed |= DDFLIP_INTERVAL2 | DDFLIP_INTERVAL3 | DDFLIP_INTERVAL4;
#endif
    if (d->dwFlags & ~allowed) return DDHAL_DRIVER_NOTHANDLED;
#ifdef RS_XPDM_DDI9
    if (d->lpSurfCurr && (d->lpSurfCurr->ddsCaps.dwCaps & DDSCAPS_OVERLAY))
        return flip_overlay9(p, d);
#endif
    RECTL full = {0, 0, (LONG)p->width, (LONG)p->height};
    PDD_SURFACE_GLOBAL front = video_surface(p, d->lpSurfCurr, &full);
    PDD_SURFACE_GLOBAL back = video_surface(p, d->lpSurfTarg, &full);
    d->ddRVal = DDERR_INVALIDPARAMS;
    if (!front || !back || front->lPitch != (LONG)p->pitch || back->lPitch != (LONG)p->pitch ||
        front->wHeight != p->height || back->wHeight != p->height || front->wWidth != p->width ||
        back->wWidth != p->width ||
        (front->fpVidMem < back->fpVidMem + p->height * p->pitch &&
         back->fpVidMem < front->fpVidMem + p->height * p->pitch))
        return DDHAL_DRIVER_HANDLED;
    PDD_SURFACE_LOCAL writable = d->lpSurfCurr;
#ifdef RS_XPDM_GPU
    writable = flip_successor(d->lpSurfCurr, d->lpSurfTarg);
    if (writable != d->lpSurfCurr) {
        PDD_SURFACE_GLOBAL g = video_surface(p, writable, &full);
        DWORD size = p->height * p->pitch;
        if (!g || g->lPitch != (LONG)p->pitch || g->wWidth != p->width || g->wHeight != p->height ||
            (g->fpVidMem < front->fpVidMem + size && front->fpVidMem < g->fpVidMem + size) ||
            (g->fpVidMem < back->fpVidMem + size && back->fpVidMem < g->fpVidMem + size))
            return DDHAL_DRIVER_HANDLED;
    }
#endif
    EngAcquireSemaphore(lock);
    BOOL queued = FALSE;
    BOOL exchange = FALSE;
#ifdef RS_XPDM_GPU
    DWORD blank = 0;
    BOOL active = can_flip(p);
    DWORD state = active ? p->registers[ND2_GPU_STATE / 4] : 0;
    if (!active || !rs_can_switch(state, back->fpVidMem, d->dwFlags & DDFLIP_DONOTWAIT)) {
        d->ddRVal = DDERR_WASSTILLDRAWING;
        EngReleaseSemaphore(lock);
        return DDHAL_DRIVER_HANDLED;
    }
    BOOL immediate = (d->dwFlags & DDFLIP_NOVSYNC) != 0;
    DWORD request = glide_swap_for(back->fpVidMem);
    if (rs8_glide_page_valid(request)) {
        // Rotate DirectDraw's chain for a front draw or lock. Keep the CRT,
        // phase anchor and status of real presentation requests untouched.
        DWORD scan = p->registers[ND2_SCAN / 4];
        if (!p->front565 || !rs8_glide_page_matches(request, scan, front->fpVidMem,
                                                    back->fpVidMem, writable->lpGbl->fpVidMem)) {
            d->ddRVal = DDERR_GENERIC;
            EngReleaseSemaphore(lock);
            return DDHAL_DRIVER_HANDLED;
        }
        exchange = immediate = TRUE;
    }
    if (rs8_glide_swap_valid(request)) {
        interval = request & 255u;
        immediate = !interval;
    }
    if (p->raster && !immediate) {
        blank = raster_sample(p);
        if (!interval) interval = 1;
        if (rs_can_queue(p->last_blank, blank, interval, d->dwFlags & DDFLIP_DONOTWAIT) &&
            queue_supported(p) && p->registers[ND2_SCAN / 4] == front->fpVidMem) {
            p->registers[ND2_QUEUE_FLIP / 4] = back->fpVidMem;
            queued = p->registers[ND2_SCAN / 4] == back->fpVidMem;
            if (queued) blank |= ND2_VBLANK;
        }
        for (unsigned i = 0; i < interval && (blank & ND2_RASTER_VALID) && !(d->dwFlags & DDFLIP_DONOTWAIT) &&
             !rs_blank_due(p->last_blank, blank, interval); ++i)
            blank = wait_edge(p, blank, TRUE);
        if (!rs_blank_due(p->last_blank, blank, interval)) {
            d->ddRVal = blank ? DDERR_WASSTILLDRAWING : DDERR_GENERIC;
            EngReleaseSemaphore(lock);
            return DDHAL_DRIVER_HANDLED;
        }
    }
#endif
    if (exchange || queued || scan_page(p, back->fpVidMem)) {
#ifdef RS_XPDM_GPU
        if (!exchange) {
            p->last_blank = blank;
            p->pending_flip = queued || (p->wait_flip && state == (ND2_GPU_IMAGE | back->fpVidMem));
        }
#endif
        PDD_SURFACE_MORE more = writable->lpSurfMore;
        PDD_SURFACE_MORE next = d->lpSurfTarg->lpSurfMore;
        flip_target(writable->lpGbl->fpVidMem, back->fpVidMem, more ? more->dwSurfaceHandle : 0,
                    next ? next->dwSurfaceHandle : 0, writable != d->lpSurfCurr);
        d->ddRVal = DD_OK;
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_flip_status(PDD_GETFLIPSTATUSDATA d)
{
    d->ddRVal = DDERR_INVALIDPARAMS;
    if (d->dwFlags != DDGFS_CANFLIP && d->dwFlags != DDGFS_ISFLIPDONE) return DDHAL_DRIVER_HANDLED;
#ifdef RS_XPDM_GPU
    Display *p = d->lpDD->dhpdev;
    EngAcquireSemaphore(lock);
#ifdef RS_XPDM_DDI9
    if (d->lpDDSurface && (d->lpDDSurface->ddsCaps.dwCaps & DDSCAPS_OVERLAY)) {
        if (overlay_available9(p) && overlay_source9(d->lpDDSurface)) d->ddRVal = DD_OK;
    } else
#endif
    if (can_flip(p)) {
        ULONG state = p->registers[ND2_GPU_STATE / 4];
        d->ddRVal = rs_flip_ready(state, d->dwFlags == DDGFS_CANFLIP) ? DD_OK : DDERR_WASSTILLDRAWING;
    }
    EngReleaseSemaphore(lock);
#else
    d->ddRVal = DD_OK;
#endif
    return DDHAL_DRIVER_HANDLED;
}
#ifndef RS_XPDM_DDI9
static DWORD APIENTRY rs_flip_gdi(PDD_FLIPTOGDISURFACEDATA d)
{
    Display *p = d->lpDD->dhpdev;
    EngAcquireSemaphore(lock);
    d->ddRVal =
        !d->dwToGDI || (p && p == primary && (!can_flip(p) || scan_page(p, 0))) ? DD_OK : DDERR_GENERIC;
#ifdef RS_XPDM_GPU
    if (d->dwToGDI && d->ddRVal == DD_OK && p && p == primary) {
        p->last_blank = 0;
        p->pending_flip = FALSE;
    }
#endif
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
#endif
static ND2Plane plane(PDD_SURFACE_GLOBAL g, RECTL crop)
{
    return (ND2Plane){g->fpVidMem, g->lPitch, g->wWidth, g->wHeight, crop.left, crop.top};
}

// Local video memory only. The host consumes this bounded request
// synchronously, with the same mapping lock used by GDI and D3D.
// Older cores can decline it, leaving the in-guest path available.
static BOOL submit_rectangle_locked(Display *p, ND2Rect *q)
{
    if (!p->registers) return FALSE;
    if (!q->version) q->version = ND2_RECT_VERSION;
    q->size = sizeof(*q);
#ifdef RS_XPDM_DDI9
    if (nd2_dual_key(q->version)) q->size = sizeof(ND2DualRect);
#endif
    q->bits = p->bpp;
    __asm__ volatile("" ::: "memory");
#ifdef RS_XPDM_DDI9
    // A restored guest can remember a newer host. Never send the
    // old write-only port and then trust an unrelated success at +3c.
    if (p->dd_submit) {
        p->registers[ND2_RECT_PORT / 4] = (ULONG)q;
        ULONG result = p->registers[ND2_RECT_PORT / 4];
        __asm__ volatile("" ::: "memory");
        // A zero reply means the port was ignored. Older cores can
        // still handle a source key via the original command pair.
        // A tagged error must not submit the same transfer twice.
        if (result) return result == (ND2_GDI_RESULT | ND2_OK);
        p->dd_submit = FALSE;
    }
#endif
    p->registers[13] = (ULONG)q;
    p->registers[14] = ND2_RECT;
    ULONG status = p->registers[15];
    __asm__ volatile("" ::: "memory");
    return status == 1;
}
#ifdef RS_XPDM_DDI9
// A destination key admits matching RGB pixels. A source key skips
// matches. Validate each side independently and decline colour ranges.
enum { DD_SRC_KEYS = DDBLT_KEYSRC | DDBLT_KEYSRCOVERRIDE,
       DD_DST_KEYS = DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE };

static BOOL blt_key(const Display *p, PDD_BLTDATA d, DWORD flags, DWORD *value)
{
    PDD_SURFACE_LOCAL src = d->lpDDSrcSurface, dst = d->lpDDDestSurface;
    if (!src || !dst || !src->lpGbl || !dst->lpGbl ||
        (flags & ~(DD_SRC_KEYS | DD_DST_KEYS | DDBLT_ROP))) return FALSE;
    if (((src->dwFlags & DDRAWISURF_HASPIXELFORMAT) && src->lpGbl->ddpfSurface.dwFlags != DDPF_RGB) ||
        ((dst->dwFlags & DDRAWISURF_HASPIXELFORMAT) && dst->lpGbl->ddpfSurface.dwFlags != DDPF_RGB))
        return FALSE;
    DDCOLORKEY key;
    switch (flags & (DD_SRC_KEYS | DD_DST_KEYS)) {
    case DDBLT_KEYSRC:
        if (!p->dd_source_key || !(src->dwFlags & DDRAWISURF_HASCKEYSRCBLT)) return FALSE;
        key = src->ddckCKSrcBlt;
        break;
    case DDBLT_KEYSRCOVERRIDE:
        if (!p->dd_source_key) return FALSE;
        key = d->bltFX.ddckSrcColorkey;
        break;
    case DDBLT_KEYDEST:
        if (!p->dd_dest_key) return FALSE;
        key = dst->ddckCKDestBlt;
        break;
    case DDBLT_KEYDESTOVERRIDE:
        if (!p->dd_dest_key) return FALSE;
        key = d->bltFX.ddckDestColorkey;
        break;
    default: return FALSE;
    }
    DWORD mask = p->bpp == 16 ? 0xffffu : 0xffffffu;
    *value = key.dwColorSpaceLowValue & mask;
    return *value == (key.dwColorSpaceHighValue & mask);
}
#endif

static DWORD blt_locked(PDD_BLTDATA d)
{
    Display *p = d->lpDD->dhpdev;
    DWORD format = d->dwFlags & ~DDBLT_WAIT;
    if (!p || p != primary || !p->bits || d->IsClipped) return DDHAL_DRIVER_NOTHANDLED;
    DWORD rop = (format & DDBLT_ROP) ? d->bltFX.dwROP : SRCCOPY;
#ifdef RS_XPDM_DDI9
    DWORD key = 0, second = 0, mirror = 0;
    if (format & DDBLT_DDFX) {
        DWORD fx = d->bltFX.dwDDFX;
        if (!p->dd_mirror || !fx || (fx & ~(DDBLTFX_MIRRORLEFTRIGHT | DDBLTFX_MIRRORUPDOWN)) ||
            (format & ~(DDBLT_ROP | DDBLT_DDFX | DD_SRC_KEYS | DD_DST_KEYS)))
            return DDHAL_DRIVER_NOTHANDLED;
        if (fx & DDBLTFX_MIRRORLEFTRIGHT) mirror |= ND2_RECT_MIRROR_X;
        if (fx & DDBLTFX_MIRRORUPDOWN) mirror |= ND2_RECT_MIRROR_Y;
        format = (format & ~DDBLT_DDFX) | DDBLT_ROP;
    }
    BOOL dest_key = (format & DD_DST_KEYS) != 0;
    BOOL source_key = (format & DD_SRC_KEYS) != 0;
    BOOL dual = dest_key && source_key;
    BOOL keyed = dest_key || source_key;
    if (keyed) {
        if (dual) {
            if (!p->dd_dual_key || !blt_key(p, d, format & ~DD_DST_KEYS, &key) ||
                !blt_key(p, d, format & ~DD_SRC_KEYS, &second)) return DDHAL_DRIVER_NOTHANDLED;
        } else if (!blt_key(p, d, format, &key)) return DDHAL_DRIVER_NOTHANDLED;
        format = DDBLT_ROP;
    }
#endif
#ifdef RS_XPDM_GPU
    if ((flip_surface(d->lpDDDestSurface) ||
         (format == DDBLT_ROP && flip_surface(d->lpDDSrcSurface))) && flip_busy_locked(p, d->dwFlags & DDBLT_WAIT)) {
        d->ddRVal = DDERR_WASSTILLDRAWING;
        return DDHAL_DRIVER_HANDLED;
    }
#endif
    RECTL r = d->rDest;
    PDD_SURFACE_GLOBAL target = video_surface(p, d->lpDDDestSurface, &r);
    if (!target) return DDHAL_DRIVER_NOTHANDLED;
    LONG w = r.right - r.left, h = r.bottom - r.top;
    ND2Rect q = {.width = w, .height = h, .target = plane(target, r)};
    if (format == DDBLT_COLORFILL) {
        q.operation = ND2_RECT_FILL;
        q.color = d->bltFX.dwFillColor;
        if (!submit_rectangle_locked(p, &q)) {
            for (LONG y = 0; y < h; y++) {
                BYTE *row = pixel(p, target, r.left, r.top + y);
                if (p->bpp == 16) {
                    for (LONG x = 0; x < w; x++) ((USHORT *)row)[x] = (USHORT)d->bltFX.dwFillColor;
                } else {
                    for (LONG x = 0; x < w; x++) ((ULONG *)row)[x] = d->bltFX.dwFillColor;
                }
            }
        }
    } else if (format == DDBLT_ROP && (rop == SRCCOPY || rop == (SRCCOPY & 0xffff0000u))) {
        // The NT 5 runtime can pass just the ROP3 byte (0xcc0000).
        RECTL s = d->rSrc;
        PDD_SURFACE_GLOBAL source = video_surface(p, d->lpDDSrcSurface, &s);
        if (!source) return DDHAL_DRIVER_NOTHANDLED;
        LONG sw = s.right - s.left, sh = s.bottom - s.top;
        BOOL stretch = sw != w || sh != h;
#ifdef RS_XPDM_DDI9
        if (stretch && !p->dd_stretch) return DDHAL_DRIVER_NOTHANDLED;
#else
        if (stretch) return DDHAL_DRIVER_NOTHANDLED;
#endif
        if (source->fpVidMem == target->fpVidMem) {
            if (source->lPitch != target->lPitch || source->wWidth != target->wWidth ||
                source->wHeight != target->wHeight)
                return DDHAL_DRIVER_NOTHANDLED;
        } else if (source->fpVidMem < target->fpVidMem + target->lPitch * target->wHeight &&
                   target->fpVidMem < source->fpVidMem + source->lPitch * source->wHeight)
            return DDHAL_DRIVER_NOTHANDLED;
        q.operation = ND2_RECT_COPY;
        q.source = plane(source, s);
#ifdef RS_XPDM_DDI9
        if ((mirror || stretch) && source->fpVidMem == target->fpVidMem &&
            r.left < s.right && s.left < r.right && r.top < s.bottom && s.top < r.bottom)
            return DDHAL_DRIVER_NOTHANDLED;
        if (stretch) {
            q.version = dest_key ? ND2_RECT_DD_SCALE_DEST : keyed ? ND2_RECT_DD_SCALE_KEYED : ND2_RECT_DD_SCALE;
            q.operation = ND2_RECT_POINT;
            q.width |= (DWORD)sw << 16;
            q.height |= (DWORD)sh << 16;
        } else if (keyed) q.version = dest_key ? ND2_RECT_DEST_KEYED : ND2_RECT_KEYED;
        q.operation |= mirror;
        q.color = key;
#endif
        BOOL submitted;
#ifdef RS_XPDM_DDI9
        if (dual) {
            q.version = stretch ? ND2_RECT_DD_SCALE_DUAL : ND2_RECT_DUAL_KEY;
            ND2DualRect pair = {q, second};
            submitted = submit_rectangle_locked(p, &pair.rect);
        } else
#endif
            submitted = submit_rectangle_locked(p, &q);
#ifdef RS_XPDM_DDI9
        if (!submitted && (keyed || mirror || stretch)) {
            // The runtime cannot always emulate a keyed blit between
            // video surfaces. Only take over if the restored core lacks
            // a feature the driver originally negotiated. Never turn a
            // rejection by a capable host into a successful transfer.
            if (p->dd_submit || !p->registers ||
                !missing_blt_feature(&q, p->registers[ND2_GPU_FEATURES7 / 4],
                                     p->registers[ND2_GPU_FEATURES8 / 4]) ||
                !restore_blt(pixel(p, target, r.left, r.top), pixel(p, source, s.left, s.top),
                             &q, p->bpp / 8, second)) return DDHAL_DRIVER_NOTHANDLED;
        } else
#endif
        if (!submitted) {
            BOOL backwards = source->fpVidMem == target->fpVidMem &&
                             (s.top < r.top || (s.top == r.top && s.left < r.left));
            for (LONG i = 0; i < h; i++) {
                LONG y = backwards ? h - i - 1 : i;
                BYTE *out = pixel(p, target, r.left, r.top + y);
                const BYTE *in = pixel(p, source, s.left, s.top + y);
                unsigned bytes = w * (p->bpp / 8);
                if (backwards) {
                    for (unsigned x = bytes; x > 0; --x) out[x - 1] = in[x - 1];
                } else {
                    unsigned count = bytes / 4;
                    __asm__ volatile("rep movsl" : "+D"(out), "+S"(in), "+c"(count) : : "memory");
                    if (bytes & 2) *(USHORT *)out = *(const USHORT *)in;
                }
            }
        }
        if (!target->fpVidMem) {
            xpdm_report(XP_RECT, submitted);
            xpdm_report(XP_PRESENT, ((ULONG)h << 16) | (ULONG)w);
        }
    } else
        return DDHAL_DRIVER_NOTHANDLED;
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}

static DWORD APIENTRY rs_blt(PDD_BLTDATA d)
{
    // Keep the flip check and the entire transfer together, including
    // any in-guest copy when an older host declines the command.
    EngAcquireSemaphore(lock);
    DWORD result = blt_locked(d);
    EngReleaseSemaphore(lock);
    return result;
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
    p->cards = cards;
#ifdef RS_XPDM_GPU
    RS8Packet probe = {.size = sizeof probe, .version = RS8_VERSION, .op = RS8_SCISSOR_PROBE,
                       .width = 1, .height = 1, .cards = cards};
    EngAcquireSemaphore(lock);
    BOOL shaders = p == primary;
#ifdef RS_XPDM_DDI9
    // Check the required host operation before advertising DDI 9.
    // A driver disk must remain usable when opened by an older RS.
    ND2Rect rect = {.version = ND2_RECT_VERSION, .size = sizeof rect, .operation = ND2_RECT_PROBE};
    p->ddi9 = shaders && packet8(p->registers, RS8_COMMAND, &probe) &&
              packet8(p->registers, ND2_RECT, &rect);
    DWORD features6 = p->registers[ND2_GPU_FEATURES6 / 4];
    p->tall_targets = p->ddi9 && nd2_features6(features6, ND2_TALL_TARGETS);
    p->large_targets = p->tall_targets && nd2_features6(features6, ND2_LARGE_TARGETS);
    p->index32 = p->ddi9 && nd2_features6(features6, ND2_INDEX32);
    p->opaque_blit = p->ddi9 && nd2_features6(features6, ND2_OPAQUE_BLIT);
    shaders = p->ddi9;
#endif
    // Shader model 1.x uses the same DP2 create and draw packets on
    // DDI 8 and 9. In particular Glide needs 1.4 for its second TMU.
    probe.op = RS8_PS13_PROBE;
    p->ps13 = shaders && packet8(p->registers, RS8_COMMAND, &probe);
    probe.op = RS8_PS14_PROBE;
    p->ps14 = p->ps13 && packet8(p->registers, RS8_COMMAND, &probe);
#ifdef RS_XPDM_DDI9
    probe.op = RS8_VS20_PROBE;
    p->vs20 = p->ddi9 && packet8(p->registers, RS8_COMMAND, &probe);
    probe.op = RS8_NPOT_PROBE;
    p->npot = p->ddi9 && packet8(p->registers, RS8_COMMAND, &probe);
    probe.op = RS8_PS20_PROBE;
    p->ps20 = p->vs20 && p->npot && p->ps14 && packet8(p->registers, RS8_COMMAND, &probe);
    probe.op = RS8_OUTPUT_PROBE;
    p->output_ops = p->ddi9 && packet8(p->registers, RS8_COMMAND, &probe);
    probe.op = RS8_OUTPUT9_PROBE;
    p->output9 = p->output_ops && packet8(p->registers, RS8_COMMAND, &probe);
    DWORD features = p->output9 ? p->registers[ND2_GPU_FEATURES / 4] : 0;
    p->d24s8 = nd2_features(features, ND2_D24S8);
    p->d24x4s4 = p->d24s8 && nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_D24X4S4);
    p->d15s1 = p->d24s8 && nd2_features7(p->registers[ND2_GPU_FEATURES7 / 4], ND2_D15S1);
    p->d32f = p->d24s8 && nd2_features7(p->registers[ND2_GPU_FEATURES7 / 4], ND2_FLOAT_DEPTH);
    p->d32 = p->d24s8 && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_D32);
    p->d24fs8 = p->d24s8 && nd2_features7(p->registers[ND2_GPU_FEATURES7 / 4], ND2_D24FS8);
    p->user_clip = nd2_features(features, ND2_USER_CLIP);
    DWORD more = p->ddi9 ? p->registers[ND2_GPU_FEATURES2 / 4] : 0;
    p->vs2x = p->vs20 && nd2_features2(more, ND2_VS2X);
    p->ps2b = p->ps20 && nd2_features2(more, ND2_PS2B);
    unsigned features3 = p->registers[ND2_GPU_FEATURES3 / 4];
    p->ps2a = p->ps2b && nd2_features3(features3, ND2_PS2A);
    p->ps_static = p->ps2a && nd2_features3(features3, ND2_PS2_STATIC);
    p->ps_dynamic = p->ps_static && nd2_features3(features3, ND2_PS2_DYNAMIC);
    p->vertex_formats = p->vs20 && nd2_features2(more, ND2_VERTEX_FORMATS);
    p->event_query = nd2_features2(more, ND2_QUERY_EVENT);
    p->occlusion_query = nd2_features2(more, ND2_QUERY_EVENT | ND2_QUERY_OCCLUSION);
#ifdef RS_XPDM_DDI9
    p->time_query = p->occlusion_query && nd2_features6(p->registers[ND2_GPU_FEATURES6 / 4], ND2_QUERY_TIME);
#endif
    p->mrt = p->ps20 && p->output9 && nd2_features2(more, ND2_MRT);
    p->volume = p->ps20 && nd2_features2(more, ND2_VOLUME);
    p->volume_formats = p->volume && nd2_features2(more, ND2_VOLUME_FORMATS) ? RS8_VOLUME_EXTENDED : 0;
    if (p->volume_formats && p == primary && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_SIGNED_VOLUMES))
        p->volume_formats |= RS8_VOLUME_SIGNED;
    p->autogen = p->ddi9 && p->npot && nd2_features2(more, ND2_AUTOGEN) ? RS8_AUTO_RGB32 : 0;
    if (p->autogen) {
        DWORD extensions = p->registers[ND2_GPU_FEATURES8 / 4];
        if (nd2_features8(extensions, ND2_AUTOGEN_16)) p->autogen |= RS8_AUTO_RGB16;
        if (nd2_features8(extensions, ND2_AUTOGEN_CHANNELS)) p->autogen |= RS8_AUTO_CHANNELS;
        if (nd2_features8(extensions, ND2_AUTOGEN_UNORM)) p->autogen |= RS8_AUTO_UNORM;
    }
    p->two_sided = nd2_features(features, ND2_D24S8 | ND2_TWO_SIDED);
    p->channel_textures = nd2_features(features, ND2_CHANNEL_TEXTURES);
    p->srgb = nd2_features(features, ND2_SRGB);
    p->argb = nd2_features(features, ND2_ARGB_TARGET);
    p->alpha_blend = nd2_features(features, ND2_ARGB_TARGET | ND2_SEPARATE_ALPHA);
#else
    // DDI 8 uses the same compact stage descriptor for 2D sampling.
    // It has no DDI 9 output probes or shader model 2 state.
    DWORD features = p == primary ? p->registers[ND2_GPU_FEATURES / 4] : 0;
    DWORD more = p == primary ? p->registers[ND2_GPU_FEATURES2 / 4] : 0;
    DWORD features3 = p == primary ? p->registers[ND2_GPU_FEATURES3 / 4] : 0;
#endif
    p->multisample = nd2_features2(more, ND2_MULTISAMPLE);
#ifdef RS_XPDM_DDI9
    p->samples9 = p->ddi9 && p->multisample && nd2_features6(features6, ND2_MULTISAMPLE9);
    p->d24fs8_ms = p->d24fs8 && p->multisample &&
                   nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_D24FS8_MS);
#endif
    p->address_modes = nd2_features(features, ND2_ADDRESS_MODES);
    p->glide_depth = nd2_features(features, ND2_GLIDE_DEPTH);
    p->glide_mips = nd2_features(features, ND2_GLIDE_MIPS);
    p->glide_tmu = p->ps14 && p->glide_mips && p->address_modes && nd2_features2(more, ND2_GLIDE_TMU);
    p->glide_fog = p->glide_mips && nd2_features2(more, ND2_GLIDE_FOG);
    p->table_fog = nd2_features2(more, ND2_TABLE_FOG);
    p->front565 = nd2_features(features, ND2_FRONT_565);
    p->sampler_lod = nd2_features(features, ND2_SAMPLER_LOD);
    p->glide_combine = p == primary && p->glide_tmu && p->sampler_lod &&
                       nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_COMBINE);
    p->texture4k = p->sampler_lod && nd2_features3(features3, ND2_TEXTURE_4K);
    p->projected = p->ps14 && nd2_features3(features3, ND2_PROJECTED);
    p->anisotropy = !nd2_features(features, ND2_ANISOTROPY) ? 0 :
                    nd2_features3(features3, ND2_ANISOTROPY16) ? RS8_MAX_ANISOTROPY : 8;
    p->sm3 = p->ps20 && p->output9 && nd2_sm30(features, more, features3);
    p->float_textures = p->sm3 && p->channel_textures && nd2_features3(features3, ND2_FLOAT_TEXTURES);
#ifdef RS_XPDM_DDI9
    if (p->autogen && p->float_textures && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_AUTOGEN_FLOAT))
        p->autogen |= RS8_AUTO_FLOAT;
#endif
    p->fp_targets = p->float_textures && p->mrt && nd2_features3(features3, ND2_FLOAT_TARGETS);
    p->independent_bits = p->fp_targets && nd2_features3(features3, ND2_MIXED_TARGETS);
    p->glide_dither = p->glide_mips && nd2_features3(features3, ND2_GLIDE_DITHER);
    DWORD features4 = p == primary ? p->registers[ND2_GPU_FEATURES4 / 4] : 0;
    p->glide_alpha = p->glide_dither && p->glide_depth && p->sampler_lod &&
                     nd2_features4(features4, ND2_GLIDE_AUX_ALPHA);
    p->coordinate_wrap = p == primary && nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_COORD_WRAP);
    p->cube_anisotropy = p == primary && p->anisotropy && p->sampler_lod &&
                         nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_CUBE_ANISOTROPY);
    p->matrix_palette = nd2_features4(features4, ND2_MATRIX_PALETTE);
    p->vertex_tween = nd2_features4(features4, ND2_VERTEX_TWEEN);
    p->texture_blend = nd2_features4(features4, ND2_TEXTURE_BLEND);
    p->texture_inputs = nd2_features4(features4, ND2_TEXTURE_INPUTS);
    p->premodulate = nd2_features4(features4, ND2_PREMODULATE);
    p->lines = nd2_features3(features3, ND2_LINES);
    p->polygon_fill = nd2_features3(features3, ND2_LINES | ND2_POLYGON_FILL);
#ifdef RS_XPDM_DDI9
    p->front8888 = p == primary && p->ddi9 && p->front565 && p->output9 && p->d24s8 &&
                   p->argb && p->alpha_blend && nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_FRONT_8888);
    p->glide_z24 = p->front8888 && p->glide_depth && p->glide_mips && p->output_ops &&
                   nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_Z24);
    p->glide_prefog = p->glide_z24 && p->glide_fog &&
                      nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_PREFOG);
    p->fixed8 = p == primary && p->ps20 &&
                nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_FIXED8);
    DWORD dd_features = p->registers[ND2_GPU_FEATURES7 / 4];
    p->dd_source_key = p->ddi9 && nd2_features7(dd_features, ND2_DD_SOURCE_KEY);
    p->dd_dest_key = p->dd_source_key && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_DD_DEST_KEY);
    p->dd_dual_key = p->dd_dest_key && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_DD_DUAL_KEY);
    p->dd_submit = p->ddi9 && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_DD_REPLY);
    p->dd_stretch = p->ddi9 && nd2_features7(dd_features, ND2_DD_STRETCH);
    // NT5 can reject combined stretch and reflection when only reflection
    // is exposed. Leave both with the runtime on an older host.
    p->dd_mirror = p->dd_stretch && nd2_features7(dd_features, ND2_DD_MIRROR);
    p->shadow_depths = 0;
    if (p->ddi9 && p->fixed8 && p->d24s8 && nd2_features7(dd_features, ND2_DEPTH_TEXTURES)) {
        p->shadow_depths = (1u << SURFACE_D16) | (1u << SURFACE_D24S8) | (1u << SURFACE_D24X8);
        if (p->d15s1 && p->d24x4s4 && nd2_features7(dd_features, ND2_PACKED_SHADOWS))
            p->shadow_depths |= (1u << SURFACE_D15S1) | (1u << SURFACE_D24X4S4);
        if (p->d32f && nd2_features7(dd_features, ND2_FLOAT_SHADOW))
            p->shadow_depths |= 1u << SURFACE_D32F;
        if (p->d24fs8 && nd2_features7(dd_features, ND2_D24FS8_SHADOW))
            p->shadow_depths |= 1u << SURFACE_D24FS8;
        if (p->d32 && nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_D32_SHADOW))
            p->shadow_depths |= 1u << SURFACE_D32;
    }
    p->srgb_channels = p == primary && p->ddi9 && p->srgb &&
                       nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_SRGB_CHANNELS);
    p->packed_rgb = p == primary && p->ddi9 && p->ps20 &&
                    nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_PACKED_RGB);
    p->wrap_sm3 = p->sm3 && p->coordinate_wrap &&
                  nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_COORD_WRAP_SM3);
    p->wide_unorm = p->ddi9 && p->channel_textures && nd2_features4(features4, ND2_WIDE_UNORM);
    p->unorm_targets = p->wide_unorm && p->fp_targets && nd2_features6(features6, ND2_UNORM_TARGETS);
    p->wide_snorm = p->ddi9 && p->channel_textures && nd2_features4(features4, ND2_WIDE_SNORM);
    p->cxv8u8 = p->ddi9 && p->channel_textures && nd2_features4(features4, ND2_CXV8U8);
#ifdef RS_XPDM_DDI9
    if (p->autogen && p->wide_snorm && p->cxv8u8 && p->float_textures &&
        nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_AUTOGEN_SIGNED))
        p->autogen |= RS8_AUTO_SIGNED;
#endif
    p->vertex_cxv8u8 = p->cxv8u8 && p->sm3 && nd2_features6(features6, ND2_VERTEX_CXV8U8);
    p->indexed_textures = p->ddi9 && p->channel_textures && nd2_features4(features4, ND2_TEXTURE_PALETTE);
    p->yuv_blit = p->ddi9 && nd2_features4(features4, ND2_YUV_BLIT);
    p->volume_npot = p->volume && nd2_features4(features4, ND2_VOLUME_NPOT);
    p->volume_anisotropy = p == primary && p->volume && p->anisotropy && p->sampler_lod &&
                           nd2_features5(p->registers[ND2_GPU_FEATURES5 / 4], ND2_VOLUME_ANISOTROPY);
    p->cube_npot = p->npot && nd2_features4(features4, ND2_CUBE_NPOT);
    p->smooth_lines = nd2_features3(features3, ND2_LINES | ND2_SMOOTH_LINES);
#endif
    p->raster = nd2_features(features, ND2_RASTER);
    p->wait_flip = nd2_features(features, ND2_WAIT_FLIP);
    EngReleaseSemaphore(lock);
#endif
#ifdef RS_XPDM_DDI9
    *n = display_bytes(p) > VRAM ? 2 : 1;
#else
    *n = 1;
#endif
    *fourcc = 0;
#ifdef RS_XPDM_DDI9
    if (overlay_available9(p)) {
        *fourcc = 2;
        if (codes) {
            codes[0] = ND2_RECT_YUY2;
            codes[1] = ND2_RECT_UYVY;
        }
    }
#endif
    if (mem) {
#ifdef RS_XPDM_DDI9
        if (*n == 2) {
            // DirectDraw tries the heaps in order. Reserve the low heap
            // for surfaces, scanout and depth. Neither allocation pass
            // may put a renderable texture in the upper heap.
            zero_bytes(mem, sizeof(*mem));
            mem->dwFlags = VIDMEM_ISLINEAR;
            mem->fpStart = VRAM;
            mem->fpEnd = display_bytes(p) - 1;
            mem->ddsCaps.dwCaps = mem->ddsCapsAlt.dwCaps =
                DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PRIMARYSURFACE |
                DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_OVERLAY |
                DDSCAPS_ZBUFFER | DDSCAPS_EXECUTEBUFFER;
            ++mem;
        }
#endif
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
    v->dwDisplayWidth = p->width;
    v->dwDisplayHeight = p->height;
    v->lDisplayPitch = p->pitch;
    v->dwOffscreenAlign = v->dwZBufferAlign = v->dwTextureAlign = v->dwOverlayAlign = v->dwAlphaAlign = 16;
    v->ddpfDisplay.dwSize = sizeof(DDPIXELFORMAT);
    v->ddpfDisplay.dwFlags = DDPF_RGB;
    v->ddpfDisplay.dwRGBBitCount = p->bpp;
    v->ddpfDisplay.dwRBitMask = p->bpp == 16 ? 0xf800 : 0xff0000;
    v->ddpfDisplay.dwGBitMask = p->bpp == 16 ? 0x7e0 : 0x00ff00;
    v->ddpfDisplay.dwBBitMask = p->bpp == 16 ? 0x1f : 0x0000ff;
    DDNTCORECAPS *c = &info->ddCaps;
    c->dwSize = sizeof(*c);
    c->dwCaps = DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_3D;
    c->dwCaps2 = DDCAPS2_CANRENDERWINDOWED;
#ifdef RS_XPDM_DDI9
    if (p->dd_stretch) {
        c->dwCaps |= DDCAPS_BLTSTRETCH;
        c->dwFXCaps |= DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY |
                       DDFXCAPS_BLTSHRINKXN | DDFXCAPS_BLTSHRINKYN |
                       DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY |
                       DDFXCAPS_BLTSTRETCHXN | DDFXCAPS_BLTSTRETCHYN;
    }
    if (p->dd_mirror)
        c->dwFXCaps |= DDFXCAPS_BLTMIRRORLEFTRIGHT | DDFXCAPS_BLTMIRRORUPDOWN;
    if (p->dd_source_key) {
        c->dwCaps |= DDCAPS_COLORKEY;
        c->dwCKeyCaps |= DDCKEYCAPS_SRCBLT;
        if (p->dd_dest_key) c->dwCKeyCaps |= DDCKEYCAPS_DESTBLT;
    }
#endif
#ifdef RS_XPDM_GPU
    if (p->raster && can_flip(p)) {
        c->dwCaps |= DDCAPS_READSCANLINE;
        c->dwCaps2 |= DDCAPS2_FLIPNOVSYNC | DDCAPS2_FLIPINTERVAL;
    }
    if (p->display_ramp) c->dwCaps2 |= DDCAPS2_PRIMARYGAMMA;
#endif
    c->dwZBufferBitDepths = DDBD_16;
    c->ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                        DDSCAPS_VIDEOMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE;
    if (can_flip(p))
        c->ddsCaps.dwCaps |= DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER;
#ifdef RS_XPDM_DX8
    c->ddsCaps.dwCaps |= DDSCAPS_MIPMAP | DDSCAPS_COMPLEX;
#endif
#ifdef RS_XPDM_DDI9
    if (*fourcc) {
        c->ddsCaps.dwCaps |= DDSCAPS_OVERLAY;
        c->dwCaps |= DDCAPS_OVERLAY | DDCAPS_OVERLAYFOURCC | DDCAPS_OVERLAYSTRETCH | DDCAPS_COLORKEY;
        c->dwCKeyCaps |= DDCKEYCAPS_DESTOVERLAY | DDCKEYCAPS_DESTOVERLAYONEACTIVE;
        c->dwFXCaps |= DDFXCAPS_OVERLAYSHRINKX | DDFXCAPS_OVERLAYSHRINKY |
                       DDFXCAPS_OVERLAYSHRINKXN | DDFXCAPS_OVERLAYSHRINKYN |
                       DDFXCAPS_OVERLAYSTRETCHX | DDFXCAPS_OVERLAYSTRETCHY |
                       DDFXCAPS_OVERLAYSTRETCHXN | DDFXCAPS_OVERLAYSTRETCHYN;
        c->dwNumFourCCCodes = *fourcc;
        c->dwMaxVisibleOverlays = 1;
        c->dwCurrVisibleOverlays = p->video.format ? 1 : 0;
        c->dwMinOverlayStretch = 1000 / OVERLAY_SCALE9;
        c->dwMaxOverlayStretch = 1000 * OVERLAY_SCALE9;
    }
#endif
    c->dwVidMemTotal = display_bytes(p);
    c->dwVidMemFree = display_bytes(p) - FB_SIZE;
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
#ifdef RS_XPDM_GPU
    if (can_flip((Display *)dh) && ((Display *)dh)->raster) {
        drv->dwFlags |= DDHAL_CB32_WAITFORVERTICALBLANK | DDHAL_CB32_GETSCANLINE;
        drv->WaitForVerticalBlank = rs_wait_blank;
        drv->GetScanLine = rs_scan_line;
    }
#endif
    surface->dwSize = sizeof(*surface);
    surface->dwFlags = DDHAL_SURFCB32_BLT | DDHAL_SURFCB32_DESTROYSURFACE;
    surface->DestroySurface = rs_destroy;
    surface->Blt = rs_blt;
#ifdef RS_XPDM_DDI9
    if (overlay_available9((Display *)dh)) {
        surface->dwFlags |= DDHAL_SURFCB32_UPDATEOVERLAY | DDHAL_SURFCB32_SETOVERLAYPOSITION |
                            DDHAL_SURFCB32_SETCOLORKEY;
        surface->UpdateOverlay = rs_update_overlay9;
        surface->SetOverlayPosition = rs_move_overlay9;
        surface->SetColorKey = rs_overlay_key9;
    }
#endif
#ifdef RS_XPDM_GPU
    if (queue_supported((Display *)dh)) {
        surface->dwFlags |= DDHAL_SURFCB32_LOCK;
        surface->Lock = rs_lock;
    }
#endif
    if (can_flip((Display *)dh)) {
        surface->dwFlags |= DDHAL_SURFCB32_FLIP | DDHAL_SURFCB32_GETFLIPSTATUS;
        surface->Flip = rs_flip;
        surface->GetFlipStatus = rs_flip_status;
    }
    palette->dwSize = sizeof(*palette);
    return TRUE;
}
void APIENTRY DrvDisableDirectDraw(DHPDEV dh)
{
    EngAcquireSemaphore(lock);
    if (primary == (Display *)dh) {
#ifdef RS_XPDM_DDI9
        overlay_hide9(primary);
#endif
#ifdef RS_XPDM_GPU
        primary->last_blank = 0;
        primary->pending_flip = FALSE;
#endif
        scan_page(primary, 0);
        clear_context();
    }
    EngReleaseSemaphore(lock);
}
