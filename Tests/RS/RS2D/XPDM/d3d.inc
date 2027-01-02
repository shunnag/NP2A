/* Direct3D 7 DDI for the isolated display driver. One live render target
 * and one opaque command stream. No user-selected address reaches RS3D.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "dp2.h"
#ifdef RS_XPDM_DDI9
// Read at the command boundary. Only a timestamp or one end of an
// interval needs to wait for draws, including those still in a scene.
static BOOL device_time9(DWORD type, unsigned long long *out)
{
    volatile ULONG *p = primary ? primary->registers : NULL;
    if (!p || !nd2_features6(p[ND2_GPU_FEATURES6 / 4], ND2_QUERY_TIME)) return FALSE;
    if (type == QUERY_FREQUENCY9) {
        *out = ND2_STAMP_HZ;
        return TRUE;
    }
    if (p[ND2_GPU_WAIT / 4] != ND2_GPU_IDLE) return FALSE;
    unsigned i = (type == QUERY_DISJOINT9 ? ND2_EPOCH_LO : ND2_STAMP_LO) / 4;
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        DWORD hi = p[i+1];
        DWORD lo = p[i];
        if (hi == p[i+1]) {
            *out = ((unsigned long long)hi << 32) | lo;
            return TRUE;
        }
    }
    return FALSE;
}
#endif
#ifdef RS_XPDM_DX8
#include "transport8.inc"
#ifdef RS_XPDM_GPU
// All callers have checked depth_format before registering the surface.
static DWORD depth_surface8(const DDPIXELFORMAT *format)
{
#ifdef RS_XPDM_DDI9
    if (float_depth9(format)) return SURFACE_D32F;
    if (unorm_depth32(format)) return SURFACE_D32;
    if (float_stencil9(format)) return SURFACE_D24FS8;
#endif
    if (format->dwZBufferBitDepth == 16)
        return format->dwFlags & DDPF_STENCILBUFFER ? SURFACE_D15S1 : SURFACE_D16;
#ifdef RS_XPDM_DDI9
    if (format->dwStencilBitDepth == 4) return SURFACE_D24X4S4;
#endif
    return format->dwFlags & DDPF_STENCILBUFFER ? SURFACE_D24S8 : SURFACE_D24X8;
}

#ifdef RS_XPDM_DDI9
static BOOL shadow_view9(const Display *p, const DDPIXELFORMAT *fmt)
{
    return depth_sampler9(depth_surface8(fmt), p->shadow_depths) != 0;
}
#endif

static BOOL rectangle9(const ND2Rect *q)
{
#ifdef RS_XPDM_DDI9
    if (q->version == ND2_RECT_DEPTH &&
        !nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_DEPTH_COPY)) {
        // The runtime does not ask for a capability before sending a
        // depth copy. Older hosts can use the same validated heap rows.
        // A private bank cannot be reached through a CPU heap mapping.
        if (q->color == 9) return FALSE;
        DWORD scan = primary->registers[ND2_SCAN / 4];
        unsigned rows = q->height * q->color, size = primary->pitch * primary->height;
        if (!primary->bits || size > VRAM || scan > VRAM - size ||
            (q->source.base < scan + size && q->source.base + rows*q->source.pitch > scan) ||
            (q->target.base < scan + size && q->target.base + rows*q->target.pitch > scan))
            return FALSE;
        BYTE *ram = (BYTE *)primary->bits;
        for (unsigned y = 0; y < rows; ++y)
            vertex_copy8(ram + q->target.base + y*q->target.pitch,
                         ram + q->source.base + y*q->source.pitch, q->width*(q->bits/8));
        return TRUE;
    }
#endif
    return packet8(primary->registers, ND2_RECT, q);
}

static BOOL generate_packet9(const RS8AutoMip *q)
{
    return packet8(primary->registers, RS8_AUTOGEN, q);
}

#ifdef RS_XPDM_DDI9
static BOOL activate_1555(void)
{
    return primary && !primary->lfb_window && packet8(primary->registers, ND2_1555_ON, NULL);
}

static BYTE *glide_heap9(void)
{
    return primary ? (BYTE *)primary->bits : NULL;
}

static DWORD *map_table9(DWORD address)
{
    if (!indexed_textures9() || !primary->bits ||
        address < FB_SIZE || !allow(address, RS8_PALETTE_BYTES, texture_end9())) return NULL;
    return (DWORD *)((BYTE *)primary->bits + address);
}

#endif

// Secure only the rows consumed by this DP2 operation. User addresses
// cannot be sampled by the GPU or reused by an asynchronous worker.
static BOOL transfer9(const Upload9 *copy, unsigned levels)
{
    if (!primary || !primary->bits || !levels || levels > RS8_WIDE_LODS) return FALSE;
    HANDLE pin[RS8_WIDE_LODS];
    unsigned count = 0;
    for (; count < levels; ++count) {
        const Upload9 *u = copy + count;
        DWORD size = (u->slices - 1) * u->in_slice + (u->rows - 1) * u->in_pitch + u->bytes;
        DWORD out = (u->slices - 1) * u->out_slice + (u->rows - 1) * u->out_pitch + u->bytes;
        if (!process_range(u->source, 0, size) || u->destination < FB_SIZE ||
            !allow(u->destination, out, texture_end9())) break;
        pin[count] = EngSecureMem((PVOID)u->source, size);
        if (!pin[count]) break;
    }
    BOOL ok = count == levels;
    if (ok) for (unsigned i = 0; i < levels; ++i) {
        const Upload9 *u = copy + i;
        for (unsigned z = 0; z < u->slices; ++z)
            for (unsigned y = 0; y < u->rows; ++y)
                vertex_copy8((BYTE *)primary->bits + u->destination + z * u->out_slice + y * u->out_pitch,
                             (const BYTE *)(u->source + z * u->in_slice + y * u->in_pitch), u->bytes);
    }
    while (count) EngUnsecureMem(pin[--count]);
    return ok;
}
#endif
#ifdef RS_XPDM_PS
#ifdef RS_XPDM_DDI9
#include "autogen_surfaces9.inc"
#endif
#include "cubes8.inc"
#endif
#endif

static Frame *owner;
static PDD_DIRECTDRAW_LOCAL local;
static DWORD next_id;

#ifdef RS_XPDM_DDI9
static void lock_auto9(PDD_SURFACE_LOCAL s)
{
    EngAcquireSemaphore(lock);
    if (owner) dirty_image9(owner, s->lpSurfMore->dwSurfaceHandle, s->lpGbl->fpVidMem);
    EngReleaseSemaphore(lock);
}

#include "volume_surfaces9.inc"

// Return only addresses in this process's linear video-memory mapping.
// Only local FOURCC textures reach this path, including cube sublevels.
static DWORD lock_texture9(PDD_LOCKDATA d)
{
    PDD_SURFACE_LOCAL s = d->lpDDSurface;
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    RS8Image image = {.width=g->wWidth,.height=g->wHeight,.format=local_format(d->lpDD->dhpdev,s)};
    DWORD left = d->rArea.left, right = d->rArea.right, offset = 0;
    if (!image.format) return DDHAL_DRIVER_NOTHANDLED;
    if (rs8_append_level(&image,g->fpVidMem,g->lPitch)) {
        if (cube_flags8(s) & DDSCAPS2_VOLUME) {
            if (!(d->dwFlags & DDLOCK_HASVOLUMETEXTUREBOXRECT)) {
                // Windows 2000 passes XY alone and adds Front*SlicePitch itself.
                if ((left | right) >> 16) return DDHAL_DRIVER_NOTHANDLED;
                right |= 1u << 16;
            }
            offset = volume_lock_offset9(&image,volume_depth9(s),g->lSlicePitch,
                                         left,d->rArea.top,right,d->rArea.bottom);
        } else {
            offset = texture_lock_offset9(&image,left,d->rArea.top,right,d->rArea.bottom);
        }
    }
    if (!offset || d->fpProcess < 0x10000 || d->fpProcess > 0x7fff0000u - texture_end9()) {
        d->ddRVal = DDERR_INVALIDPARAMS;
    } else {
        d->lpSurfData = (LPVOID)(d->fpProcess + offset);
        d->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

// The Direct3D 9 texture manager requests only a base level for
// complete chains. DdCreateSurface is our opportunity to request a
// larger block. DD owns it, including its lifetime and placement.
static void reserve_mips9(Display *display, PDD_SURFACE_LOCAL s, DWORD format)
{
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    g->dwReserved1 = 0;
    // Keep the pitch exposed to DirectDraw unchanged. Complete chains
    // place their smaller mips after this table (rs8_mip_storage).
    if (rs8_index_bytes(format))
        g->dwBlockSizeY += (RS8_PALETTE_BYTES + g->dwBlockSizeX - 1) / g->dwBlockSizeX;
    if (automatic9(s)) {
        if (rs8_auto_enabled(display->autogen, format)) reserve_tail9(g, format);
        return;
    }
    // The application may create the destination before the upload
    // source. The LIGHTWEIGHT flag already describes a complete chain.
    if (s->lpSurfMore && (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_LIGHTWEIGHTMIPMAP)) {
        reserve_tail9(g, format);
        return;
    }
    if (!display->npot || !s->lpSurfMore ||
        !(s->lpSurfMore->ddsCapsEx.dwCaps2 & DDSCAPS2_NOTUSERLOCKABLE) ||
        (s->lpSurfMore->ddsCapsEx.dwCaps2 & DDSCAPS2_CUBEMAP) ||
        (s->ddsCaps.dwCaps & (DDSCAPS_MIPMAP | DDSCAPS_3DDEVICE | DDSCAPS_COMPLEX))) return;
    EngAcquireSemaphore(lock);
    BOOL needed = primary == display && staged_mips9(local, g->wWidth, g->wHeight, format);
    EngReleaseSemaphore(lock);
    if (needed) reserve_tail9(g, format);
}
#endif

#ifdef RS_XPDM_GPU
static BOOL end_lfb8(void)
{
    if (!primary || !primary->lfb_window) return FALSE;
    primary->lfb_window = 0;
    return packet8(primary->registers, ND2_LFB_END, NULL);
}
#endif

// All context operations share the same lock as the display mapping.
static void clear_context(void)
{
    if (owner) {
#ifdef RS_XPDM_GPU
        end_lfb8();
        // Release scanout state even if a client exits without grSstClose.
#ifdef RS_XPDM_DDI9
        if (primary && owner->glide_1555) packet8(primary->registers, ND2_1555_OFF, NULL);
#endif
        if (primary && owner->glide_filter) packet8(primary->registers, ND2_FILTER_OFF, NULL);
        if (primary && primary->registers && owner->glide_stats)
            primary->registers[ND2_STATS_CONTROL / 4] = ND2_STATS_STOP;
#endif
        if (primary) request(primary->port, TEST_END, NULL, 0, NULL, 0);
#ifdef RS_XPDM_VS
        free_programs8(owner);
#ifdef RS_XPDM_PS
        free_pixels8(owner);
#ifdef RS_XPDM_GPU
        free_blocks8(owner);
#ifdef RS_XPDM_DDI9
        free_palettes9(owner);
#endif
#endif
#endif
#endif
        EngFreeMem(owner);
    }
    owner = NULL;
    local = NULL;
}
#ifdef RS_XPDM_GPU
static DWORD glide_swap_for(DWORD target)
{
    if (!owner || owner->failed || !owner->glide_timing ||
#ifdef RS_XPDM_DDI9
        (!owner->target.rgb565 && !owner->glide_rgba) ||
#else
        !owner->target.rgb565 ||
#endif
        owner->target.base != target) return 0;
    return owner->glide_swap;
}
#endif
// DirectDraw advances to the next attached page. Keep the render target
// on the back buffer without retaining a DirectDraw surface pointer.
static void flip_target(DWORD nextBack, DWORD newFront, DWORD backHandle, DWORD frontHandle, BOOL rotating)
{
    if (!owner) return;
    Render *r = &owner->target;
#ifdef RS_XPDM_GPU
    if (primary && (primary->ddi9 || rotating)) {
        if (!flip_registered8(owner, nextBack, newFront, backHandle, frontHandle,
                         primary->pitch, primary->width, primary->height)) owner->failed = TRUE;
    } else flip_surface8(owner, nextBack, newFront);
#endif
    if (r->base != newFront) return;
    if (owner->dirty || owner->inside) owner->failed = TRUE;
    owner->cleared = FALSE;
    r->base = nextBack;
    if (backHandle) owner->handle = backHandle;
#ifdef RS_XPDM_GPU
    owner->glide_front = owner->glide_swap == (RS8_GLIDE_PAGE_TAG | 1);
#ifdef RS_XPDM_DDI9
    owner->glide_front_base = nextBack;
#endif
    owner->glide_swap = 0;
    owner->reload_target = TRUE;
    keep_surface8(owner, owner->handle, r->base, r->pitch, r->draw.width, r->draw.height, FALSE);
    if (owner->sampling.type) {
        Surface8 *p = surface8(owner, owner->handle);
        if (p) {
            p->sample_type = owner->sampling.type;
            p->sample_base = owner->sampling.color;
        }
    }
#endif
    if (!targets_valid(r->base, r->draw.width, r->draw.height, r->pitch, r->depth, r->zPitch, r->rgb565) ||
        (r->image && !image_valid(r, r->image)))
        owner->failed = TRUE;
}
#ifdef RS_XPDM_GPU
// NT5 may omit CreateSurfaceEx for the other backs. A game can select
// any of them before presenting, including the original primary after
// one flip. Register the validated handles without changing the target.
static void register_flip_pages8(const Display *p, PDD_SURFACE_LOCAL first)
{
    const Render *r = &owner->target;
    const RECTL area = {0, 0, r->draw.width, r->draw.height};
    PDD_SURFACE_LOCAL pages[3];
    unsigned count = flip_peers(first, pages);
    for (unsigned i = 0; i < count; ++i) {
        PDD_SURFACE_LOCAL page = pages[i];
        DWORD key = page->lpSurfMore ? page->lpSurfMore->dwSurfaceHandle : 0;
        if (!key || surface8(owner, key) || sample_type8(page) ||
            !(page->ddsCaps.dwCaps & (i ? DDSCAPS_3DDEVICE : DDSCAPS_FRONTBUFFER))) continue;
        PDD_SURFACE_GLOBAL g = video_surface(p, page, &area);
        if (g && !!g->fpVidMem == !!i && g->lPitch == (LONG)r->pitch &&
            g->wWidth == r->draw.width && g->wHeight == r->draw.height &&
            targets_valid(g->fpVidMem, g->wWidth, g->wHeight, g->lPitch, r->depth, r->zPitch, r->rgb565))
            keep_surface8(owner, key, g->fpVidMem, g->lPitch, g->wWidth, g->wHeight, FALSE);
    }
}
#endif

static DWORD APIENTRY rs_new(D3DNTHAL_CONTEXTCREATEDATA *d)
{
    d->ddrval = DDERR_UNSUPPORTED;
    if (!d->lpDDS || !d->lpDDS->lpGbl) return DDHAL_DRIVER_HANDLED;
    DD_SURFACE_GLOBAL *s = d->lpDDS->lpGbl;
    DWORD caps = d->lpDDS->ddsCaps.dwCaps;
    if (!d->lpDDLcl || !d->lpDDLcl->lpGbl) return DDHAL_DRIVER_HANDLED;
    Display *adapter = d->lpDDLcl->lpGbl->dhpdev;
    if (!adapter || adapter != primary) return DDHAL_DRIVER_HANDLED;
    BOOL rgb565 = adapter->bpp == 16;
    PDD_SURFACE_LOCAL zs = d->lpDDSZLcl;
    DD_SURFACE_GLOBAL *zg = zs ? zs->lpGbl : NULL;
#ifdef RS_XPDM_GPU
    DWORD type = sample_type8(d->lpDDS);
    if (!sample_allocation8(adapter, d->lpDDS, FALSE) ||
        (zs && (sample_type8(zs) != type || !sample_allocation8(adapter, zs, TRUE))))
        return DDHAL_DRIVER_HANDLED;
#endif
#ifdef RS_XPDM_DDI9
    DWORD chain = caps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER | DDSCAPS_FLIP);
    unsigned rows = context_rows9(s->wWidth, s->wHeight, s->fpVidMem, rgb565, chain, type,
                                  adapter->large_targets);
#elif defined(XPDM_VARIABLE_ROWS)
    const unsigned rows = YRES;
#endif
    if (zs && (!zg ||
               (zs->ddsCaps.dwCaps & (DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY)) !=
                   (DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY) ||
               !(zs->dwFlags & DDRAWISURF_HASPIXELFORMAT) || !depth_format(&zg->ddpfSurface) ||
               !heap_rows_valid(zg->fpVidMem, zg->wWidth, zg->wHeight, zg->lPitch,
                                depth_size8(&zg->ddpfSurface), rows) ||
               zg->wWidth != s->wWidth || zg->wHeight != s->wHeight))
        return DDHAL_DRIVER_HANDLED;
    RECTL area = {0, 0, s->wWidth, s->wHeight};
    if (!video_surface(adapter, d->lpDDS, &area) || (!s->fpVidMem && !(caps & DDSCAPS_FLIP)) ||
#ifndef RS_XPDM_GPU
        (adapter->cards == 1 && (s->wWidth > 800 || s->wHeight > 600)) ||
#endif
        (caps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE)) ||
        !targets_rows_valid(s->fpVidMem, s->wWidth, s->wHeight, s->lPitch, zg ? zg->fpVidMem : 0,
                            zg ? zg->lPitch : 0, rgb565, rows))
        return DDHAL_DRIVER_HANDLED;

    EngAcquireSemaphore(lock);
    if (!owner && primary == adapter && (owner = EngAllocMem(FL_ZERO_MEMORY, sizeof(Frame), 0x44443352))) {
        local = d->lpDDLcl;
#ifdef RS_XPDM_GPU
        owner->dd_local = local;
        if (type) owner->sampling = (Samples8){type, s->fpVidMem + s->lPitch * s->wHeight,
                                               zg ? zg->wHeight : 0};
        owner->sampler_lod = primary->sampler_lod;
        owner->anisotropy = primary->anisotropy;
        owner->cube_anisotropy = primary->cube_anisotropy;
        owner->coordinate_wrap = primary->coordinate_wrap;
        owner->texture4k = primary->texture4k;
        owner->projected = primary->projected;
        owner->sm3 = primary->sm3;
        owner->glide_depth = primary->glide_depth;
        owner->glide_timing = rgb565 && primary->glide_depth && queue_supported(primary) &&
                              rs_beam_supported(primary->registers[ND2_RASTER_POSITION / 4]);
        owner->glide_pages = owner->glide_timing && primary->front565;
#ifdef RS_XPDM_DDI9
        owner->glide_chain15 = owner->glide_pages && (caps & DDSCAPS_FLIP) && !type &&
                               primary->bpp == 16 && primary->glide_dither && primary->output_ops &&
                               nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_1555);
        owner->glide_eq = owner->glide_chain15 &&
                          nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_EQ);
        owner->glide_chain2 = owner->glide_chain15 &&
                              nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS2);
        owner->glide_chain2a1 = owner->glide_chain2 &&
                                nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS2A1);
        owner->glide_chain32 = !rgb565 && (caps & DDSCAPS_FLIP) && !type && primary->front8888 &&
                               primary->bpp == 32 && primary->glide_depth && queue_supported(primary) &&
                               rs_beam_supported(primary->registers[ND2_RASTER_POSITION / 4]);
        // Windowed D3D8 uses a lockable XRGB copy surface. Keep the
        // private alpha opt-in tied to that allocation, never scanout.
        if (!(caps & (DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER)) &&
            !rgb565 && !type && primary->bpp == 32 && primary->glide_prefog && primary->argb &&
            queue_supported(primary) && s->fpVidMem >= XPDM_HEAP)
            owner->glide_window_base = s->fpVidMem;
        if (!(caps & (DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER)) &&
            rgb565 && !type && primary->bpp == 16 && primary->glide_depth &&
            s->fpVidMem >= XPDM_HEAP && queue_supported(primary) &&
            (!zg || depth_surface8(&zg->ddpfSurface) == SURFACE_D16) &&
            nd2_features8(primary->registers[ND2_GPU_FEATURES8 / 4], ND2_GLIDE_WINDOW565)) {
            owner->glide_window565 = s->fpVidMem;
            owner->glide_window_z16 = zg ? zg->fpVidMem : 0;
        }
        owner->glide_z24 = owner->glide_chain32 && primary->glide_z24;
        owner->glide_prefog = owner->glide_z24 && primary->glide_prefog;
        owner->glide_chain4 = nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS4);
        owner->glide_chain8 = nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS8);
        owner->glide_chain2a8 = owner->glide_z24 &&
                                nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_GLIDE_SS2A8);
#endif
        owner->glide_mips = primary->glide_mips;
        owner->glide_tmu = primary->glide_tmu;
        owner->glide_combine = primary->glide_combine;
        owner->glide_fog = primary->glide_fog;
        owner->glide_dither = primary->glide_dither;
        owner->glide_alpha = primary->glide_alpha;
        owner->matrix_palette = primary->matrix_palette;
        owner->vertex_tween = primary->vertex_tween;
        owner->texture_inputs = primary->texture_inputs;
#ifdef RS_XPDM_DDI9
        owner->indexed_textures = primary->indexed_textures;
        owner->yuv_blit = primary->yuv_blit;
#endif
        owner->lines = primary->lines;
        owner->polygon_fill = primary->polygon_fill;
        owner->smooth_lines = primary->smooth_lines;
        owner->line_aa = FALSE;
        owner->last_pixel = TRUE;
        owner->table_fog = primary->table_fog;
        owner->ps13 = primary->ps13;
        owner->ps14 = primary->ps14;
        owner->address_modes = primary->address_modes;
#ifdef RS_XPDM_DDI9
        if (primary->ddi9) restore_buffers9(owner);
        owner->vs20 = primary->vs20;
        owner->vs2x = primary->vs2x;
        owner->ps2b = primary->ps2b;
        owner->ps2a = primary->ps2a;
        owner->ps_static = primary->ps_static;
        owner->ps_dynamic = primary->ps_dynamic;
        owner->ps20 = primary->ps20;
        owner->fixed8 = primary->fixed8;
        owner->packed_rgb = packed_rgb9();
        owner->srgb_channels = srgb_channels9();
        owner->volume = primary->volume;
        owner->volume_anisotropy = primary->volume_anisotropy;
        owner->wrap_sm3 = primary->wrap_sm3;
        owner->volume_formats = primary->volume_formats;
        owner->autogen = primary->autogen;
        owner->output_ops = primary->output_ops;
        owner->output9 = primary->output9;
        owner->user_clip = primary->user_clip;
        owner->vertex_formats = primary->vertex_formats;
        owner->event_query = primary->event_query;
        owner->occlusion_query = primary->occlusion_query;
        owner->time_query = primary->time_query;
        owner->index32 = primary->index32;
        owner->opaque_blit = primary->opaque_blit;
        owner->unorm_targets = unorm_targets9();
        owner->offscreen565 = !rgb565 && offscreen565_9();
        owner->samples565 = owner->offscreen565 && samples565_9();
        owner->mrt = primary->mrt;
        owner->fp_targets = primary->fp_targets;
        owner->tall_targets = primary->tall_targets;
        owner->large_targets = primary->large_targets;
        owner->independent_bits = primary->independent_bits;
        owner->d24s8 = primary->d24s8;
        owner->d24x4s4 = primary->d24x4s4;
        owner->d15s1 = primary->d15s1;
        owner->d32f = primary->d32f;
        owner->d32 = primary->d32;
        owner->d24fs8 = primary->d24fs8;
        owner->d24fs8_ms = primary->d24fs8_ms;
        owner->two_sided = primary->two_sided;
        owner->srgb = primary->srgb;
        owner->mrt_srgb = owner->srgb && owner->mrt && owner->fp_targets && primary->registers &&
                          nd2_features9(primary->registers[ND2_GPU_FEATURES9 / 4], ND2_MRT_SRGB);
        owner->argb = primary->argb;
        owner->alpha_target = window_argb9(adapter, d->lpDDS);
        owner->alpha_blend = primary->alpha_blend;
        DWORD zs_format = zg ? depth_surface8(&zg->ddpfSurface) : 0;
        owner->packed_depth = zs_format == SURFACE_D16 ? 0 : zs_format;
#endif
#endif
        owner->target.rgb565 = rgb565;
        owner->target.base = s->fpVidMem;
        owner->target.pitch = s->lPitch;
        owner->target.draw.width = s->wWidth;
        owner->target.draw.height = s->wHeight;
        if (d->lpDDS->lpSurfMore) owner->handle = d->lpDDS->lpSurfMore->dwSurfaceHandle;
        if (zg) {
            owner->target.depth = zg->fpVidMem;
            owner->target.zPitch = zg->lPitch;
            if (zs->lpSurfMore) owner->zHandle = zs->lpSurfMore->dwSurfaceHandle;
            owner->z = 1;
            owner->zWrite = 1;
            owner->zFunc = 4; // D3D default LESSEQUAL
            xpdm_report(XP_DEPTH, zg->fpVidMem);
            xpdm_report(XP_ZPITCH, zg->lPitch);
        }
        if (!++next_id) ++next_id;
        owner->id = next_id;
        owner->fill = 3;
        owner->shade = 2;
        owner->cull = 3;
        owner->perspective = 1;
        owner->addressU = owner->addressV = owner->mip = 1;
        owner->minFilter = owner->magFilter = 1;
        owner->colorOp = 4;
        owner->arg1 = 2;
        owner->arg2 = 1;
#ifdef RS_XPDM_DX8
        if (!open8(owner, adapter)) {
            clear_context();
            EngReleaseSemaphore(lock);
            return DDHAL_DRIVER_HANDLED;
        }
#endif
#ifdef RS_XPDM_GPU
        if ((caps & DDSCAPS_FLIP) && !type) register_flip_pages8(adapter, d->lpDDS);
#endif
#ifdef RS_XPDM_CONTEXT9
        owner->legacy_dp2 = legacy_runtime7(d->dwhContext);
        owner->display7 = owner->legacy_dp2 && (caps & DDSCAPS_FLIP) && !type &&
                          (rgb565 ? primary->front565 : primary->front8888);
#endif
        d->dwhContext = owner->id;
        d->ddrval = DD_OK;
        xpdm_report(XP_PITCH, s->lPitch);
        xpdm_report(XP_SHAPE, (s->wHeight << 16) | s->wWidth);
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_end(D3DNTHAL_CONTEXTDESTROYDATA *d)
{
    EngAcquireSemaphore(lock);
    if (owner && d->dwhContext == owner->id) clear_context();
    EngReleaseSemaphore(lock);
    d->ddrval = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_extra(PDD_CREATESURFACEEXDATA d)
{
    PDD_SURFACE_LOCAL s = d->lpDDSLcl;
    DD_SURFACE_GLOBAL *g = s ? s->lpGbl : NULL;
    DWORD handle = s && s->lpSurfMore ? s->lpSurfMore->dwSurfaceHandle : 0;
    EngAcquireSemaphore(lock);
#ifdef RS_XPDM_GPU
    if (handle && d->lpDDLcl && primary && primary->ddi9) {
        RS8Image image = {0};
        // A zero system address releases the staging allocation. This
        // can arrive between ContextDestroy and the next ContextCreate.
        BOOL staging = g && g->fpVidMem && (s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) &&
                       (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE) && !(cube_flags8(s) & DDSCAPS2_CUBEMAP);
        unsigned depth = 0, volume_layout = 1;
#ifdef RS_XPDM_DDI9
        StoredChain9 rows = {0};
        if (staging && (cube_flags8(s) & DDSCAPS2_VOLUME)) {
            staging = record_volume9(primary, s, &image, DDSCAPS_SYSTEMMEMORY, &volume_layout);
            depth = volume_depth9(s);
        } else if (staging && raw_rows9(primary,s)) {
            staging = record_rows9(s,&rows);
        } else
#endif
        if (staging) staging = record_chain(primary, s, &image, DDSCAPS_SYSTEMMEMORY, NULL);
        const DWORD plain = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        BOOL offscreen = g && g->fpVidMem && (s->ddsCaps.dwCaps & (plain | DDSCAPS_TEXTURE |
                         DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY | DDSCAPS_EXECUTEBUFFER)) == plain &&
                         g->wWidth && g->wWidth <= xpdm_columns(surface_rows9(primary)) && g->wHeight &&
                         g->wHeight <= surface_rows9(primary) && g->lPitch > 0;
        if (offscreen) {
            image.width = g->wWidth;
            image.height = g->wHeight;
            image.format = local_format(primary, s);
            staging = (image.format == RS8_565 || image.format == RS8_X8888 ||
                       (primary && primary->fp_targets && local_target_bytes9(image.format)) ||
                       (primary && primary->argb && image.format == RS8_8888)) &&
                      rs8_append_level(&image, g->fpVidMem, g->lPitch);
        }
        BOOL registered;
#ifdef RS_XPDM_DDI9
        const DWORD execute = DDSCAPS_SYSTEMMEMORY | DDSCAPS_EXECUTEBUFFER;
        if (g && (s->ddsCaps.dwCaps & (execute | DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY)) == execute)
            registered = stage_buffer9(d->lpDDLcl, handle, g->fpVidMem, g->dwLinearSize);
        else if (g && g->fpVidMem && (s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) &&
                 (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE) && (cube_flags8(s) & DDSCAPS2_CUBEMAP))
            registered = stage_cube9(primary, d->lpDDLcl, s);
        else
#endif
            registered = stage_image9(d->lpDDLcl, handle, staging ? &image : NULL);
        if (!registered) {
            EngReleaseSemaphore(lock);
            d->ddRVal = DDERR_OUTOFMEMORY;
            return DDHAL_DRIVER_HANDLED;
        }
        if (staging) {
            Staging9 *entry = *staged9(d->lpDDLcl, handle);
            entry->plain = offscreen;
            entry->depth = depth;
            entry->volume_layout = volume_layout;
#ifdef RS_XPDM_DDI9
            staged_rows9(entry,&rows);
#endif
        }
        // An unmap retires just the staging descriptor. In particular,
        // a queued system release cannot evict a newer local cube face.
        if ((s->ddsCaps.dwCaps & (DDSCAPS_SYSTEMMEMORY | DDSCAPS_TEXTURE)) ==
            (DDSCAPS_SYSTEMMEMORY | DDSCAPS_TEXTURE)) {
            if (g && g->fpVidMem && owner && local == d->lpDDLcl) {
                forget8(owner, handle, 0);
                release_surface8(owner, handle, 0);
            }
            EngReleaseSemaphore(lock);
            d->ddRVal = DD_OK;
            return DDHAL_DRIVER_HANDLED;
        }
    }
#endif
    if (owner && local == d->lpDDLcl && g && handle) {
#ifdef RS_XPDM_DDI8
        DWORD flags = s->ddsCaps.dwCaps;
#ifdef RS_XPDM_DDI9
        if (g->fpVidMem && owner->cubes && (flags & DDSCAPS_TEXTURE)) {
            unsigned prior = image_face9(owner, handle, NULL);
            if (prior && owner->cube[prior-1]) forget8(owner, handle, 0);
        }
#endif
        const DWORD execute = DDSCAPS_SYSTEMMEMORY | DDSCAPS_EXECUTEBUFFER;
        if ((flags & (execute | DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY)) == execute)
            register_buffer8(owner, handle, g->fpVidMem, g->dwLinearSize);
        else register_buffer8(owner, handle, 0, 0);
#ifdef RS_XPDM_GPU
        // A new association replaces an old role even across pools.
        // Releasing a system buffer does not release a video surface.
        if (!(flags & DDSCAPS_SYSTEMMEMORY) || g->fpVidMem)
            release_surface8(owner, handle, 0);
        if ((flags & (DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY | DDSCAPS_NONLOCALVIDMEM)) ==
            DDSCAPS_VIDEOMEMORY && (g->fpVidMem || (flags & DDSCAPS_FLIP))) {
            if (flags & DDSCAPS_ZBUFFER) {
                if ((s->dwFlags & DDRAWISURF_HASPIXELFORMAT) && depth_format(&g->ddpfSurface))
                    keep_surface8(owner, handle, g->fpVidMem, g->lPitch, g->wWidth, g->wHeight,
                                  depth_surface8(&g->ddpfSurface));
            } else if (flags & (DDSCAPS_3DDEVICE | DDSCAPS_FLIP)) {
                DWORD format = local_format(primary, s);
                if ((format != RS8_8888 && !target_bytes9(owner, format)) ||
                    !(flags & (DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE))) {
                    BOOL kept = keep_color9(owner, handle, g->fpVidMem, g->lPitch,
                                            g->wWidth, g->wHeight, format, FALSE);
#ifdef RS_XPDM_DDI9
                    if (kept && format == RS8_X8888 &&
                        !(flags & (DDSCAPS_FLIP | DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER |
                                   DDSCAPS_BACKBUFFER | DDSCAPS_TEXTURE)))
                        surface8(owner, handle)->offscreen = TRUE;
#else
                    (void)kept;
#endif
                }
            } else if (primary && primary->ddi9 && (flags & DDSCAPS_OFFSCREENPLAIN) && !(flags & DDSCAPS_TEXTURE)) {
                DWORD format = local_format(primary, s);
#ifdef RS_XPDM_DDI9
                if (local_yuv9(s)) format = g->ddpfSurface.dwFourCC;
#endif
                keep_color9(owner, handle, g->fpVidMem, g->lPitch, g->wWidth, g->wHeight, format, TRUE);
            }
            Surface8 *p = surface8(owner, handle);
            if (p && sample_type8(s) && !(flags & DDSCAPS_FRONTBUFFER)) {
                if (p->plain || !sample_allocation8(primary, s, !!p->depth))
                    release_surface8(owner, handle, 0);
                else {
                    p->sample_type = sample_type8(s);
                    if (!p->depth) p->sample_base = p->base + p->pitch * p->height;
                }
            }
        }
#endif
#endif
        // CreateSurfaceEx only reports releases for system memory.
        // After Reset a dynamic VB can already reuse the offscreen
        // handle while SETRENDERTARGET2 is still queued. Only
        // DdDestroySurface can retire the local colour/depth surface.
        if (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE) {
#ifdef RS_XPDM_DX8
#ifdef RS_XPDM_TL
            RS8Image *tex = replace8(owner, handle);
            DWORD *handles = NULL;
#ifdef RS_XPDM_RT_LEVELS
            DWORD mip[RS8_WIDE_LODS];
            if (flags & DDSCAPS_3DDEVICE) handles = mip;
#endif
#ifdef RS_XPDM_DDI9
            if (tex && (flags & DDSCAPS_ZBUFFER)) {
                // Only register a view of a depth surface actually kept
                // for this handle. The ordinary colour path rejects Z.
                Surface8 *z = surface8(owner, handle);
                RS8Image map = {0};
                if (z) map.format = depth_sampler9(z->depth, primary->shadow_depths);
                if (z && map.format && !z->sample_type &&
                    z->base == g->fpVidMem && !(cube_flags8(s) & (DDSCAPS2_CUBEMAP | DDSCAPS2_VOLUME))) {
                    map.width = z->width;
                    map.height = z->height;
                    if (rs8_append_level(&map, z->base, z->pitch) && rs8_image_valid(&map, FB_SIZE, texture_end9())) {
                        vertex_copy8(tex, &map, sizeof map);
                        ++owner->shadow_count;
                    }
                }
                if (!tex->levels) forget8(owner, handle, 0);
            } else if (tex && (cube_flags8(s) & DDSCAPS2_VOLUME)) {
                if (!register_volume9(owner, primary, s, tex)) forget8(owner, handle, 0);
            } else
#endif
#ifdef RS_XPDM_PS
            if (tex && (cube_flags8(s) & DDSCAPS2_CUBEMAP)) {
                if (!register_cube8(owner, primary, s, tex)) forget8(owner, handle, 0);
            } else
#endif
            if (tex && !record_image(primary, s, tex, handles)) forget8(owner, handle, 0);
#ifdef RS_XPDM_DDI9
            else if (tex && automatic9(s)) {
                if (!tail_chain9(s, tex)) forget8(owner, handle, 0);
                else register_auto9(owner, s, tex);
            }
#ifdef RS_XPDM_RT_LEVELS
            else if (tex && handles && tex->levels > 1)
                keep_mip_targets9(owner, handle, tex, handles);
#endif
            else if (tex && tex->levels == 1 && g->dwReserved1 && g->lPitch > 0 &&
                     g->dwBlockSizeY <= (texture_end9() - g->fpVidMem) / (DWORD)g->lPitch &&
                     g->dwBlockSizeY * (DWORD)g->lPitch >= g->dwReserved1)
                owner->mip_bytes[tex - owner->images] = g->dwReserved1;
#endif
#else
            if (handle < RS8_HANDLES) {
                RS8Image *tex = &owner->images[handle];
                if (!record_image(primary, s, tex, NULL)) tex->levels = 0;
            }
#endif
#else
            if (handle == owner->imageHandle) owner->imageHandle = owner->imageBase = 0;
            const DWORD other = DDSCAPS_SYSTEMMEMORY | DDSCAPS_MIPMAP | DDSCAPS_ZBUFFER |
                                DDSCAPS_PRIMARYSURFACE | DDSCAPS_NONLOCALVIDMEM;
            // This lab binds just one local image, created after the device.
            // Keep only a validated offset, never a surface pointer.
            if ((s->ddsCaps.dwCaps & (DDSCAPS_VIDEOMEMORY | other)) == DDSCAPS_VIDEOMEMORY &&
                g->lPitch == 512 && texture_surface(primary, s) && image_valid(&owner->target, g->fpVidMem)) {
                owner->imageHandle = handle;
                owner->imageBase = g->fpVidMem;
            }
#endif
        }
    }
    EngReleaseSemaphore(lock);
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
// Video-memory surfaces are released through DdDestroySurface, not
// through a second CreateSurfaceEx. Leave heap deallocation to DirectDraw.
static DWORD APIENTRY rs_destroy(PDD_DESTROYSURFACEDATA d)
{
    PDD_SURFACE_LOCAL s = d->lpDDSurface;
    DWORD base = s && s->lpGbl ? s->lpGbl->fpVidMem : 0;
    EngAcquireSemaphore(lock);
#ifdef RS_XPDM_DDI9
    // An overlay can be the only DirectDraw object. No D3D device
    // need exist when a visible allocation is returned to the heap.
    if (primary && primary->video.format && s && s->lpGbl &&
        !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) &&
        (s->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE || base == primary->video.base))
        overlay_hide9(primary);
#endif
#ifdef RS_XPDM_DDI8
    if (owner && s && s->lpSurfMore && (s->ddsCaps.dwCaps & DDSCAPS_EXECUTEBUFFER))
        release_buffer8(owner, s->lpSurfMore->dwSurfaceHandle, base);
#endif
    if (owner && s && s->lpGbl && !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) &&
        (base || (s->ddsCaps.dwCaps & DDSCAPS_FLIP))) {
#ifdef RS_XPDM_GPU
        if (primary && primary->lfb_window == base) end_lfb8();
        release_surface8(owner, 0, base);
#endif
        if (owner->target.base == base || (base && owner->target.depth == base))
            clear_context();
#ifdef RS_XPDM_DX8
        else if (base && (s->ddsCaps.dwCaps & DDSCAPS_TEXTURE)) {
            DWORD handle = s->lpSurfMore ? s->lpSurfMore->dwSurfaceHandle : 0;
            // Managed textures may also have a system-memory surface.
            // A delayed release must not invalidate a different allocation.
#ifdef RS_XPDM_TL
            forget8(owner, handle, base);
#else
            if (handle && handle < RS8_HANDLES && owner->images[handle].offset[0] == base)
                owner->images[handle].levels = 0;
#endif
        }
#else
        else if (base && owner->imageBase == base) {
            owner->imageHandle = owner->imageBase = 0;
            if (owner->dirty && owner->target.image == base) owner->failed = TRUE;
        }
#endif
    }
    EngReleaseSemaphore(lock);
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_NOTHANDLED;
}
static DWORD APIENTRY rs_free_local(PDD_DESTROYDDLOCALDATA d)
{
    EngAcquireSemaphore(lock);
    if (local == d->pDDLcl) clear_context();
#ifdef RS_XPDM_GPU
    if (d->pDDLcl) release_staging9(d->pDDLcl);
#endif
    EngReleaseSemaphore(lock);
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_set(D3DNTHAL_SETRENDERTARGETDATA *d)
{
    // Older runtimes describe the surfaces instead of sending DP2
    // handles. Keep the current pair or resolve a registered GPU pair.
    d->ddrval = DDERR_UNSUPPORTED;
    EngAcquireSemaphore(lock);
    DD_SURFACE_GLOBAL *color = d->lpDDS ? d->lpDDS->lpGbl : NULL;
    DD_SURFACE_GLOBAL *z = d->lpDDSZ ? d->lpDDSZ->lpGbl : NULL;
    if (owner && !owner->failed && owner->id == d->dwhContext && color) {
        Render *r = &owner->target;
        if (color->fpVidMem == r->base && color->lPitch == (LONG)r->pitch && color->wWidth == r->draw.width &&
            color->wHeight == r->draw.height &&
            (!d->lpDDSZ ? !r->depth
                        : (z && r->depth && z->fpVidMem == r->depth && z->lPitch == (LONG)r->zPitch &&
                           z->wWidth == r->draw.width && z->wHeight == r->draw.height)))
            d->ddrval = DD_OK;
#ifdef RS_XPDM_GPU
        else if (d->lpDDS->lpSurfMore && (!d->lpDDSZ || (z && d->lpDDSZ->lpSurfMore))) {
            DWORD handle = d->lpDDS->lpSurfMore->dwSurfaceHandle;
            DWORD depth = z ? d->lpDDSZ->lpSurfMore->dwSurfaceHandle : 0;
            Surface8 *a = surface8(owner, handle), *b = surface8(owner, depth);
            if (a && a->base == color->fpVidMem && a->pitch == (DWORD)color->lPitch &&
                a->width == color->wWidth && a->height == color->wHeight &&
                (!z || (b && b->base == z->fpVidMem && b->pitch == (DWORD)z->lPitch &&
                        b->width == z->wWidth && b->height == z->wHeight)) &&
                select_target8(owner, handle, depth)) d->ddrval = DD_OK;
        }
#endif
    }
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_vfy(D3DNTHAL_VALIDATETEXTURESTAGESTATEDATA *d)
{
    EngAcquireSemaphore(lock);
    d->dwNumPasses = 1;
    BOOL valid = owner && owner->id == d->dwhContext;
#ifdef RS_XPDM_TL
    if (valid) valid = texture_ok(owner);
#else
    if (valid && owner->tex) valid = texture_ok(owner);
#endif
    d->ddrval = valid ? DD_OK : DDERR_UNSUPPORTED;
    EngReleaseSemaphore(lock);
    return DDHAL_DRIVER_HANDLED;
}
static DWORD APIENTRY rs_state(PDD_GETDRIVERSTATEDATA d)
{
    d->ddRVal = DDERR_UNSUPPORTED;
    return DDHAL_DRIVER_HANDLED;
}

// Windows 2000 SP4 on this PC-98 has a 2 GiB process address space.
// Validate the full byte range before pinning. An application never
// supplies the buffer that receives the generated command stream.
static const BYTE *block(DWORD base, DWORD offset, DWORD size)
{
    if (!process_range(base, offset, size)) return NULL;
    return (const BYTE *)(base + offset);
}
static const BYTE *surface_block(PDD_SURFACE_LOCAL s, DWORD offset, DWORD size)
{
    if (!s || !(s->ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || !s->lpGbl ||
        !allow(offset, size, s->lpGbl->dwLinearSize))
        return NULL;
    return block(s->lpGbl->fpVidMem, offset, size);
}
#ifdef RS_XPDM_DDI8
// A UM stream already belongs to the secured DP2 call. A handle names
// only a user span. Pin the exact referenced subrange for this draw,
// never across a flip, unlock or return to the runtime.
static BOOL send_stream8(Frame *f, const StreamDraw8 *draw)
{
    Vertices v = {.v = (const BYTE *)draw->vertices, .bytes = draw->bytes,
                  .stride = f->stream.stride, .type = f->stream.fvf};
#ifdef RS_XPDM_GPU
    if (draw->packed_stride) {
        HANDLE pin[RS8_STREAMS + 1];
        unsigned n = 0;
        BOOL ok = TRUE;
        v.v = (const BYTE *)&f->gather;
        v.stride = draw->packed_stride;
        for (unsigned j = 0; j < RS8_STREAMS; ++j) {
            const RS8Source *s = &f->gather.source[j];
            if (!s->bytes || (draw->user && !j)) continue;
            pin[n] = EngSecureMem((PVOID)s->base, s->bytes);
            if (!pin[n]) { ok = FALSE; break; }
            ++n;
        }
        if (ok && draw->indices) {
            pin[n] = EngSecureMem((PVOID)draw->indices, draw->index_bytes);
            if (pin[n]) ++n;
            else ok = FALSE;
        }
        if (ok) ok = submit8(f, &v, draw->count, draw->primitive, draw->start, draw->indices, draw->step);
        while (n) EngUnsecureMem(pin[--n]);
        return ok;
    }
#endif
    HANDLE vertices = NULL, indices = NULL;
    if (!draw->user && !(vertices = EngSecureMem((PVOID)v.v, v.bytes))) return FALSE;
    BOOL ok = !draw->indices || (indices = EngSecureMem((PVOID)draw->indices, draw->index_bytes));
    if (ok) ok = submit8(f, &v, draw->count, draw->primitive, draw->start, draw->indices, draw->step);
    if (indices) EngUnsecureMem(indices);
    if (vertices) EngUnsecureMem(vertices);
    return ok;
}
#endif
static DWORD APIENTRY rs_dp2(D3DNTHAL_DRAWPRIMITIVES2DATA *d)
{
    // dwVertexSize and ddrval share storage.
    DWORD size = d->dwVertexSize;
    d->dwErrorOffset = 0;
    d->ddrval = DDERR_UNSUPPORTED;
    // Direct3D 8 also sets REQVERTEXBUFSIZE on a state-only submission.
    // We consume synchronously and never swap either buffer. The requested
    // sizes are hints for replacement buffers, not lengths of the inputs.
    DWORD supported = D3DNTHALDP2_USERMEMVERTICES | D3DNTHALDP2_SWAPVERTEXBUFFER |
                      D3DNTHALDP2_SWAPCOMMANDBUFFER | D3DNTHALDP2_REQVERTEXBUFSIZE |
                      D3DNTHALDP2_REQCOMMANDBUFSIZE;
    if (d->dwFlags & ~supported || size > DP2_STRIDE || d->dwVertexLength > DP2_VERTICES ||
        d->dwCommandLength > DP2_COMMAND_BYTES)
        return DDHAL_DRIVER_HANDLED;
    if (!d->dwCommandLength) {
#ifdef RS_XPDM_DDI9
        // Finish a split query reply. The preceding nonempty submission
        // already waited for these events. Only pin the reply itself.
        PDD_SURFACE_LOCAL s = d->lpDDCommands;
        // The Windows 2000 runtime can still report vertex bytes on this
        // call. No vertex command exists, so never access that buffer.
        if (!s || !s->lpGbl) return DDHAL_DRIVER_HANDLED;
        EngAcquireSemaphore(lock);
        Frame *f = owner;
        if (primary && f && f->id == d->dwhContext && !f->failed && f->event_query) {
            DWORD n = response_space9(f, d->dwCommandOffset, s->lpGbl->dwLinearSize);
            BYTE *dst = n ? (BYTE *)surface_block(s, d->dwCommandOffset, n) : NULL;
            HANDLE pin = dst ? EngSecureMem(dst, n) : NULL;
            if (pin) {
                d->dwErrorOffset = respond9(f, dst, n);
                d->ddrval = DD_OK;
                EngUnsecureMem(pin);
            } else if (!f->issued) d->ddrval = DD_OK;
        }
        EngReleaseSemaphore(lock);
#endif
        return DDHAL_DRIVER_HANDLED;
    }
    Vertices vp = {.stride = size, .type = d->dwVertexType};
    DWORD secure = 0;
    if (d->dwVertexLength) {
        vp.bytes = d->dwVertexLength * size;
        secure = vp.bytes;
        if (d->dwFlags & D3DNTHALDP2_USERMEMVERTICES) {
            vp.v = block((DWORD)d->lpVertices, d->dwVertexOffset, vp.bytes);
        } else {
            PDD_SURFACE_LOCAL s = d->lpDDVertex;
#ifdef RS_XPDM_TL
            if (s && s->lpGbl && (s->ddsCaps.dwCaps & DDSCAPS_EXECUTEBUFFER)) {
                vp.extent = vertex_extent8(s->lpGbl->dwLinearSize, d->dwVertexOffset, size);
                if (vp.extent < vp.bytes) return DDHAL_DRIVER_HANDLED;
                secure = vp.extent;
            }
#endif
            vp.v = surface_block(s, d->dwVertexOffset, secure);
        }
        if (!size || !vp.v) return DDHAL_DRIVER_HANDLED;
    }
    const BYTE *data = surface_block(d->lpDDCommands, d->dwCommandOffset, d->dwCommandLength);
    if (!data) return DDHAL_DRIVER_HANDLED;
    HANDLE ch = EngSecureMem((PVOID)data, d->dwCommandLength), vh = NULL;
    if (!ch) return DDHAL_DRIVER_HANDLED;
    if (secure && !(vh = EngSecureMem((PVOID)vp.v, secure))) {
        EngUnsecureMem(ch);
        return DDHAL_DRIVER_HANDLED;
    }
    EngAcquireSemaphore(lock);
    Frame *f = owner;
    if (f && f->id == d->dwhContext && primary) {
        DWORD off = 0;
        BOOL ok = commands(f, data, d->dwCommandLength, &vp, &off);
        if (ok && f->dirty && !f->inside) {
#ifdef RS_XPDM_DX8
            ok = present8(f);
#else
            Render *r = &f->target;
            if (r->depth) xpdm_report(XP_INDEXED, f->indexed);
            ok = request(primary->port, TEST_SCENE, r, render_bytes(r), NULL, 0);
            f->dirty = FALSE;
#endif
        }
#ifdef RS_XPDM_DDI9
        if (ok && f->issued) {
            // Fence once for the whole submission, after consuming its
            // last command. An event does not imply EndScene or Present.
            ok = primary->registers && primary->registers[ND2_GPU_WAIT / 4] == ND2_GPU_IDLE;
            if (ok) d->dwErrorOffset = respond9(f, (BYTE *)data, d->dwCommandLength);
        }
#endif
        if (ok)
            d->ddrval = DD_OK;
        else {
            f->failed = TRUE;
            d->dwErrorOffset = off;
            xpdm_report(XP_REJECTED, off);
        }
    }
    EngReleaseSemaphore(lock);
    if (vh) EngUnsecureMem(vh);
    EngUnsecureMem(ch);
    return DDHAL_DRIVER_HANDLED;
}
static BOOL same(const GUID *left, const GUID *right)
{
    for (unsigned i = 0; i < sizeof(GUID); i++)
        if (((const BYTE *)left)[i] != ((const BYTE *)right)[i]) return FALSE;
    return TRUE;
}
#ifdef RS_XPDM_DDI8
#include "caps8.inc"
#endif
static DWORD APIENTRY rs_info(PDD_GETDRIVERINFODATA d)
{
    static DD_MISCELLANEOUS2CALLBACKS ext = {.dwSize = sizeof(ext),
                                             .dwFlags = DDHAL_MISC2CB32_CREATESURFACEEX |
                                                        DDHAL_MISC2CB32_DESTROYDDLOCAL |
                                                        DDHAL_MISC2CB32_GETDRIVERSTATE,
                                             .GetDriverState = rs_state,
                                             .CreateSurfaceEx = rs_extra,
                                             .DestroyDDLocal = rs_free_local};
    static D3DNTHAL_CALLBACKS2 b = {
        .dwSize = sizeof(b), .dwFlags = D3DNTHAL2_CB32_SETRENDERTARGET, .SetRenderTarget = rs_set};
    static D3DNTHAL_CALLBACKS3 c = {
        sizeof(c), D3DNTHAL3_CB32_VALIDATETEXTURESTAGESTATE | D3DNTHAL3_CB32_DRAWPRIMITIVES2,
        NULL,      NULL,
        rs_vfy,    rs_dp2};
    const void *p = NULL;
    DWORD size = 0;
#ifdef RS_XPDM_DX8
#ifdef RS_XPDM_TL
    enum { samplers = 3 };
#else
    enum { samplers = 1 };
#endif
    static D3DNTHAL_D3DEXTENDEDCAPS x = {
        .dwSize = sizeof(x), .dwMinTextureWidth = 1, .dwMinTextureHeight = 1,
        .dwMaxTextureWidth = IMAGE_LIMIT, .dwMaxTextureHeight = IMAGE_LIMIT,
        .dwMaxAnisotropy = 1, .dwMaxTextureAspectRatio = IMAGE_LIMIT, .dwMaxTextureRepeat = 1024,
#ifdef RS_XPDM_TL
        .dwMaxActiveLights = RS8_LIGHTS, .dvMaxVertexW = 1.e10f,
        .dwVertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 |
            D3DVTXPCAPS_VERTEXFOG | D3DVTXPCAPS_DIRECTIONALLIGHTS |
            D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER,
#endif
        .dwFVFCaps = samplers, .dwTextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 |
            D3DTEXOPCAPS_SELECTARG2 | D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X |
            D3DTEXOPCAPS_MODULATE4X | D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED
#ifdef RS_XPDM_TL
            | D3DTEXOPCAPS_ADDSIGNED2X | D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH |
              D3DTEXOPCAPS_DOTPRODUCT3 | D3DTEXOPCAPS_BUMPENVMAP | D3DTEXOPCAPS_BUMPENVMAPLUMINANCE
#endif
        ,
        .wMaxTextureBlendStages = samplers, .wMaxSimultaneousTextures = samplers};
#else
    static D3DNTHAL_D3DEXTENDEDCAPS x = {.dwSize = sizeof(x),
                                         .dwMinTextureWidth = 256,
                                         .dwMinTextureHeight = 256,
                                         .dwMaxTextureWidth = 256,
                                         .dwMaxTextureHeight = 256,
                                         .dwMaxAnisotropy = 1,
                                         .dwMaxTextureAspectRatio = 1,
                                         .dwMaxTextureRepeat = 1,
                                         .dwFVFCaps = 1,
                                         .dwTextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 |
                                                            D3DTEXOPCAPS_SELECTARG2 | D3DTEXOPCAPS_MODULATE,
                                         .wMaxTextureBlendStages = 1,
                                         .wMaxSimultaneousTextures = 1};
#endif
    const GUID *id = &d->guidInfo;
    // NT5 can enumerate our single 16-bit, stencil-free format from
    // DDBD_16 alone. Leave the optional extended format query to the
    // runtime. Inspect the actual Z surface again at context creation.
#ifdef RS_XPDM_DDI9
    // NT5 can replace the first Flip after recreating a chain with
    // FlipToGDISurface(FALSE). That notification has no target address.
    // There is no separate hardware GDI mode here. Leave it to the
    // runtime to rotate the chain through DdFlip in both directions.
    static const DD_NTCALLBACKS nt = {.dwSize = sizeof(nt)};
#else
    static const DD_NTCALLBACKS nt = {
        .dwSize = sizeof(nt), .dwFlags = DDHAL_NTCB32_FLIPTOGDISURFACE, .FlipToGDISurface = rs_flip_gdi};
#endif
#ifdef RS_XPDM_DDI8
    // NT reuses GUID_DDStereoMode for GetDriverInfo2. Older stereo
    // queries have a different second DWORD, and are not capabilities.
    if (same(id, &GUID_DDStereoMode) && d->lpvData && ((const DWORD *)d->lpvData)[1] == 0xffffffffu) {
        if (!query_caps8(d, &x)) {
            d->ddRVal = DDERR_CURRENTLYNOTAVAIL;
            d->dwActualSize = 0;
        }
        return DDHAL_DRIVER_HANDLED;
    }
#endif
    if (same(id, &GUID_NTCallbacks)) {
        p = &nt;
        size = sizeof(nt);
    } else if (same(id, &GUID_D3DExtendedCaps)) {
        p = &x;
        size = sizeof(x);
    } else if (same(id, &GUID_Miscellaneous2Callbacks)) {
        p = &ext;
        size = sizeof(ext);
    } else if (same(id, &GUID_D3DCallbacks2)) {
        p = &b;
        size = sizeof(b);
    } else if (same(id, &GUID_D3DCallbacks3)) {
        p = &c;
        size = sizeof(c);
    } else if (same(id, &GUID_D3DParseUnknownCommandCallback)) {
        // This query supplies a pointer to a system helper. We never
        // dispatch unknown commands or call back through that pointer.
        d->ddRVal = DD_OK;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    } else {
        d->ddRVal = DDERR_CURRENTLYNOTAVAIL;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    }
    if (!d->lpvData || !d->dwExpectedSize) {
        d->ddRVal = DDERR_INVALIDPARAMS;
        d->dwActualSize = 0;
        return DDHAL_DRIVER_HANDLED;
    }
    for (unsigned i = 0; i < min(size, d->dwExpectedSize); ++i)
        ((BYTE *)d->lpvData)[i] = ((const BYTE *)p)[i];
    d->dwActualSize = size;
    d->ddRVal = DD_OK;
    return DDHAL_DRIVER_HANDLED;
}
static void init_d3d(DD_HALINFO *info)
{
    static D3DNTHAL_GLOBALDRIVERDATA g;
    static D3DNTHAL_CALLBACKS b;
#ifdef RS_XPDM_DX8
    static DDSURFACEDESC formats[RS8_FORMATS];
    for (unsigned i = 0; i < RS8_FORMATS; ++i) {
        DDSURFACEDESC *s = &formats[i];
        s->dwSize = sizeof(*s);
        s->dwFlags = DDSD_CAPS | DDSD_PIXELFORMAT;
        s->ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        pixel_format(&s->ddpfPixelFormat, i + 1);
    }
    g.dwNumTextureFormats = RS8_FORMATS;
    g.lpTextureFormats = formats;
#else
    static DDSURFACEDESC texture;
    texture.dwSize = sizeof(texture);
    texture.dwFlags = DDSD_CAPS | DDSD_PIXELFORMAT;
    texture.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    DDPIXELFORMAT *p = &texture.ddpfPixelFormat;
    p->dwSize = sizeof(*p);
    p->dwFlags = DDPF_RGB;
    p->dwRGBBitCount = 16;
    p->dwRBitMask = 0xf800;
    p->dwGBitMask = 0x07e0;
    p->dwBBitMask = 0x001f;
    g.dwNumTextureFormats = 1;
    g.lpTextureFormats = &texture;
#endif
    g.dwSize = sizeof(g);
    g.dwNumVertices = 1024;
    g.dwNumClipVertices = 20;
    D3DNTHALDEVICEDESC_V1 *h = &g.hwCaps;
    h->dwSize = sizeof(*h);
    h->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRICAPS | D3DDD_DEVICERENDERBITDEPTH |
                 D3DDD_DEVICEZBUFFERBITDEPTH | D3DDD_MAXVERTEXCOUNT;
    h->dcmColorModel = D3DCOLOR_RGB;
    h->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_CANRENDERAFTERFLIP |
                   D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_DRAWPRIMITIVES2 |
                   D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_TEXTUREVIDEOMEMORY;
#ifdef RS_XPDM_TL
    h->dwDevCaps |= D3DDEVCAPS_HWTRANSFORMANDLIGHT;
#endif
    h->dwDeviceRenderBitDepth = DDBD_32 | DDBD_16;
    h->dwDeviceZBufferBitDepth = DDBD_16;
    h->dpcTriCaps.dwTextureCaps =
        D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_SQUAREONLY;
    h->dpcTriCaps.dwTextureFilterCaps =
        D3DPTFILTERCAPS_LINEAR | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR;
    h->dpcTriCaps.dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE;
    h->dpcTriCaps.dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP;
    h->dpcTriCaps.dwZCmpCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL |
                               D3DPCMPCAPS_LESSEQUAL | D3DPCMPCAPS_GREATER | D3DPCMPCAPS_NOTEQUAL |
                               D3DPCMPCAPS_GREATEREQUAL | D3DPCMPCAPS_ALWAYS;
    h->dwMaxVertexCount = 65535;
    h->dpcLineCaps.dwSize = h->dpcTriCaps.dwSize = sizeof(D3DPRIMCAPS);
    h->dpcTriCaps.dwMiscCaps = D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    h->dpcTriCaps.dwShadeCaps = D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_COLORGOURAUDRGB;
    h->dpcTriCaps.dwRasterCaps = D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_ZTEST;
    h->dpcTriCaps.dwSrcBlendCaps = D3DPBLENDCAPS_ONE;
    h->dpcTriCaps.dwDestBlendCaps = D3DPBLENDCAPS_ZERO;
#ifdef RS_XPDM_DX8
    D3DPRIMCAPS *tri = &h->dpcTriCaps;
    tri->dwTextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_ALPHA;
    tri->dwTextureAddressCaps |= D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_INDEPENDENTUV;
    tri->dwTextureFilterCaps |= D3DPTFILTERCAPS_NEAREST | D3DPTFILTERCAPS_MINFPOINT |
        D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR |
        D3DPTFILTERCAPS_MIPNEAREST | D3DPTFILTERCAPS_LINEARMIPNEAREST |
        D3DPTFILTERCAPS_MIPLINEAR | D3DPTFILTERCAPS_LINEARMIPLINEAR;
    tri->dwAlphaCmpCaps = tri->dwZCmpCaps;
    tri->dwShadeCaps |= D3DPSHADECAPS_ALPHAFLATBLEND | D3DPSHADECAPS_ALPHAGOURAUDBLEND |
                        D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_FOGGOURAUD;
    tri->dwRasterCaps |= D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZBIAS;
    tri->dwDestBlendCaps = tri->dwSrcBlendCaps = D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_ZERO |
        D3DPBLENDCAPS_SRCCOLOR | D3DPBLENDCAPS_INVSRCCOLOR | D3DPBLENDCAPS_SRCALPHA |
        D3DPBLENDCAPS_INVSRCALPHA | D3DPBLENDCAPS_DESTCOLOR | D3DPBLENDCAPS_INVDESTCOLOR;
#endif
    b.dwSize = sizeof(b);
    b.ContextCreate = rs_new;
    b.ContextDestroy = rs_end;
    info->lpD3DGlobalDriverData = &g;
    info->lpD3DHALCallbacks = &b;
    info->dwFlags = DDHALINFO_GETDRIVERINFOSET;
    info->GetDriverInfo = rs_info;
#ifdef RS_XPDM_DDI8
    legacy8 = h;
    info->dwFlags |= DDHALINFO_GETDRIVERINFO2;
#endif
}
