// A single DirectDraw allocation per face covers its lockable top
// and the complete, private tail. No sublevel is exposed as a surface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL automatic9(PDD_SURFACE_LOCAL s)
{
    return s->lpSurfMore && (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_AUTOGENMIPMAP);
}

static BOOL lightweight_cube9(PDD_SURFACE_LOCAL s)
{
    return s->lpSurfMore && (s->lpSurfMore->ddsCapsEx.dwCaps2 & DDSCAPS2_CUBEMAP) &&
           (s->lpSurfMore->ddsCapsEx.dwCaps3 & DDSCAPS3_LIGHTWEIGHTMIPMAP);
}

static void reserve_tail9(DD_SURFACE_GLOBAL *g, DWORD format)
{
    RS8Image s = {.width=g->wWidth, .height=g->wHeight, .format=format};
    if (!rs8_append_level(&s, 0, g->dwBlockSizeX)) return;
    unsigned bytes = mip_storage9(&s);
    if (!bytes) return;
    g->dwReserved1 = bytes;
    g->dwBlockSizeY = (bytes + g->dwBlockSizeX - 1) / g->dwBlockSizeX;
}

static BOOL tail_chain9(PDD_SURFACE_LOCAL s, RS8Image *image)
{
    const DD_SURFACE_GLOBAL *g = s->lpGbl;
    if ((automatic9(s) && !rs8_auto_format(image->format) && !rs8_auto_16(image->format)) || !g->dwReserved1 || g->lPitch <= 0 ||
        g->fpVidMem < FB_SIZE || g->fpVidMem >= texture_end9() ||
        g->dwBlockSizeY > (texture_end9() - g->fpVidMem) / (DWORD)g->lPitch ||
        g->dwBlockSizeY * (DWORD)g->lPitch < g->dwReserved1) return FALSE;
    return mip_storage9(image) == g->dwReserved1;
}

static void register_auto9(Frame *f, PDD_SURFACE_LOCAL s, const RS8Image *image)
{
    BOOL writable = !(s->lpSurfMore->ddsCapsEx.dwCaps2 & DDSCAPS2_NOTUSERLOCKABLE);
    f->mip_filter[image - f->images] = 2 | AUTO_DIRTY9 | (writable ? AUTO_WRITE9 : 0);
    ++f->automatic;
}
