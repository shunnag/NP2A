/* Packed DirectDraw surfaces and feature checks.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
static BOOL packed_yuv9(const DDPIXELFORMAT *format)
{
    return format->dwSize == sizeof *format && (format->dwFlags & ~DDPF_YUV) == DDPF_FOURCC &&
           nd2_rect_yuv(format->dwFourCC);
}

static BOOL local_yuv9(PDD_SURFACE_LOCAL s)
{
    return (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) && packed_yuv9(&s->lpGbl->ddpfSurface);
}

static BOOL can_flip(const Display *p);
static BOOL overlay_available9(const Display *p)
{
    return can_flip(p) && p->ddi9 && yuv_available9() &&
           nd2_features9(p->registers[ND2_GPU_FEATURES9 / 4], ND2_DD_OVERLAY);
}

static BOOL packed_surface9(DWORD caps, DWORD width, DWORD height)
{
    if (!yuv_available9() || !width || (width & 1) || width > XRES || !height || height > YRES ||
        (caps & (DDSCAPS_3DDEVICE | DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER |
                 DDSCAPS_PRIMARYSURFACE | DDSCAPS_NONLOCALVIDMEM))) return FALSE;
    if (caps & DDSCAPS_OVERLAY)
        return !(caps & (DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY | DDSCAPS_MIPMAP)) &&
               overlay_available9(primary);
    return (caps & DDSCAPS_OFFSCREENPLAIN) && !(caps & DDSCAPS_FLIP);
}
