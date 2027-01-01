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

#ifdef RS_XPDM_DDI9
// NT5 can pass either the numeric D3DFORMAT or masks in a
// DDPIXELFORMAT. Do not treat 8-bit luminance as a palette index.
static const struct {
    DWORD id, flags, red, green, blue, alpha;
} channels8[] = {
    {50, DDPF_LUMINANCE, 255, 0, 0, 0},
    {28, DDPF_ALPHA, 0, 0, 0, 255},
    {52, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 15, 0, 0, 0xf0},
    {27, DDPF_RGB, 0xe0, 0x1c, 3, 0},
    {51, DDPF_LUMINANCE | DDPF_ALPHAPIXELS, 255, 0, 0, 0xff00},
    {29, DDPF_RGB | DDPF_ALPHAPIXELS, 0xe0, 0x1c, 3, 0xff00},
    {30, DDPF_RGB, 0xf00, 0xf0, 15, 0},
    {81, DDPF_LUMINANCE, 65535, 0, 0, 0},
    {32, DDPF_RGB | DDPF_ALPHAPIXELS, 255, 0xff00, 0xff0000, 0xff000000},
    {33, DDPF_RGB, 255, 0xff00, 0xff0000, 0},
    {31, DDPF_RGB | DDPF_ALPHAPIXELS, 0x3ff, 0xffc00, 0x3ff00000, 0xc0000000},
    {34, DDPF_RGB, 0xffff, 0xffff0000, 0, 0},
    {35, DDPF_RGB | DDPF_ALPHAPIXELS, 0x3ff00000, 0xffc00, 0x3ff, 0xc0000000},
    {36, DDPF_FOURCC, 0, 0, 0, 0}
};
static const DWORD signed9[] = {67, 110}; // A2W10V10U10 and Q16W16V16U16
enum { SIGNED9 = sizeof signed9 / sizeof signed9[0] };
_Static_assert(SIGNED9 == RS8_CXV8U8 - RS8_A2W10V10U10, "signed format order");
enum { CHANNELS8 = RS8_A2B10G10R10 - RS8_L8, WIDE_UNORM9 = RS8_CHANNEL_END - RS8_A2B10G10R10,
       FIRST_FLOAT9 = 111, FLOATS9 = RS8_FLOAT_END - RS8_R16F };
_Static_assert(CHANNELS8 + WIDE_UNORM9 == sizeof channels8 / sizeof channels8[0], "channel format order");

// Windows can resume a PDEV negotiated on a newer host. Recheck the
// live feature word when offering or recognizing one of the new formats.
static BOOL wide_unorm9(void)
{
    return primary && primary->wide_unorm && primary->registers &&
           nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_WIDE_UNORM);
}

static BOOL unorm_targets9(void)
{
    return wide_unorm9() && primary->unorm_targets && primary->fp_targets &&
           nd2_features3(primary->registers[ND2_GPU_FEATURES3 / 4], ND2_FLOAT_TARGETS) &&
           nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_UNORM_TARGETS);
}

// Only the independent colour attachment uses format 1. A 16-bit
// display continues to use the original primary and swap-chain path.
static BOOL offscreen565_9(void)
{
    return primary && primary->ddi9 && primary->bpp == 32 && primary->fp_targets && primary->registers &&
           nd2_features3(primary->registers[ND2_GPU_FEATURES3 / 4], ND2_FLOAT_TARGETS) &&
           nd2_features8(primary->registers[ND2_GPU_FEATURES8 / 4], ND2_OFFSCREEN_565);
}

static BOOL samples565_9(void)
{
    return offscreen565_9() && primary->multisample &&
           nd2_features9(primary->registers[ND2_GPU_FEATURES9 / 4], ND2_OFFSCREEN_565_MS);
}

static unsigned local_target_bytes9(unsigned format)
{
    if (format == RS8_565 && !offscreen565_9()) return 0;
    if (rs8_unorm_target(format) && !unorm_targets9()) return 0;
    return rs8_target_bytes(format);
}

static BOOL wide_snorm9(void)
{
    return primary && primary->wide_snorm && primary->registers &&
           nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_WIDE_SNORM);
}

enum { CXV8U8_9 = 117, A8P8_9 = 40, P8_9 = 41 };

static BOOL yuv_available9(void)
{
    return primary && primary->yuv_blit && primary->registers &&
           nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_YUV_BLIT);
}

enum { RGBG_9 = 0x47424752, GRGB_9 = 0x42475247 };
static BOOL srgb_channels9(void)
{
    return primary && primary->srgb_channels && primary->registers &&
           nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_SRGB_CHANNELS);
}

static BOOL packed_rgb9(void)
{
    return primary && primary->packed_rgb && primary->registers &&
           nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_PACKED_RGB);
}

static BOOL texture_422_9(void)
{
    return yuv_available9() &&
           nd2_features5(primary->registers[ND2_GPU_FEATURES5 / 4], ND2_TEXTURE_422);
}

static BOOL indexed_textures9(void)
{
    return primary && primary->indexed_textures && primary->registers &&
           nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_TEXTURE_PALETTE);
}

static BOOL cxv8u8_9(void)
{
    return primary && primary->cxv8u8 && primary->registers &&
           nd2_features4(primary->registers[ND2_GPU_FEATURES4 / 4], ND2_CXV8U8);
}
#else
#define local_target_bytes9 rs8_float_bytes
#endif

static DWORD format8(const DDPIXELFORMAT *p)
{
    if (p->dwSize != sizeof(*p)) return 0;
#ifdef RS_XPDM_DDI9
    if ((p->dwFlags & ~DDPF_YUV) == DDPF_FOURCC && nd2_rect_yuv(p->dwFourCC) && texture_422_9())
        return p->dwFourCC == ND2_RECT_YUY2 ? RS8_YUY2 : RS8_UYVY;
    if (p->dwFlags == DDPF_FOURCC && (p->dwFourCC == RGBG_9 || p->dwFourCC == GRGB_9) && packed_rgb9())
        return p->dwFourCC == RGBG_9 ? RS8_RGBG : RS8_GRGB;
    // D3DFMT_R16F through A32B32G32R32F have numeric FOURCCs only.
    if (primary && primary->float_textures && p->dwFlags == DDPF_FOURCC &&
        p->dwFourCC - FIRST_FLOAT9 < FLOATS9)
        return RS8_R16F + p->dwFourCC - FIRST_FLOAT9;
    if (primary && primary->channel_textures) {
        if (p->dwFlags == DDPF_FOURCC && (p->dwFourCC == P8_9 || p->dwFourCC == A8P8_9))
            return indexed_textures9() ? (p->dwFourCC == P8_9 ? RS8_P8 : RS8_A8P8) : 0;
        if ((p->dwFlags & DDPF_PALETTEINDEXED8) && indexed_textures9()) {
            DWORD flags = p->dwFlags & ~DDPF_RGB;
            if (flags == DDPF_PALETTEINDEXED8 && p->dwRGBBitCount == 8) return RS8_P8;
            if (flags == (DDPF_PALETTEINDEXED8 | DDPF_ALPHAPIXELS) && p->dwRGBBitCount == 16 &&
                p->dwRGBAlphaBitMask == 0xff00) return RS8_A8P8;
            return 0;
        }
        // RGB masks with the same layout describe unsigned channels.
        // Require a bump surface for the signed U, V and W fields.
        if (p->dwFlags == DDPF_FOURCC) {
            // The same two bytes with bump masks are ordinary V8U8.
            if (p->dwFourCC == CXV8U8_9) return cxv8u8_9() ? RS8_CXV8U8 : 0;
            for (unsigned i = 0; i < SIGNED9; ++i)
                if (p->dwFourCC == signed9[i]) return wide_snorm9() ? RS8_A2W10V10U10 + i : 0;
        } else if ((p->dwFlags & ~DDPF_ALPHAPIXELS) == DDPF_BUMPDUDV && p->dwRGBBitCount == 32 &&
                   p->dwRBitMask == 0x3ff && p->dwGBitMask == 0xffc00 &&
                   p->dwBBitMask == 0x3ff00000 && p->dwRGBAlphaBitMask == 0xc0000000)
            return wide_snorm9() ? RS8_A2W10V10U10 : 0;
        // With DDPF_ALPHA alone the depth is sufficient. The NT5
        // runtime can leave the alpha mask zero on an A8 surface.
        if (p->dwFlags == DDPF_ALPHA && p->dwAlphaBitDepth == 8 && !p->dwRGBAlphaBitMask)
            return RS8_A8;
        for (unsigned i = 0; i < CHANNELS8 + WIDE_UNORM9; ++i) {
            unsigned f = RS8_L8 + i;
            // A 64-bit pixel cannot be described by DWORD channel masks.
            if (p->dwFlags == DDPF_FOURCC) {
                if (p->dwFourCC != channels8[i].id) continue;
            } else if (p->dwFlags != channels8[i].flags || p->dwRGBBitCount != 8*rs8_channel_bytes(f) ||
                       p->dwRBitMask != channels8[i].red || p->dwGBitMask != channels8[i].green ||
                       p->dwBBitMask != channels8[i].blue || p->dwRGBAlphaBitMask != channels8[i].alpha)
                continue;
            return i < CHANNELS8 || wide_unorm9() ? f : 0;
        }
    }
#endif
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
enum { IMAGE_LIMIT = 2048 };
#elif defined(RS_XPDM_TL)
enum { IMAGE_LIMIT = 1024 };
#else
enum { IMAGE_LIMIT = 256 };
#endif
static unsigned image_limit8(void)
{
#ifdef RS_XPDM_GPU
    if (primary && primary->texture4k) return RS8_TEXTURE_MAX;
#endif
    return IMAGE_LIMIT;
}

static BOOL image_extent(DWORD n)
{
#ifdef RS_XPDM_DDI9
    if (primary && primary->npot) return n <= image_limit8() && rs8_extent(n);
#endif
    return n <= image_limit8() && rs8_dimension(n);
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

static BOOL texture_allocation8(PDD_SURFACE_LOCAL s, DWORD pool)
{
    const DWORD mask = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_SYSTEMMEMORY | DDSCAPS_ZBUFFER |
                       DDSCAPS_PRIMARYSURFACE | DDSCAPS_NONLOCALVIDMEM;
    if (!s || (s->ddsCaps.dwCaps & mask) != (DDSCAPS_TEXTURE | pool) || !s->lpGbl)
        return FALSE;
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    return pool != DDSCAPS_SYSTEMMEMORY || (g->fpVidMem >= 0x10000 && g->fpVidMem < 0x7fff0000u && g->lPitch > 0);
}

static BOOL texture_level(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD w, DWORD h,
                          DWORD pool)
{
    if (!texture_allocation8(s, pool)) return FALSE;
    DD_SURFACE_GLOBAL *g = s->lpGbl;
    if (w != g->wWidth || h != g->wHeight || image->levels >= RS8_WIDE_LODS) return FALSE;
    if (pool == DDSCAPS_SYSTEMMEMORY) {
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

static BOOL record_chain(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD pool,
                         DWORD *handles)
{
    image->width = s->lpGbl->wWidth;
    image->height = s->lpGbl->wHeight;
    image->format = pool == DDSCAPS_SYSTEMMEMORY ? 0 : local_format(p, s);
    image->levels = 0;
    unsigned w = image->width, h = image->height;
    if (!image_extent(w) || !image_extent(h) || !texture_level(p, s, image, w, h, pool)) return FALSE;
    // Copy handles from the exact links that passed texture_level.
    // DirectDraw owns the list and can detach it before destruction.
    if (handles) handles[0] = s->lpSurfMore ? s->lpSurfMore->dwSurfaceHandle : 0;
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
        if (handles) handles[image->levels-1] = s->lpSurfMore ? s->lpSurfMore->dwSurfaceHandle : 0;
    }
    return pool == DDSCAPS_SYSTEMMEMORY || rs8_image_valid(image, FB_SIZE, display_bytes(p));
}

static BOOL record_image(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD *handles)
{
    if (!record_chain(p, s, image, DDSCAPS_VIDEOMEMORY, handles)) return FALSE;
#ifdef RS_XPDM_DDI9
    if (rs8_index_bytes(image->format)) {
        const DD_SURFACE_GLOBAL *g = s->lpGbl;
        // DirectDraw replaces dwBlockSizeX with lpVidMemHeap when it
        // allocates the block. Use the saved row count and actual pitch.
        if (!p->bits || g->lPitch <= 0 ||
            g->dwBlockSizeY > (display_bytes(p) - g->fpVidMem) / (DWORD)g->lPitch ||
            g->dwBlockSizeY * (DWORD)g->lPitch < rs8_level_bytes(image, 0)) return FALSE;
        DWORD *table = (DWORD *)((BYTE *)p->bits + g->fpVidMem + g->lPitch * g->wHeight);
        for (unsigned i = 0; i < 256; ++i) table[i] = 0xffffffff;
    }
#endif
    return TRUE;
}
