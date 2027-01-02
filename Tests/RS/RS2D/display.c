/* NT5 test display DLL. Use a GDI-managed bitmap and punt all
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
#ifdef RS_XPDM_DDI9
    BOOL gdi_submit;
    HSURF oval_bitmap; // Unhooked, unlocked, at most one per live surface.
#endif
    HPALETTE palette;
    ULONG mode, width, height, bpp, pitch;
#ifdef RS_XPDM_LAB
    ULONG cards;
#ifdef RS_XPDM_GPU
    BOOL ddi9, ps13, ps14, vs20, vs2x, npot, volume;
    DWORD volume_formats, autogen;
    BOOL ps20, ps2b, ps2a, ps_static, ps_dynamic, output_ops, output9, d24s8, argb, alpha_blend, two_sided, address_modes;
    BOOL matrix_palette, vertex_tween, texture_blend, texture_inputs, premodulate;
    BOOL glide_depth, channel_textures, srgb, display_ramp, sampler_lod, glide_mips, glide_tmu, glide_combine, glide_fog, glide_dither, glide_alpha, table_fog, raster;
    DWORD anisotropy; // 0, 8 or 16 taps
    BOOL cube_anisotropy;
    BOOL coordinate_wrap;
#ifdef RS_XPDM_DDI9
    BOOL volume_anisotropy, wrap_sm3, fixed8, packed_rgb, srgb_channels, front8888, glide_z24, glide_prefog;
    BOOL d24x4s4, d15s1, d32f, d32, d24fs8, d24fs8_ms;
    DWORD shadow_depths; // bit per SURFACE_* shared by caps, allocation and sampling
    BOOL dd_source_key, dd_dest_key, dd_dual_key, dd_submit, dd_mirror, dd_stretch;
    ULONG videoBytes;
    ND2Overlay video;
    BOOL video_uses_key;
    DWORD video_blank;
#endif
    BOOL wait_flip, pending_flip, user_clip, front565, vertex_formats, event_query, occlusion_query, mrt;
    BOOL multisample, texture4k, projected, sm3, lines, polygon_fill, smooth_lines, float_textures, fp_targets, independent_bits;
    BOOL wide_unorm, wide_snorm, cxv8u8, indexed_textures, yuv_blit, volume_npot, cube_npot;
#ifdef RS_XPDM_DDI9
    BOOL tall_targets, large_targets, time_query, index32, opaque_blit, unorm_targets, vertex_cxv8u8, samples9;
#endif
    ULONG last_blank;
    ULONG lfb_window;
#endif
#endif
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
#ifdef RS_XPDM_DDI9
static HRESULT overlay_hide9(Display *p);
#endif
#ifdef RS_XPDM_GPU
static void release_staging9(const void *);
#endif
#endif

static BOOL request(HANDLE port, ULONG code, void *in, ULONG n, void *out, ULONG size)
{
    ULONG done = 0;
    ULONG error = EngDeviceIoControl(port, code, in, n, out, size, &done);
    return !error && done >= size;
}

#ifdef RS_XPDM_GPU
enum { MODE_LIMIT = 6 + 2 * ND2_EXTRA_COUNT };
#else
enum { MODE_LIMIT = 6 };
#endif

// Keep large mode lists off the NT 5 kernel stack. The caller supplies
// space for the original six entries and releases any larger table.
static ULONG read_modes(HANDLE port, VIDEO_MODE_INFORMATION **list)
{
    VIDEO_MODE_INFORMATION *table = *list;
    VIDEO_NUM_MODES count;
    if (!request(port, IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES, NULL, 0, &count, sizeof(count)) ||
        !count.NumModes || count.NumModes > MODE_LIMIT || count.ModeInformationLength != sizeof(*table))
        return 0;
    if (count.NumModes > 6) {
        table = EngAllocMem(0, count.NumModes * sizeof(*table), 0x4d325352u);
        if (!table) return 0;
        *list = table;
    }
    if (!request(port, IOCTL_VIDEO_QUERY_AVAIL_MODES, NULL, 0, table, count.NumModes * sizeof(*table)))
        return 0;
    for (ULONG i = 0; i < count.NumModes; ++i) {
        const VIDEO_MODE_INFORMATION *v = table + i;
        if (v->ModeIndex != i || v->Length != sizeof(*v) || v->NumberOfPlanes != 1 ||
            !v->VisScreenWidth || v->VisScreenWidth > XRES || !v->VisScreenHeight || v->VisScreenHeight > YRES ||
            (v->BitsPerPlane != 32 && v->BitsPerPlane != 16) ||
            v->ScreenStride != v->VisScreenWidth * (v->BitsPerPlane / 8)) return 0;
    }
    return count.NumModes;
}

ULONG APIENTRY DrvGetModes(HANDLE port, ULONG bytes, DEVMODEW *m)
{
    VIDEO_MODE_INFORMATION local[6], *table = local;
    ULONG n = read_modes(port, &table);
    if (m) n = min(n, bytes / sizeof(*m));
    for (ULONG i = 0; m && i < n; ++i, ++m) {
        *m = (DEVMODEW){0};
        m->dmDeviceName[0] = 'R';
        m->dmDeviceName[1] = 'S';
        m->dmDeviceName[2] = '2';
        m->dmDeviceName[3] = 'D';
        m->dmSpecVersion = DM_SPECVERSION;
        m->dmDriverVersion = 1;
        m->dmSize = sizeof(*m);
        m->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
        m->dmBitsPerPel = table[i].BitsPerPlane;
        m->dmPelsWidth = table[i].VisScreenWidth;
        m->dmPelsHeight = table[i].VisScreenHeight;
        m->dmDisplayFrequency = table[i].Frequency;
    }
    if (table != local) EngFreeMem(table);
    return n * sizeof(*m);
}

DHPDEV APIENTRY DrvEnablePDEV(DEVMODEW *m, LPWSTR address, ULONG count, HSURF *patterns,
                              ULONG caps, ULONG *out, ULONG bytes, DEVINFO *di, HDEV device,
                              LPWSTR name, HANDLE port)
{
    VIDEO_MODE_INFORMATION local[6], *table = local, selected;
    ULONG n = read_modes(port, &table);
    const VIDEO_MODE_INFORMATION *info = NULL;
    for (ULONG i = 0; i < n; ++i) {
        const VIDEO_MODE_INFORMATION *v = table + i;
        if ((!m->dmPelsWidth || m->dmPelsWidth == v->VisScreenWidth) &&
            (!m->dmPelsHeight || m->dmPelsHeight == v->VisScreenHeight) &&
            (!m->dmBitsPerPel || m->dmBitsPerPel == v->BitsPerPlane) &&
            (m->dmDisplayFrequency <= 1 || m->dmDisplayFrequency == v->Frequency)) {
            selected = *v;
            info = &selected;
            break;
        }
    }
    if (table != local) EngFreeMem(table);
    if (!info) return NULL;
    GDIINFO g = {0};
    g.ulVersion = GDI_DRIVER_VERSION;
    g.ulTechnology = DT_RASDISPLAY;
    g.ulHorzSize = info->XMillimeter;
    g.ulVertSize = info->YMillimeter;
    g.ulHorzRes = g.ulPanningHorzRes = info->VisScreenWidth;
    g.ulVertRes = g.ulPanningVertRes = info->VisScreenHeight;
    g.cBitsPixel = info->BitsPerPlane;
    g.cPlanes = 1;
    g.ulNumColors = (ULONG)-1;
    g.ulLogPixelsX = g.ulLogPixelsY = m->dmLogPixels ? m->dmLogPixels : 96;
    g.ulDACRed = info->NumberRedBits;
    g.ulDACGreen = info->NumberGreenBits;
    g.ulDACBlue = info->NumberBlueBits;
    g.ulAspectX = g.ulAspectY = 36;
    g.ulAspectXY = 51;
    g.xStyleStep = g.yStyleStep = 1;
    g.denStyleStep = 3;
    g.ulPrimaryOrder = PRIMARY_ORDER_CBA;
    g.ulHTPatternSize = HT_PATSIZE_4x4_M;
    g.ulHTOutputFormat = g.cBitsPixel == 16 ? HT_FORMAT_16BPP : HT_FORMAT_32BPP;
    g.flHTFlags = HT_FLAG_ADDITIVE_PRIMS;
    g.ulVRefresh = 60;
    DEVINFO d = {0};
    d.iDitherFormat = g.cBitsPixel == 16 ? BMF_16BPP : BMF_32BPP;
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
    d.hpalDefault = p->palette = EngCreatePalette(PAL_BITFIELDS, 0, NULL,
                                                    info->RedMask, info->GreenMask, info->BlueMask);
    if (!p->palette) { EngFreeMem(p); return NULL; }
    p->port = port;
    p->mode = info->ModeIndex;
    p->width = info->VisScreenWidth;
    p->height = info->VisScreenHeight;
    p->bpp = info->BitsPerPlane;
    p->pitch = info->ScreenStride;
#ifdef RS_XPDM_DDI9
    /* Let GDI pass the solid background with the run. Unsupported
     * combinations pass the entire request, including this fill, to GDI. */
    if (p->bpp == 32 && p->pitch == p->width * 4)
        d.flGraphicsCaps |= GCAPS_OPAQUERECT;
    if (p->mode == 0 && (info->DriverSpecificAttributeFlags & ND2_OVAL_ROWS))
        // Have GDI flatten the shared path once, before the fill and stroke.
        d.flGraphicsCaps |= GCAPS_ALTERNATEFILL | GCAPS_WINDINGFILL;
#endif
#ifdef RS_XPDM_GPU
    if ((info->DriverSpecificAttributeFlags & ND2_DISPLAY_RAMP) &&
        bytes >= offsetof(DEVINFO, flGraphicsCaps2) + sizeof(d.flGraphicsCaps2)) {
        d.flGraphicsCaps2 |= GCAPS2_CHANGEGAMMARAMP;
        p->display_ramp = TRUE;
    }
#endif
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
    VIDEO_MODE mode = {p->mode};
    EngAcquireSemaphore(lock);
    BOOL ok = enable ? request(p->port, IOCTL_VIDEO_SET_CURRENT_MODE, &mode, sizeof(mode), NULL, 0) :
                       request(p->port, IOCTL_VIDEO_RESET_DEVICE, NULL, 0, NULL, 0);
    if (ok) {
        // GDI can reactivate an existing PDEV without calling EnableSurface.
        Display *active = enable && p->surface ? p : NULL;
#ifdef RS_XPDM_GPU
        p->last_blank = 0;
        p->pending_flip = FALSE;
#ifdef RS_XPDM_DDI9
        // The miniport has reset the scanout hardware.
        p->video.format = 0;
        p->video_uses_key = FALSE;
        p->video_blank = 0;
#endif
#endif
#ifdef RS_XPDM_LAB
        if (primary != active) clear_context();
#endif
        primary = active;
    }
    EngReleaseSemaphore(lock);
    return ok;
}

void APIENTRY DrvDisableSurface(DHPDEV display)
{
    Display *p = (Display *)display;
    EngAcquireSemaphore(lock);
    if (primary == p) {
#ifdef RS_XPDM_DDI9
        overlay_hide9(p);
#endif
#ifdef RS_XPDM_LAB
        clear_context();
#endif
        primary = NULL;
    }
    EngReleaseSemaphore(lock);
#ifdef RS_XPDM_DDI9
    if (p->oval_bitmap) EngDeleteSurface(p->oval_bitmap);
    p->oval_bitmap = NULL;
#endif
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
    SIZEL size = {(LONG)p->width, (LONG)p->height};
    if (!DrvAssertMode(display, TRUE)) return NULL;
    if (!request(p->port, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &req, sizeof(req), &memory, sizeof(memory))) goto fail;
    p->bits = memory.FrameBufferBase;
#ifdef RS_XPDM_DDI9
    if (!p->bits || (memory.FrameBufferLength != VRAM && memory.FrameBufferLength != ND2_TEXTURE_END))
        goto fail;
    p->videoBytes = memory.FrameBufferLength;
#else
    if (!p->bits || memory.FrameBufferLength != VRAM) goto fail;
#endif
    if (!request(p->port, IOCTL_VIDEO_QUERY_PUBLIC_ACCESS_RANGES, NULL, 0, &ranges, sizeof(ranges))) goto fail;
    p->registers = ranges.VirtualAddress;
    if (!p->registers || p->registers[0] != 0x3244504e) goto fail;
#ifdef RS_XPDM_DDI9
    p->gdi_submit = nd2_features8(p->registers[ND2_GPU_FEATURES8 / 4], ND2_GDI_SUBMIT);
    if (p->videoBytes > VRAM && (p->registers[12] < p->videoBytes ||
        !nd2_features6(p->registers[ND2_GPU_FEATURES6 / 4], ND2_TEXTURE_HEAP))) goto fail;
#endif
    ULONG format = p->bpp == 16 ? BMF_16BPP : BMF_32BPP;
    ULONG hooks = p->bpp == 16 || p->pitch != STRIDE ? 0 : HOOK_BITBLT | HOOK_COPYBITS;
#ifdef RS_XPDM_DDI9
    if (p->bpp == 32 && p->pitch == p->width * 4 && (p->registers[10] & 0x46) == 0x46 &&
        nd2_features7(p->registers[ND2_GPU_FEATURES7 / 4], ND2_TEXT_ADVANCE))
        hooks |= HOOK_TEXTOUT;
    if (p->bpp == 32 && p->pitch == p->width * 4) {
        ULONG flags = p->registers[10];
        if ((flags & 0x86) == 0x86) hooks |= HOOK_STRETCHBLT | HOOK_STRETCHBLTROP;
        if ((flags & 0x106) == 0x106) hooks |= HOOK_ALPHABLEND | HOOK_TRANSPARENTBLT | HOOK_GRADIENTFILL;
        if ((flags & 0x306) == 0x306) hooks |= HOOK_LINETO;
        if (!p->mode && (flags & 0x106) == 0x106 &&
            nd2_features7(p->registers[ND2_GPU_FEATURES7 / 4], ND2_OVAL_ROWS))
            hooks |= HOOK_STROKEPATH | HOOK_FILLPATH | HOOK_STROKEANDFILLPATH;
    }
#endif
    p->surface = (HSURF)EngCreateBitmap(size, p->pitch, format, BMF_TOPDOWN, p->bits);
    if (!p->surface || !EngAssociateSurface(p->surface, p->device, hooks)) goto fail;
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
#ifdef RS_XPDM_GPU
    release_staging9(NULL);
#endif
    if (lock) EngDeleteSemaphore(lock);
    lock = NULL;
}
#include "blt.h"
#ifdef RS_XPDM_DDI9
#include "text.h"
#include "effects.h"
#include "oval.h"
#endif
#ifdef RS_XPDM_LAB
#include "XPDM/ddraw.inc"
#endif
#ifdef RS_XPDM_GPU
#include "XPDM/pointer.inc"
BOOL APIENTRY DrvIcmSetDeviceGammaRamp(DHPDEV dh, ULONG format, LPVOID ramp)
{
    _Static_assert(sizeof(GAMMARAMP) == 3 * 256 * 2, "NT5 RGB ramps");
    if (!ramp || format != IGRF_RGB_256WORDS) return FALSE;
    EngAcquireSemaphore(lock);
    BOOL ok = primary && (DHPDEV)primary == dh && primary->display_ramp &&
              packet8(primary->registers, ND2_SET_RAMP, ramp);
    EngReleaseSemaphore(lock);
    return ok;
}

// ExtEscape supplies a captured, fixed-size value. Only the video heap
// offsets in it reach the board. No pointer is retained at unlock.
ULONG APIENTRY DrvEscape(SURFOBJ *so, ULONG escape, ULONG in_size, PVOID in, ULONG out_size, PVOID out)
{
    BOOL linear = escape == ND2_LFB_QUERY || escape == ND2_LFB_READ_QUERY || escape == ND2_LFB_RANGE_QUERY ||
                  escape == ND2_LFB_BEGIN || escape == ND2_LFB_END;
    BOOL filter = escape == ND2_FILTER_ON || escape == ND2_FILTER_OFF;
    BOOL stipple = escape == RS8_GLIDE_STIPPLE;
    BOOL read_history = escape == RS8_GLIDE_HISTORY_QUERY;
    BOOL history = read_history || escape == RS8_GLIDE_HISTORY_ON || escape == RS8_GLIDE_HISTORY_OFF;
    BOOL read_stats = escape == RS8_GLIDE_STATS_QUERY;
    BOOL stats = read_stats || escape == RS8_GLIDE_STATS_ON || escape == RS8_GLIDE_STATS_OFF;
    ULONG reply = read_stats ? RS8_STAT_COUNT * sizeof(DWORD) : read_history ? sizeof(DWORD) : 0;
    if (!so || (!stipple && !history && !stats && !linear && !filter && escape != RS8_GLIDE_QUERY && escape != RS8_GLIDE_MIP_QUERY &&
                escape != RS8_GLIDE_BEAM_QUERY && escape != RS8_GLIDE_PAGE_QUERY &&
                escape != RS8_GLIDE_TRIPLE_QUERY && escape != RS8_GLIDE_TMU_QUERY &&
#ifdef RS_XPDM_DDI9
                escape != RS8_GLIDE_SS8_QUERY && escape != RS8_GLIDE_SS8_ACTIVE &&
                escape != RS8_GLIDE_SS4_QUERY && escape != RS8_GLIDE_SS4_ACTIVE &&
                escape != RS8_GLIDE_SS2_QUERY && escape != RS8_GLIDE_SS2_ACTIVE &&
                escape != RS8_GLIDE_SS2A1_QUERY && escape != RS8_GLIDE_SS2A1_ACTIVE &&
                escape != RS8_GLIDE_SS2A8_QUERY && escape != RS8_GLIDE_SS2A8_ACTIVE &&
                escape != ND2_1555_QUERY && escape != RS8_GLIDE_1555_ACTIVE &&
                escape != RS8_GLIDE_EQ_QUERY &&
                escape != RS8_GLIDE_8888_QUERY && escape != RS8_GLIDE_8888_ACTIVE &&
                escape != RS8_GLIDE_Z24_QUERY && escape != RS8_GLIDE_PREFOG_QUERY &&
                escape != RS8_GLIDE_AUX_QUERY && escape != RS8_GLIDE_AUX_RECT_QUERY &&
                escape != ND2_LFB_ARGB_QUERY && escape != ND2_LFB_WINDOW_QUERY &&
                escape != ND2_LFB_WINDOW565_QUERY &&
                escape != RS8_GLIDE_S8Z24_QUERY && escape != RS8_GLIDE_BIG_QUERY &&
                escape != RS8_GLIDE_EYE_QUERY &&
                escape != RS8_GLIDE_WINDOW_QUERY && escape != RS8_GLIDE_WINDOW_ACTIVE &&
                escape != RS8_GLIDE_WINDOW_BUFFER_QUERY &&
                escape != RS8_GLIDE_BUFFER_QUERY && escape != RS8_GLIDE_TALL_QUERY &&
#endif
                escape != RS8_GLIDE_COMBINE_QUERY &&
                escape != RS8_GLIDE_FOG_QUERY && escape != RS8_GLIDE_DITHER_QUERY &&
                escape != RS8_GLIDE_ALPHA_QUERY) ||
        (escape == ND2_LFB_BEGIN ? !in || in_size != sizeof(ND2Lfb) :
         stipple && in_size ? !in || (in_size != sizeof(DWORD) && in_size != sizeof(ND2Stipple)) :
         in_size != 0) ||
        out_size != reply || (reply && !out)) return 0;
    EngAcquireSemaphore(lock);
    BOOL enabled = primary && so->dhpdev == (DHPDEV)primary && so->hsurf == primary->surface &&
                   primary->glide_depth;
#ifdef RS_XPDM_DDI9
    // Read-only discovery. Activation must arrive in the owner's
    // command stream, never through the shared desktop DC.
    if (escape == ND2_LFB_WINDOW565_QUERY) {
        BOOL ok = enabled && primary->bpp == 16 && owner && !owner->failed && owner->glide_window565 &&
                  primary->registers && !primary->registers[ND2_SCAN / 4] &&
                  nd2_features2(primary->registers[ND2_GPU_FEATURES2 / 4], ND2_PIXEL_PIPE) &&
                  nd2_features8(primary->registers[ND2_GPU_FEATURES8 / 4], ND2_GLIDE_WINDOW565);
        EngReleaseSemaphore(lock);
        return ok ? ND2_LFB_WINDOW565 : 0;
    }
    if (escape == RS8_GLIDE_WINDOW_BUFFER_QUERY) {
        BOOL ok = enabled && primary->bpp == 32 && primary->glide_prefog && primary->argb &&
                  primary->glide_z24 && primary->glide_tmu && queue_supported(primary);
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_WINDOW_BUFFER_REPLY : 0;
    }
    if (escape == RS8_GLIDE_WINDOW_QUERY || escape == RS8_GLIDE_WINDOW_ACTIVE) {
        BOOL ok = enabled && primary->bpp == 32 && primary->glide_prefog && primary->argb &&
                  queue_supported(primary);
        if (escape == RS8_GLIDE_WINDOW_ACTIVE)
            ok = ok && owner && !owner->failed && owner->glide_window_base && owner->glide_rgba &&
                 !owner->glide_pages && owner->glide_window_base == owner->target.base;
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_WINDOW_REPLY : 0;
    }
    BOOL ss8 = escape == RS8_GLIDE_SS8_QUERY || escape == RS8_GLIDE_SS8_ACTIVE;
    if (ss8 || escape == RS8_GLIDE_SS4_QUERY || escape == RS8_GLIDE_SS4_ACTIVE) {
        DWORD bit = ss8 ? ND2_GLIDE_SS8 : ND2_GLIDE_SS4;
        BOOL ok = enabled && nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], bit);
        ULONG tag = ss8 ? RS8_GLIDE_SS8_REPLY : RS8_GLIDE_SS4_REPLY;
        if (escape == RS8_GLIDE_SS4_ACTIVE || escape == RS8_GLIDE_SS8_ACTIVE) {
            unsigned samples = ss8 ? 8 : 4;
            ok = ok && owner && !owner->failed && owner->glide_samples == samples;
            if (ok) tag = rs8_glide_h5_tag(samples, owner->glide_rgba, owner->glide_1555);
        }
        EngReleaseSemaphore(lock);
        return ok ? tag : 0;
    }
    BOOL a1 = escape == RS8_GLIDE_SS2A1_QUERY || escape == RS8_GLIDE_SS2A1_ACTIVE;
    BOOL ss2 = a1 || escape == RS8_GLIDE_SS2_QUERY || escape == RS8_GLIDE_SS2_ACTIVE;
    BOOL equations = escape == RS8_GLIDE_EQ_QUERY;
    if (ss2 || equations || escape == ND2_1555_QUERY || escape == RS8_GLIDE_1555_ACTIVE) {
        DWORD features = ND2_GLIDE_1555 | (ss2 ? ND2_GLIDE_SS2 : 0) |
                         (a1 ? ND2_GLIDE_SS2A1 : 0) | (equations ? ND2_GLIDE_EQ : 0);
        BOOL ok = enabled && primary->front565 && primary->glide_dither && primary->output_ops &&
                  queue_supported(primary) && rs_beam_supported(primary->registers[ND2_RASTER_POSITION / 4]) &&
                  nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], features);
        if (escape == RS8_GLIDE_SS2_ACTIVE || escape == RS8_GLIDE_SS2A1_ACTIVE)
            ok = ok && owner && !owner->failed && owner->glide_samples == 2 &&
                 !owner->glide_rgba && !!owner->glide_1555 == !!a1;
        if (escape == RS8_GLIDE_1555_ACTIVE)
            ok = ok && owner && !owner->failed && owner->glide_1555 && !owner->glide_samples;
        EngReleaseSemaphore(lock);
        if (!ok) return 0;
        if (equations) return RS8_GLIDE_EQ_REPLY;
        return a1 ? RS8_GLIDE_SS2A1_REPLY : ss2 ? RS8_GLIDE_SS2_REPLY : ND2_LFB_1555;
    }
    BOOL a8 = escape == RS8_GLIDE_SS2A8_QUERY || escape == RS8_GLIDE_SS2A8_ACTIVE;
    if (a8 || escape == RS8_GLIDE_8888_QUERY || escape == RS8_GLIDE_8888_ACTIVE ||
        escape == RS8_GLIDE_Z24_QUERY || escape == RS8_GLIDE_PREFOG_QUERY ||
        escape == RS8_GLIDE_AUX_QUERY || escape == RS8_GLIDE_AUX_RECT_QUERY ||
        escape == ND2_LFB_ARGB_QUERY || escape == ND2_LFB_WINDOW_QUERY ||
        escape == RS8_GLIDE_S8Z24_QUERY || escape == RS8_GLIDE_BUFFER_QUERY ||
        escape == RS8_GLIDE_TALL_QUERY) {
        BOOL ok = enabled && primary->front8888 && queue_supported(primary) &&
                  rs_beam_supported(primary->registers[ND2_RASTER_POSITION / 4]);
        if (escape == RS8_GLIDE_8888_ACTIVE || escape == RS8_GLIDE_SS2A8_ACTIVE)
            ok = ok && owner && !owner->failed && owner->glide_rgba && !owner->glide_window_base &&
                 owner->glide_samples == (a8 ? 2u : 0u);
        ULONG reply = RS8_GLIDE_8888_REPLY;
        if (a8) {
            ok = ok && primary->glide_z24 &&
                 nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS2A8);
            reply = RS8_GLIDE_SS2A8_REPLY;
        } else if (escape == RS8_GLIDE_BUFFER_QUERY || escape == RS8_GLIDE_TALL_QUERY) {
            ok = ok && primary->front565 && primary->glide_z24 && primary->glide_tmu;
            if (escape == RS8_GLIDE_TALL_QUERY) ok = ok && primary->tall_targets;
            reply = escape == RS8_GLIDE_TALL_QUERY ? RS8_GLIDE_TALL_REPLY : RS8_GLIDE_BUFFER_REPLY;
        } else if (escape == RS8_GLIDE_Z24_QUERY) {
            ok = ok && primary->glide_z24;
            reply = RS8_GLIDE_Z24_REPLY;
        } else if (escape == RS8_GLIDE_PREFOG_QUERY) {
            ok = ok && primary->glide_prefog;
            reply = RS8_GLIDE_PREFOG_REPLY;
        } else if (escape == RS8_GLIDE_S8Z24_QUERY || escape == ND2_LFB_ARGB_QUERY ||
                   escape == ND2_LFB_WINDOW_QUERY) {
            ok = ok && primary->glide_prefog &&
                 nd2_features2(primary->registers[ND2_GPU_FEATURES2 / 4], ND2_PIXEL_PIPE) &&
                 nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_LFB32);
            reply = RS8_GLIDE_S8Z24_REPLY;
            if (escape == ND2_LFB_ARGB_QUERY) {
                ok = ok && primary->bpp == 32 && owner && !owner->failed &&
                     owner->glide_rgba && owner->glide_prefog && !owner->glide_window_base;
                reply = ND2_LFB_ARGB;
            } else if (escape == ND2_LFB_WINDOW_QUERY) {
                ok = ok && primary->bpp == 32 && owner && !owner->failed &&
                     owner->glide_rgba && owner->glide_prefog && owner->glide_window_base &&
                     !owner->glide_chain32 && !owner->glide_pages && !primary->registers[ND2_SCAN / 4] &&
                     nd2_features8(primary->registers[ND2_GPU_FEATURES8 / 4], ND2_GLIDE_WINDOW_PIPE);
                reply = ND2_LFB_WINDOW32;
            }
        } else if (escape == RS8_GLIDE_AUX_QUERY || escape == RS8_GLIDE_AUX_RECT_QUERY) {
            ok = ok && owner && !owner->failed && owner->glide_rgba &&
                 owner->glide_z24 && owner->packed_depth == SURFACE_D24S8;
            if (ok) reply = escape == RS8_GLIDE_AUX_RECT_QUERY ? RS8_GLIDE_AUX_RECT_REPLY :
                            (RS8_GLIDE_AUX_REPLY | owner->glide_aux_count);
        }
        EngReleaseSemaphore(lock);
        return ok ? reply : 0;
    }
#endif
    BOOL timed_pages = enabled && owner && owner->glide_timing && primary->bpp == 16;
#ifdef RS_XPDM_DDI9
    // A desktop copy or an offscreen ARGB texture never flips the
    // display. Require the opt-in on a fullscreen colour chain.
    if (enabled && owner && primary->bpp == 32)
        timed_pages = owner->glide_chain32 && owner->glide_rgba && owner->glide_timing;
#endif
    if (stipple) {
        BOOL ok = timed_pages && primary->registers && !primary->lfb_window && !owner->failed && owner->glide_stats;
        volatile ULONG *r = ok ? primary->registers : NULL;
        if (ok) ok = (r[ND2_STIPPLE_CONTROL / 4] & ~3u) == ND2_STIPPLE_TAG;
        if (ok && in_size) {
            ND2Stipple s = {0};
            vertex_copy8(&s, in, in_size);
            ok = nd2_stipple_valid(s.mode) || (!s.mode && in_size == sizeof(DWORD));
            if (ok) {
                DWORD control = ND2_STIPPLE_TAG | s.mode;
                r[ND2_STIPPLE_CONTROL / 4] = control;
                ok = r[ND2_STIPPLE_CONTROL / 4] == control;
                if (ok && in_size == sizeof s) {
                    r[ND2_STIPPLE_DATA / 4] = s.word;
                    ok = r[ND2_STIPPLE_DATA / 4] == s.word;
                }
            }
        }
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_STIPPLE_REPLY : 0;
    }
    if (stats) {
        BOOL stop = escape == RS8_GLIDE_STATS_OFF;
        BOOL ok = timed_pages && primary->registers && (!owner->failed || stop) && (!read_stats || owner->glide_stats) &&
                  nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_GLIDE_STATS);
        if (ok) {
            volatile ULONG *r = primary->registers;
            if (!read_stats) r[ND2_STATS_CONTROL / 4] = stop ? ND2_STATS_STOP : ND2_STATS_START;
            ok = r[ND2_STATS_CONTROL / 4] == (stop ? 0 : ND2_STATS_START);
            owner->glide_stats = ok && !stop;
            if (ok && read_stats) {
                DWORD values[RS8_STAT_COUNT];
                values[RS8_STAT_IN] = r[ND2_PIXELS_IN / 4];
                values[RS8_STAT_CHROMA] = r[ND2_CHROMA_FAIL / 4];
                values[RS8_STAT_DEPTH] = r[ND2_Z_FAIL / 4];
                values[RS8_STAT_ALPHA] = r[ND2_ALPHA_FAIL / 4];
                values[RS8_STAT_OUT] = r[ND2_PIXELS_OUT / 4];
                vertex_copy8(out, values, sizeof values);
            }
        }
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_STATS_REPLY : 0;
    }
    if (history) {
        BOOL ok = timed_pages && primary->registers && (!owner->failed || escape == RS8_GLIDE_HISTORY_OFF) &&
                  nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_GLIDE_HISTORY);
        if (ok) {
            volatile ULONG *r = primary->registers;
            if (!read_history)
                r[ND2_SWAP_CONTROL / 4] = escape == RS8_GLIDE_HISTORY_ON ? ND2_HISTORY_START : ND2_HISTORY_STOP;
            DWORD packed = read_history ? r[ND2_SWAP_HISTORY / 4] : 0;
            ok = r[ND2_SWAP_CONTROL / 4] == (escape == RS8_GLIDE_HISTORY_OFF ? 0 : ND2_HISTORY_START);
            if (ok && read_history) vertex_copy8(out, &packed, sizeof packed);
        }
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_HISTORY_REPLY : 0;
    }
    if (filter) {
        BOOL ok = enabled && primary->registers && primary->bpp == 16 && primary->front565 &&
                  owner && owner->target.rgb565 && (!owner->failed || escape == ND2_FILTER_OFF) &&
                  nd2_features3(primary->registers[ND2_GPU_FEATURES3 / 4], ND2_SMOOTH_565) &&
                  packet8(primary->registers, escape, NULL);
        if (ok) owner->glide_filter = escape == ND2_FILTER_ON;
        EngReleaseSemaphore(lock);
        return ok ? ND2_LFB_REPLY : 0;
    }
    if (linear) {
        DWORD features = enabled && primary->registers ? primary->registers[ND2_GPU_FEATURES2 / 4] : 0;
        BOOL readback = nd2_features2(features, ND2_LFB_READBACK);
        BOOL range = enabled && primary->registers &&
                     nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_GLIDE_RANGE);
        BOOL ok = nd2_features2(features, ND2_PIXEL_PIPE) &&
                  (escape != ND2_LFB_READ_QUERY || readback) && (escape != ND2_LFB_RANGE_QUERY || range);
        if (ok && escape == ND2_LFB_BEGIN) {
            ND2Lfb request;
            vertex_copy8(&request, in, sizeof request);
#ifdef RS_XPDM_DDI9
            BOOL window = request.version == ND2_LFB_WINDOW32;
            if (window || request.version == ND2_LFB_ARGB || request.version == ND2_LFB_RAW32 ||
                request.version == ND2_LFB_RAW_Z32) {
                DWORD feature = request.version == ND2_LFB_RAW_Z32 ? ND2_GLIDE_RAW_Z32 : ND2_GLIDE_RAW32;
                ok = owner && !primary->lfb_window && primary->bpp == 32 &&
                     (!window || nd2_features8(primary->registers[ND2_GPU_FEATURES8 / 4], ND2_GLIDE_WINDOW_PIPE)) &&
                     (window || request.version == ND2_LFB_ARGB || (owner->glide_stats &&
                      nd2_features7(primary->registers[ND2_GPU_FEATURES7 / 4], feature))) &&
                     (request.chroma <= 1 || range) &&
                     nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_LFB32) &&
                     glide_lfb9(owner, &request, primary->width, primary->height, primary->registers[ND2_SCAN / 4]) &&
                     packet8(primary->registers, escape, &request);
                if (ok) owner->reload_target = TRUE;
            } else
#endif
            {
#ifdef RS_XPDM_DDI9
                const BOOL argb1555 = owner && owner->glide_1555;
                const BOOL equations = owner && owner->glide_eq;
                const BOOL window = request.version == ND2_LFB_WINDOW565;
                const BOOL target = owner && (window ? glide_lfb565(owner, &request) : !owner->glide_window565);
#else
                const BOOL argb1555 = FALSE, equations = FALSE;
                const BOOL window = FALSE, target = TRUE; // nd2_lfb_valid only accepts full-screen packets.
#endif
                ok = owner && !owner->failed && !primary->lfb_window && primary->bpp == 16 &&
                     target && (window || argb1555 || (request.version == ND2_LFB_RAW ? owner->glide_stats :
                      request.version == ND2_LFB_REPLY || readback)) &&
                     (request.mode <= 4 || primary->glide_alpha) && (request.chroma <= 1 || range) &&
                     nd2_lfb_valid_h5(&request, primary->width, primary->height,
                                      primary->registers[ND2_SCAN / 4], argb1555, texture_end9(), equations) &&
                     packet8(primary->registers, escape, &request);
            }
            if (ok) primary->lfb_window = request.window;
        } else if (ok && escape == ND2_LFB_END) {
            ok = end_lfb8();
        }
        EngReleaseSemaphore(lock);
        return ok ? ND2_LFB_REPLY : 0;
    }
    BOOL mip = enabled && primary->glide_mips && primary->sampler_lod;
    BOOL tmu = mip && primary->glide_tmu;
    BOOL combine = tmu && primary->glide_combine;
#ifdef RS_XPDM_DDI9
    if (escape == RS8_GLIDE_EYE_QUERY) {
        BOOL ok = mip && primary->glide_fog && primary->table_fog && primary->registers &&
                  nd2_features9(primary->registers[ND2_GPU_FEATURES9 / 4], ND2_GLIDE_EYE_FOG);
        EngReleaseSemaphore(lock);
        return ok ? RS8_GLIDE_EYE_REPLY : 0;
    }
    // The regular D3D limit alone does not cover H5's TMU descriptor.
    if (escape == RS8_GLIDE_BIG_QUERY) {
        BOOL big = tmu && primary->registers &&
                   nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_GLIDE_BIG);
        EngReleaseSemaphore(lock);
        return big ? RS8_GLIDE_BIG_REPLY : 0;
    }
#endif
    BOOL fog = mip && primary->glide_fog;
    BOOL dither = mip && primary->glide_dither;
    BOOL alpha = mip && primary->glide_alpha;
    BOOL pages = (escape == RS8_GLIDE_PAGE_QUERY || escape == RS8_GLIDE_TRIPLE_QUERY) &&
                 enabled && primary->front565 &&
                 queue_supported(primary) &&
                 rs_beam_supported(primary->registers[ND2_RASTER_POSITION / 4]);
    DWORD beam = 0;
    if (escape == RS8_GLIDE_BEAM_QUERY && enabled && owner && !owner->failed && owner->glide_timing) {
        DWORD sample = primary->registers[ND2_RASTER_POSITION / 4];
        if (rs_beam_supported(sample)) {
            DWORD state = primary->registers[ND2_GPU_STATE / 4];
            beam = RS8_GLIDE_BEAM_TAG | sample | (state ? RS8_GLIDE_BUSY : 0) |
                   (state == ND2_GPU_FLIP ? RS8_GLIDE_PENDING : 0);
        }
    }
    EngReleaseSemaphore(lock);
    if (escape == RS8_GLIDE_BEAM_QUERY) return beam;
    if (escape == RS8_GLIDE_PAGE_QUERY) return pages ? RS8_GLIDE_PAGE_REPLY : 0;
    if (escape == RS8_GLIDE_TRIPLE_QUERY) return pages ? RS8_GLIDE_TRIPLE_REPLY : 0;
    if (escape == RS8_GLIDE_MIP_QUERY) return mip ? RS8_GLIDE_MIP_REPLY : 0;
    if (escape == RS8_GLIDE_TMU_QUERY) return tmu ? RS8_GLIDE_TMU_REPLY : 0;
    if (escape == RS8_GLIDE_COMBINE_QUERY) return combine ? RS8_GLIDE_COMBINE_REPLY : 0;
    if (escape == RS8_GLIDE_FOG_QUERY) return fog ? RS8_GLIDE_FOG_REPLY : 0;
    if (escape == RS8_GLIDE_ALPHA_QUERY) return alpha ? RS8_GLIDE_ALPHA_REPLY : 0;
    if (escape == RS8_GLIDE_DITHER_QUERY) return dither ? RS8_GLIDE_DITHER_REPLY : 0;
    return enabled ? RS8_GLIDE_REPLY : 0;
}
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
#ifdef RS_XPDM_GPU
        DRIVER(DrvSetPointerShape), DRIVER(DrvMovePointer),
        DRIVER(DrvEscape),
        DRIVER(DrvIcmSetDeviceGammaRamp),
#ifdef RS_XPDM_DDI9
        DRIVER(DrvTextOut), DRIVER(DrvLineTo), DRIVER(DrvGradientFill),
        DRIVER(DrvStrokePath), DRIVER(DrvFillPath), DRIVER(DrvStrokeAndFillPath),
        DRIVER(DrvStretchBlt), DRIVER(DrvStretchBltROP), DRIVER(DrvAlphaBlend), DRIVER(DrvTransparentBlt),
#endif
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
