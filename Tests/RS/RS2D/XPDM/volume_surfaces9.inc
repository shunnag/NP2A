// DirectDraw owns both local and managed allocations. The image table
// only retains dimensions, offsets and pitches after CreateSurfaceEx.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned volume_depth9(PDD_SURFACE_LOCAL s)
{
    if ((cube_flags8(s) & (DDSCAPS2_VOLUME | DDSCAPS2_CUBEMAP)) != DDSCAPS2_VOLUME) return 0;
    return s->lpSurfMore->ddsCapsEx.dwVolumeDepth & 65535;
}

// NT5's default FOURCC rectangle lock ignores Left (including L16)
// and treats Top as a row of pixels even on a block-compressed volume.
// Leave ordinary RGB and all system-memory mappings to DirectDraw.
static DWORD lock_volume9(PDD_LOCKDATA d)
{
    Display *p = d->lpDD->dhpdev;
    PDD_SURFACE_LOCAL s = d->lpDDSurface;
    DWORD fmt = local_format(p,s);
    if (!p->volume_formats || !rs8_volume_format(fmt,1) || !(s->dwFlags & DDRAWISURF_HASPIXELFORMAT) ||
        !(s->lpGbl->ddpfSurface.dwFlags & DDPF_FOURCC)) return DDHAL_DRIVER_NOTHANDLED;
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    RS8Image image = {.width=g->wWidth, .height=g->wHeight, .format=fmt, .levels=1,
                      .offset={g->fpVidMem}, .pitch={g->lPitch}};
    DWORD left = d->rArea.left, right = d->rArea.right;
    if (!(d->dwFlags & DDLOCK_HASVOLUMETEXTUREBOXRECT)) {
        // Windows 2000 passes XY alone and adds Front*SlicePitch itself.
        if ((left | right) >> 16) return DDHAL_DRIVER_NOTHANDLED;
        right |= 1u << 16;
    }
    DWORD offset = volume_lock_offset9(&image, volume_depth9(s), g->lSlicePitch,
                                       left, d->rArea.top, right, d->rArea.bottom);
    if (!offset || d->fpProcess < 0x10000 || d->fpProcess > 0x7fff0000u - VRAM) {
        d->ddRVal = DDERR_INVALIDPARAMS;
    } else {
        d->lpSurfData = (LPVOID)(d->fpProcess + offset);
        d->ddRVal = DD_OK;
    }
    return DDHAL_DRIVER_HANDLED;
}

static BOOL reserve_volume9(Display *display, PDD_SURFACE_LOCAL s)
{
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    unsigned depth = volume_depth9(s), format = local_format(display,s);
    if (!display->volume || !rs8_volume_extent(depth) || !rs8_volume_extent(g->wWidth) ||
        !rs8_volume_extent(g->wHeight) || !rs8_volume_format(format, display->volume_formats) || sample_type8(s) ||
        (s->ddsCaps.dwCaps & (DDSCAPS_3DDEVICE | DDSCAPS_FLIP | DDSCAPS_NONLOCALVIDMEM))) return FALSE;
    unsigned row = rs8_volume_row(format, g->wWidth);
    g->lPitch = rs8_block_bytes(format) ? row : (row + 15) & ~15u;
    unsigned slice = g->lPitch * rs8_rows(format, g->wHeight);
    g->dwReserved1 = 0;
    unsigned slices = depth;
    if (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_LIGHTWEIGHTMIPMAP) {
        RS8Image image = {.width=g->wWidth, .height=g->wHeight, .format=format};
        if (!rs8_append_level(&image, 0, g->lPitch)) return FALSE;
        DWORD bytes = volume_storage9(&image, depth);
        if (!bytes) return FALSE;
        slices = (bytes + slice - 1) / slice;
        g->dwReserved1 = bytes;
    }
    // dwBlockSizeY and lSlicePitch alias. A linear heap allocates X*Y
    // bytes. Keep Y equal to one whole slice even after DD allocates it.
    g->fpVidMem = DDHAL_PLEASEALLOC_BLOCKSIZE;
    g->dwBlockSizeX = slices;
    g->dwBlockSizeY = slice;
    return TRUE;
}

static BOOL record_volume9(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *im, DWORD pool,
                           unsigned *storage)
{
    unsigned depth = volume_depth9(s);
    unsigned w = s->lpGbl->wWidth, h = s->lpGbl->wHeight, d = depth;
    if (!p->volume || !rs8_volume_extent(h) || !rs8_volume_extent(d)) return FALSE;
    unsigned layout = storage && p->volume_formats ? 1 | 8 | 16 : 1;
    im->width = w;
    im->height = h;
    im->format = pool == DDSCAPS_SYSTEMMEMORY ? 0 : local_format(p,s);
    im->levels = 0;
    for (;;) {
        DD_SURFACE_GLOBAL *g = s->lpGbl;
        if (im->levels >= RS8_LODS || !texture_level(p,s,im,g->wWidth,h,pool)) return FALSE;
        layout &= volume_layout9(im, im->levels-1, g->wWidth, h, g->lPitch);
        if (!layout) return FALSE;
        // NT5 may leave the system-memory slice pitch zero. DXT uses
        // one row per four texel rows, including a final partial block.
        if ((im->format && !rs8_volume_format(im->format, p->volume_formats)) ||
            (DWORD)g->lPitch > RS8_TEXTURE_PITCH) return FALSE;
        if ((g->lSlicePitch || pool == DDSCAPS_VIDEOMEMORY) &&
            g->lSlicePitch != (LONG)rs8_rows(im->format, h)*g->lPitch)
            return FALSE;
        if ((w == 1 && h == 1 && d == 1) || !s->lpAttachList) break;
        w = rs8_volume_dim(w,1);
        h = rs8_volume_dim(h,1);
        d = rs8_volume_dim(d,1);
        PDD_SURFACE_LOCAL sub = s->lpAttachList->lpAttached;
        if (!sub || !sub->lpGbl || volume_depth9(sub) != d ||
            !(cube_flags8(sub) & DDSCAPS2_MIPMAPSUBLEVEL)) return FALSE;
        s = sub;
    }
    if (storage) *storage = layout;
    return pool == DDSCAPS_SYSTEMMEMORY || rs8_volume_valid(im,depth,FB_SIZE,VRAM);
}

static BOOL register_volume9(Frame *f, Display *p, PDD_SURFACE_LOCAL s, RS8Image *im)
{
    if (!record_volume9(p, s, im, DDSCAPS_VIDEOMEMORY, NULL)) return FALSE;
    unsigned slot = im - f->images, depth = volume_depth9(s);
    if (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_LIGHTWEIGHTMIPMAP) {
        RS8Image expanded;
        vertex_copy8(&expanded, im, sizeof expanded);
        DWORD bytes = volume_storage9(&expanded, depth);
        if (!bytes || s->lpGbl->dwReserved1 != bytes) return FALSE;
        f->mip_bytes[slot] = bytes;
    }
    f->volume_depth[slot] = (BYTE)depth;
    ++f->volume_count;
    return TRUE;
}
