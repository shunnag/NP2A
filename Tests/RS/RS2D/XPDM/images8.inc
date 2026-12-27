/* NT 5 local video memory only. The driver keeps offsets and formats,
 * never application pointers or surface objects across a callback.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifdef RS_XPDM_TL
enum { RS8_FORMATS = RS8_DXT5, RS8_DXT_FIRST = 0x31545844 }; /* 'DXT1' */
#else
enum { RS8_FORMATS = RS8_8888 };
#endif

static void pixel_format(DDPIXELFORMAT *p, unsigned f)
{
    zero_bytes(p, sizeof(*p));
    p->dwSize = sizeof(*p);
    p->dwFlags = DDPF_RGB;
    p->dwRGBBitCount = 8 * rs8_pixel_bytes(f);
#ifdef RS_XPDM_TL
    if (rs8_block_bytes(f)) {
        p->dwFlags = DDPF_FOURCC;
        p->dwFourCC = RS8_DXT_FIRST + ((f - RS8_DXT1) << 24);
        return;
    }
    if (f >= RS8_V8U8) {
        p->dwFlags = DDPF_BUMPDUDV | (f == RS8_V8U8 ? 0 : DDPF_BUMPLUMINANCE);
        p->dwBumpDuBitMask = f == RS8_L6V5U5 ? 31 : 255;
        p->dwBumpDvBitMask = f == RS8_L6V5U5 ? 0x03e0 : 0xff00;
        p->dwBumpLuminanceBitMask = f == RS8_L6V5U5 ? 0xfc00 : f == RS8_V8U8 ? 0 : 0xff0000;
        return;
    }
#endif
    p->dwBBitMask = f == RS8_4444 ? 15 : p->dwRGBBitCount == 32 ? 255 : 31;
    p->dwGBitMask = f == RS8_565 ? 0x7e0 : p->dwBBitMask * (p->dwBBitMask + 1);
    p->dwRBitMask = f == RS8_565 ? 0xf800 : p->dwGBitMask * (p->dwBBitMask + 1);
    if (f == RS8_1555 || f == RS8_4444 || f == RS8_8888) {
        p->dwFlags |= DDPF_ALPHAPIXELS;
        p->dwRGBAlphaBitMask = f == RS8_1555 ? 0x8000 : f == RS8_4444 ? 0xf000 : 0xff000000;
    }
}

static DWORD format8(const DDPIXELFORMAT *p)
{
    if (p->dwSize != sizeof(*p)) return 0;
#ifdef RS_XPDM_TL
#ifdef RS_XPDM_GPU
    // NT5 can describe a DX8 signed texture by masks or numeric FOURCC.
    if (p->dwFlags == DDPF_BUMPDUDV && p->dwRGBBitCount == 32) {
        if (p->dwRBitMask == 255 && p->dwGBitMask == 0xff00 &&
            p->dwBBitMask == 0xff0000 && p->dwRGBAlphaBitMask == 0xff000000) return RS8_Q8W8V8U8;
        if (p->dwRBitMask == 65535 && p->dwGBitMask == 0xffff0000 &&
            !p->dwBBitMask && !p->dwRGBAlphaBitMask) return RS8_V16U16;
    }
    if (p->dwFlags == DDPF_FOURCC && (p->dwFourCC == 63 || p->dwFourCC == 64))
        return p->dwFourCC == 63 ? RS8_Q8W8V8U8 : RS8_V16U16;
#endif
    if (p->dwFlags & DDPF_FOURCC) {
        unsigned code = p->dwFourCC - RS8_DXT_FIRST;
        if ((code & 0xffffffu) || (code >> 24) > 4 || (p->dwFlags & ~(DDPF_FOURCC | DDPF_ALPHAPREMULT)))
            return 0;
        return RS8_DXT1 + (code >> 24);
    }
#endif
    for (unsigned i = RS8_565; i <= RS8_FORMATS && i < RS8_DXT1; ++i) {
        DDPIXELFORMAT q;
        pixel_format(&q, i);
        if (p->dwFlags == q.dwFlags && p->dwRGBBitCount == q.dwRGBBitCount &&
            p->dwRBitMask == q.dwRBitMask && p->dwGBitMask == q.dwGBitMask &&
            p->dwBBitMask == q.dwBBitMask && p->dwRGBAlphaBitMask == q.dwRGBAlphaBitMask)
            return i;
    }
    return 0;
}

static DWORD local_format(const Display *p, PDD_SURFACE_LOCAL s)
{
    if (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) return format8(&s->lpGbl->ddpfSurface);
    return p->bpp == 16 ? RS8_565 : RS8_X8888;
}

// Only the TL driver requests the wide layout during device creation.
#ifdef RS_XPDM_GPU
enum { IMAGE_LIMIT = RS8_TEXTURE_MAX };
#elif defined(RS_XPDM_TL)
enum { IMAGE_LIMIT = 1024 };
#else
enum { IMAGE_LIMIT = 256 };
#endif
static BOOL image_extent(DWORD n)
{
#ifdef RS_XPDM_DDI9
    if (primary && primary->npot) return rs8_extent(n);
#endif
    return n <= IMAGE_LIMIT && rs8_dimension(n);
}

static BOOL is_image(const DDPIXELFORMAT *p, DWORD w, DWORD h)
{
    return image_extent(w) && image_extent(h) && format8(p);
}

static BOOL texture_surface(const Display *p, PDD_SURFACE_LOCAL s)
{
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    return p && image_extent(g->wWidth) && image_extent(g->wHeight) && local_format(p, s);
}

static BOOL texture_level(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD w, DWORD h,
                          DWORD pool)
{
    const DWORD mask = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER |
                       DDSCAPS_PRIMARYSURFACE | DDSCAPS_NONLOCALVIDMEM;
    if (!s || (s->ddsCaps.dwCaps & mask) != (DDSCAPS_TEXTURE | pool) || !s->lpGbl)
        return FALSE;
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    if (w != g->wWidth || h != g->wHeight || image->levels >= RS8_WIDE_LODS) return FALSE;
    if (pool == DDSCAPS_SYSTEMMEMORY) {
        if (g->fpVidMem < 0x10000 || g->fpVidMem >= 0x7fff0000u || g->lPitch <= 0) return FALSE;
        if (s->dwFlags & DDRAWISURF_HASPIXELFORMAT) {
            DWORD format = local_format(p, s);
            if (!format || (image->format && format != image->format)) return FALSE;
            image->format = format;
        }
        return rs8_append_level(image, g->fpVidMem, (DWORD)g->lPitch);
    }
    if (!texture_surface(p, s) || image->format != local_format(p, s)) return FALSE;
    // The final rs8_image_valid call checks every recorded level,
    // including the last complete block of the compressed 1x1 mip.
    // Uncompressed textures keep DirectDraw's DWORD alignment. They
    // may be taller than the desktop. rs8_image_valid checks the heap
    // interval and minimum pitch against their actual format below.
    if (!rs8_block_bytes(image->format) && ((g->fpVidMem | g->lPitch) & 3)) return FALSE;
    return rs8_append_level(image, g->fpVidMem, (DWORD)g->lPitch);
}

static BOOL record_chain(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD pool)
{
    image->width = s->lpGbl->wWidth;
    image->height = s->lpGbl->wHeight;
    image->format = pool == DDSCAPS_SYSTEMMEMORY ? 0 : local_format(p, s);
    image->levels = 0;
    unsigned w = image->width, h = image->height;
    if (!image_extent(w) || !image_extent(h) || !texture_level(p, s, image, w, h, pool)) return FALSE;
    while ((w > 1 || h > 1) && (s->ddsCaps.dwCaps & DDSCAPS_MIPMAP)) {
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
        PDD_ATTACHLIST a = s->lpAttachList;
        for (unsigned i = 0; a && i < RS8_WIDE_LODS; ++i) {
            if (texture_level(p, a->lpAttached, image, w, h, pool)) break;
            a = a->lpLink;
            if (i + 1 == RS8_WIDE_LODS) return FALSE;
        }
        if (!a) break;
        s = a->lpAttached;
    }
    return pool == DDSCAPS_SYSTEMMEMORY || rs8_image_valid(image, FB_SIZE, VRAM);
}

static BOOL record_image(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image)
{
    return record_chain(p, s, image, DDSCAPS_VIDEOMEMORY);
}
