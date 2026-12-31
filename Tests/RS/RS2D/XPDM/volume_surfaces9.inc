// DirectDraw owns both local and managed allocations. The image table
// only retains dimensions, offsets and pitches after CreateSurfaceEx.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned volume_depth9(PDD_SURFACE_LOCAL s)
{
    if ((cube_flags8(s) & (DDSCAPS2_VOLUME | DDSCAPS2_CUBEMAP)) != DDSCAPS2_VOLUME) return 0;
    return s->lpSurfMore->ddsCapsEx.dwVolumeDepth & 65535;
}

static BOOL volume_extent9(const Display *display, unsigned n)
{
    return rs8_volume_extent(n) && (display->volume_npot || rs8_dimension(n));
}

static BOOL reserve_volume9(Display *display, PDD_SURFACE_LOCAL s)
{
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    unsigned depth = volume_depth9(s), format = local_format(display,s);
    if (!display->volume || !volume_extent9(display,depth) || !volume_extent9(display,g->wWidth) ||
        !volume_extent9(display,g->wHeight) || !rs8_volume_format(format, display->volume_formats) || sample_type8(s) ||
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
    // A system DXT source can report width in bytes and height in
    // blocks. Its logical extents are checked in volume_layout9.
    if (!p->volume || !volume_extent9(p,h) || !volume_extent9(p,d) || (!p->volume_npot && !rs8_dimension(w)))
        return FALSE;
    unsigned layout = storage && p->volume_formats ? 1 | 8 | 16 : 1;
    im->width = w;
    im->height = h;
    im->format = pool == DDSCAPS_SYSTEMMEMORY ? 0 : local_format(p,s);
    im->levels = 0;
    for (;;) {
        DD_SURFACE_GLOBAL *g = s->lpGbl;
        if (im->levels >= RS8_LODS || !texture_level(p,s,im,g->wWidth,g->wHeight,pool)) return FALSE;
        layout &= volume_layout9(im, im->levels-1, g->wWidth, g->wHeight, g->lPitch);
        if (!layout) return FALSE;
        // NT5 may leave the system-memory slice pitch zero. DXT uses
        // one row per four texel rows, including a final partial block.
        if ((im->format && !rs8_volume_format(im->format, p->volume_formats)) ||
            (DWORD)g->lPitch > RS8_TEXTURE_PITCH) return FALSE;
        if ((g->lSlicePitch || pool == DDSCAPS_VIDEOMEMORY) &&
            g->lSlicePitch != (LONG)rs8_rows(im->format, g->wHeight)*g->lPitch)
            return FALSE;
        if (!s->lpAttachList || (layout == 1 && w == 1 && h == 1 && d == 1)) break;
        w = rs8_volume_dim(w,1);
        h = rs8_volume_dim(h,1);
        d = rs8_volume_dim(d,1);
        PDD_SURFACE_LOCAL sub = s->lpAttachList->lpAttached;
        if (!sub || !sub->lpGbl || volume_depth9(sub) != d ||
            !(cube_flags8(sub) & DDSCAPS2_MIPMAPSUBLEVEL)) return FALSE;
        s = sub;
    }
    if (storage) *storage = layout;
    return pool == DDSCAPS_SYSTEMMEMORY || rs8_volume_valid(im,depth,FB_SIZE,display_bytes(p));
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
