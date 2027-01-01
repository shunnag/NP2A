/* Render into physical TMU ranges, reuse their auxiliary plane, then
 * sample both texture targets on the main display. Glide 3 only.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "buffer3.h"

typedef void (WINAPI *TextureBufferExt3)(unsigned, unsigned, int, int, int, unsigned, unsigned);
typedef void (WINAPI *AuxBufferExt3)(unsigned);

static DWORD buffer_color3(unsigned n, BOOL wide)
{
    static const WORD shades[] = {0x256c, 0x3634, 0x6779, 0xb7db, 0xff56, 0xfd0b, 0xe24a, 0x91af};
    WORD v = shades[n & 7];
    if (!wide) return v;
    unsigned r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    return 0xff000000u | ((r*8 + r/4) << 16) | ((g*4 + g/16) << 8) | (b*8 + b/4);
}

static void buffer_rect3(unsigned x, unsigned y, unsigned w, unsigned h, DWORD color,
                         unsigned depth, unsigned s, unsigned t)
{
    static Vertex2 p[4];
    for (unsigned i = 0; i < 4; ++i) {
        p[i].x = (float)(x + (i & 1) * w);
        p[i].y = (float)(y + (i >> 1) * h);
        p[i].r = (float)((color >> 16) & 255);
        p[i].g = (float)((color >> 8) & 255);
        p[i].b = (float)(color & 255);
        p[i].a = (float)(color >> 24);
        p[i].oow = 1.f;
        p[i].ooz = (float)depth;
        p[i].uv[0] = (Projected){(float)(4*s+2), (float)(4*t+2), 1.f};
    }
    draw3(p, 0, color);
}

static DWORD buffer_read3(const void *p, BOOL wide)
{
    DWORD value = 0;
    if (wide) __builtin_memcpy(&value, p, 4);
    else __builtin_memcpy(&value, p, 2);
    return value;
}

static BOOL buffer_expect3(unsigned page, unsigned x, unsigned y, BOOL wide, DWORD expected)
{
    failed_x = x; failed_y = y; wanted = expected; actual = 0;
    if (!grLfbReadRegion(page, x, y, 1, 1, 4, &actual) || actual != wanted) return FALSE;
    if (!wide && (actual >> 16)) return FALSE;
    ++samples;
    return TRUE;
}

static unsigned buffer_index3(unsigned i, unsigned x, unsigned y)
{
    return x/16 + 2*(y/16) + 4*i;
}

static BOOL buffer_map3(BOOL wide, unsigned i, unsigned patched, BOOL depth)
{
    static DWORD rows[64][65];
    unsigned bytes = wide ? 4 : 2;
    for (unsigned y = 0; y < 64; ++y) rows[y][bytes*16] = 0x13d5ff09;
    if (!grLfbReadRegion(depth ? TEXTURE_AUX3 : TEXTURE_BUFFER3,
                         0, 0, 64, 64, sizeof rows[0], rows)) return FALSE;
    for (unsigned y = 0; y < 64; ++y) {
        if (rows[y][bytes*16] != 0x13d5ff09) return FALSE;
        for (unsigned x = 0; x < 64; ++x) {
            unsigned k = buffer_index3(i, x, y);
            if (patched && ((i && x < 5 && y < 3) || (!i && y == 62))) k = 5;
            if (patched == 2 && y == 61) k = 2;
            wanted = depth ? (wide ? 0xa53210abu : 0x3210) : buffer_color3(k, wide);
            actual = buffer_read3((BYTE *)rows[y] + x * bytes, wide);
            if (actual != wanted) {
                failed_x = x; failed_y = y;
                return FALSE;
            }
            ++samples;
        }
    }
    return TRUE;
}

static BOOL buffer_display3(BOOL wide)
{
    unsigned height = width * 3 / 4;
    static DWORD rows[32][1025];
    unsigned b = wide ? 4 : 2;
    for (unsigned top = 0; top < height; top += 32) {
        unsigned n = height - top < 32 ? height - top : 32;
        for (unsigned i = 0; i < n; ++i) rows[i][width*b/4] = 0xe4f41123;
        if (!grLfbReadRegion(FRONT, 0, top, width, n, sizeof rows[0], rows)) return FALSE;
        for (unsigned i = 0; i < n; ++i) {
            unsigned y = top + i;
            if (rows[i][width*b/4] != 0xe4f41123) return FALSE;
            for (unsigned x = 0; x < width; ++x) {
                wanted = buffer_color3(x/(width/8) + 2*(y/(width/4)), wide);
                actual = buffer_read3((BYTE *)rows[i] + b*x, wide);
                if (actual != wanted) {
                    failed_x = x; failed_y = y;
                    return FALSE;
                }
                ++samples;
            }
        }
    }
    return TRUE;
}

// The fourth strip is visible on the display, while the third is
// checked only through the LFB. Verify both orientations including
// the row after the old 768-row limit and the last texel.
static unsigned tall_index3(unsigned col, unsigned row)
{
    return col + 2 * (row < 2 ? row : 5 - row);
}

static BOOL tall_lock3(BOOL wide, BOOL depth)
{
    unsigned bytes = wide ? 4 : 2;
    unsigned page = depth ? TEXTURE_AUX3 : TEXTURE_BUFFER3;
    Mapping2 view = {.size = sizeof view};
    if (!grLfbLock(READ_BUFFER, page, 0, !depth, FALSE, &view)) return FALSE;
    BOOL ok = view.pixels && view.stride >= 1024*bytes && view.stride <= 0x7fffffffu/1024;
    for (unsigned y = 0; ok && y < 1024; ++y) {
        const BYTE *row = (const BYTE *)view.pixels + (depth ? y : 1023-y)*view.stride;
        for (unsigned x = 0; x < 1024; ++x) {
            wanted = depth ? (wide ? 0xa53210abu : 0x3210) :
                     buffer_color3(tall_index3(x/128, y/256), wide);
            actual = buffer_read3(row + bytes*x, wide);
            if (wanted != actual) {
                failed_x = x; failed_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    return grLfbUnlock(READ_BUFFER, page) && ok;
}

static BOOL tall_texture3(BOOL wide, BOOL unified, TextureBufferExt3 image, TextureBufferExt3 aux,
                          AuxBufferExt3 pick, FillExt3 clear, FuncExt3 func)
{
    unsigned format = wide ? ARGB8888 : RGB565, z = wide ? 0x3210ab : 0x3210;
    unsigned start = MEM_BYTES - 1024*1024*(wide ? 4 : 2);
    Texture2 tex = {10, 10, 0, (int)format, NULL};
    image(0, start, 10, 10, 0, format, 3);
    aux(1, (unified ? MEM_BYTES : 0) + start, 10, 10, 0, format, 3);
    grRenderBuffer(TEXTURE_BUFFER3);
    pick(TEXTURE_AUX3);
    if (wide) clear(0, 0, 0x654321, 0xa5);
    else grBufferClear(0, 0, 0x6543);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 8; ++x)
        buffer_rect3(x*128, y*256, 128, 256, buffer_color3(tall_index3(x,y) + (x == 7 && y == 3), TRUE), z, 0, 0);
    // Force both copies to TMU memory. The last block can only
    // reach its final colour if depth and stencil survive the bind.
    grRenderBuffer(BACK);
    pick(AUX_BUFFER);
    step = "Tall display Z";
    if (!buffer_expect3(AUX_BUFFER, 31, 19, wide, wide ? 0x7c123456 : 0x2468)) return FALSE;
    grRenderBuffer(TEXTURE_BUFFER3);
    pick(TEXTURE_AUX3);
    grDepthMask(FALSE);
    grDepthBufferFunction(2);
    if (wide) func(2, 0xa5, 255);
    buffer_rect3(896, 768, 128, 256, buffer_color3(tall_index3(7,3), TRUE), z, 0, 0);
    step = "Tall texture LFB";
    if (!tall_lock3(wide, FALSE)) return FALSE;
    step = "Tall auxiliary LFB";
    if (!tall_lock3(wide, TRUE)) return FALSE;
    grRenderBuffer(BACK);
    pick(AUX_BUFFER);
    if (wide) grDisable(7);
    grDepthBufferMode(0);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexMipMapMode(0, 0, FALSE);
    grTexSource(0, start, 3, &tex);
    grColorCombine(3, 8, 0, 1, FALSE);
    // S and T span 256 even for 1024 texels. buffer_rect3 maps
    // each input to four units plus two, as for the 64x64 case.
    for (unsigned y = 0; y < 3; ++y) for (unsigned x = 0; x < 8; ++x)
        buffer_rect3(x*(width/8), y*(width/4), width/8, width/4, ~0u, 0,
                     x*8 + 4, y == 2 ? 56 : y*16 + 8);
    return TRUE;
}

static BOOL buffer_finish3(unsigned mode, BOOL wide, unsigned context)
{
    step = "Texture on display";
#ifdef RS_GLIDE_HOLD
    if (mode == 2 && wide) SetCursor(NULL);
#endif
    grBufferSwap(0);
    if (!buffer_display3(wide)) return FALSE;
    ++frames;
    if (mode == 2 && wide) hold_screen();
    if (!grSstWinClose(context)) return FALSE;
    return TRUE;
}

static unsigned tall_errors;
static void __cdecl tall_error3(const char *message, BOOL fatal)
{
    if (!message || !*message || fatal) tall_errors += 100;
    else ++tall_errors;
}

// The Mac scanout only shows RGB. Read the front page as 1555 to
// catch an incorrect alpha bit anywhere in a tile, including edges.
static BOOL sampled15(unsigned height)
{
    Mapping2 view = {.size = sizeof view};
    if (!grLfbLock(READ_BUFFER, FRONT, 0xff, 0, FALSE, &view)) return FALSE;
    BOOL ok = view.format == 2 && view.pixels && view.stride >= width*2;
    for (unsigned y = 0; y < height && ok; ++y) {
        const BYTE *row = (const BYTE *)view.pixels + y*view.stride;
        for (unsigned x = 0; x < width; ++x) {
            wanted = words15[x/(width/4)] | (y < height/2 ? 0 : 0x8000);
            actual = buffer_read3(row + 2*x, FALSE);
            if (actual != wanted) {
                failed_x = x; failed_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    return grLfbUnlock(READ_BUFFER, FRONT) && ok;
}

// Draw both A1 values into TMU memory, then sample that image on
// the display. A 565 copy would lose the alpha and shift red and green.
static BOOL texture15(HWND window, OpenExt3 open, TextureBufferExt3 image,
                      TextureBufferExt3 aux, AuxBufferExt3 pick)
{
    static const unsigned modes[] = {7, 8, 12}, widths[] = {640, 800, 1024};
    static WORD pixels[64][65];
    const unsigned base = 8192, zbase = base + 65536;
    for (unsigned mode = 0; mode < 3; ++mode) {
        width = widths[mode];
        unsigned height = 3*width/4;
        step = "1555 texture open";
        unsigned context = open(window, modes[mode], 0, 0, 0, 4, mode == 1 ? 3 : 2, 1);
        if (!context || !setup3(context)) return FALSE;
        grDitherMode(0);
        grColorMask(TRUE, FALSE);
        grDepthBufferMode(1);
        grDepthMask(TRUE);
        grDepthBufferFunction(7);
        grBufferClear(0xff00ff, 127, 0x2468);
        grColorCombine(1, 0, 0, 0, FALSE);
        grAlphaCombine(1, 0, 0, 0, FALSE);
        image(0, base, 6, 6, 0, ARGB1555, 3);
        aux(0, zbase, 6, 6, 0, ARGB1555, 3);
        grRenderBuffer(TEXTURE_BUFFER3);
        pick(TEXTURE_AUX3);
        grBufferClear(0, 255, 0x1357);
        for (unsigned i = 0; i < 8; ++i) {
            DWORD c = rgb15[i%4] | (i < 4 ? 0x7f000000u : 0x80000000u);
            buffer_rect3((i%4)*16, (i/4)*32, 16, 32, c, 0x3210 + i, 0, 0);
        }
        // Force a store to physical TMU bytes, not just a lock on the
        // working surface. The display's colour and depth are separate.
        grRenderBuffer(BACK);
        pick(AUX_BUFFER);
        step = "1555 retained display";
        if (!page_word3(BACK, 9, 5, 0x7c1f) || !page_word3(AUX_BUFFER, 9, 5, 0x2468)) return FALSE;
        grRenderBuffer(TEXTURE_BUFFER3);
        pick(TEXTURE_AUX3);
        for (unsigned z = 0; z <= 1; ++z) {
            step = z ? "1555 texture Z16" : "1555 texture colour";
            for (unsigned y = 0; y < 64; ++y) pixels[y][64] = 0xb794;
            if (!grLfbReadRegion(z ? TEXTURE_AUX3 : TEXTURE_BUFFER3, 0, 0, 64, 64,
                                 sizeof pixels[0], pixels)) return FALSE;
            for (unsigned y = 0; y < 64; ++y) {
                if (pixels[y][64] != 0xb794) return FALSE;
                for (unsigned x = 0; x < 64; ++x) {
                    unsigned i = 4*(y/32) + x/16;
                    wanted = z ? 0x3210+i : words15[i%4] | (i < 4 ? 0 : 0x8000);
                    actual = pixels[y][x];
                    if (actual != wanted) { failed_x = x; failed_y = y; return FALSE; }
                    ++samples;
                }
            }
        }
        grRenderBuffer(BACK);
        pick(AUX_BUFFER);
        grDepthMask(FALSE);
        grDepthBufferMode(0);
        Texture2 tex = {6, 6, 0, ARGB1555, NULL};
        grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
        grTexFilterMode(0, 0, 0);
        grTexMipMapMode(0, 0, FALSE);
        grTexSource(0, base, 3, &tex);
        grColorCombine(3, 8, 0, 1, FALSE);
        grAlphaCombine(3, 8, 0, 1, FALSE);
        step = "1555 texture sample";
        for (unsigned i = 0; i < 8; ++i)
            buffer_rect3((i%4)*width/4, (i/4)*height/2, width/4, height/2, ~0u, 0,
                         (i%4)*16+8, (i/4)*32+16);
        if (!present15(height)) return FALSE;
        step = "1555 front alpha";
        if (!sampled15(height)) return FALSE;
        if (mode == 2) hold_screen();
        if (!grSstWinClose(context)) return FALSE;
    }
    return TRUE;
}

// Check a texture-backed colour/depth pair while a window owns its
// own back buffer. The final swap must still be clipped to the window.
static BOOL window_texture3(HWND window, unsigned context, BOOL wide)
{
    typedef BOOL (WINAPI *Resize3)(HWND, DWORD, DWORD);
    TextureBufferExt3 image = (TextureBufferExt3)grGetProcAddress("grTextureBufferExt");
    TextureBufferExt3 aux = (TextureBufferExt3)grGetProcAddress("grTextureAuxBufferExt");
    AuxBufferExt3 pick = (AuxBufferExt3)grGetProcAddress("grAuxBufferExt");
    Resize3 resize = (Resize3)grGetProcAddress("grNP2AResizeWindow");
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    step = "Window texture extensions";
    if (!has_extension("TEXTUREBUFFER") || !image || !aux || !pick || !resize ||
        (wide && (!clear || !write)) || !grReset(0x29)) return FALSE;
    vertex_layout3();
    grDitherMode(0);
    grColorMask(TRUE, wide);
    grDepthBufferMode(1);
    grDepthMask(TRUE);
    grDepthBufferFunction(7);
    if (wide) {
        grEnable(7);
        write(255);
        clear(0xff00ff, 0x7e, 0x123456, 0x7c);
    } else grBufferClear(0xff00ff, 255, 0x2468);
    const unsigned base = 8192, fmt = wide ? ARGB8888 : RGB565;
    image(0, base, 6, 6, 0, fmt, 3);
    aux(0, base + 65536, 6, 6, 0, fmt, 3);
    grRenderBuffer(TEXTURE_BUFFER3);
    pick(TEXTURE_AUX3);
    step = "Window texture clear";
    if (wide) clear(0, 255, 0x654321, 0xa5);
    else grBufferClear(0, 255, 0x6543);
    if (!buffer_expect3(TEXTURE_AUX3, 31, 0, wide, wide ? 0xa5654321 : 0x6543)) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    for (unsigned y = 0; y < 64; y += 16) for (unsigned x = 0; x < 64; x += 16)
        buffer_rect3(x, y, 16, 16, buffer_color3(buffer_index3(0, x, y), TRUE),
                     wide ? 0x3210ab : 0x3210, 0, 0);
    step = "Window resize during texture draw";
    if (resize(window, 384, 224)) return FALSE;
    grRenderBuffer(BACK);
    pick(AUX_BUFFER);
    step = "Retained window buffers";
    if (!resize(window, 384, 224) ||
        !buffer_expect3(BACK, 383, 223, wide, wide ? 0x7eff00ff : 0xf81f) ||
        !buffer_expect3(AUX_BUFFER, 15, 15, wide, wide ? 0x7c123456 : 0x2468)) return FALSE;
    grRenderBuffer(TEXTURE_BUFFER3);
    pick(TEXTURE_AUX3);
    step = "Window texture colour";
    if (!buffer_map3(wide, 0, FALSE, FALSE)) return FALSE;
    step = "Window texture Z";
    if (!buffer_map3(wide, 0, FALSE, TRUE)) return FALSE;
    grRenderBuffer(BACK);
    pick(AUX_BUFFER);
    if (wide) grDisable(7);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    Texture2 tex = {6, 6, 0, (int)fmt, NULL};
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexMipMapMode(0, 0, FALSE);
    grTexSource(0, base, 3, &tex);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 4; ++x)
        buffer_rect3(64+x*64, 32+y*40, 64, 40, ~0u, 0, x*16+8, y*16+8);
    step = "Texture in window";
#ifdef RS_GLIDE_HOLD
    SetCursor(NULL);
#endif
    grBufferSwap(0);
    ++frames;
    static DWORD rows[224][385];
    if (!grLfbReadRegion(BACK, 0, 0, 384, 224, sizeof rows[0], rows)) return FALSE;
    for (unsigned y = 0; y < 224; ++y) for (unsigned x = 0; x < 384; ++x) {
        BOOL tile = x >= 64 && x < 320 && y >= 32 && y < 192;
        wanted = tile ? buffer_color3((x-64)/64 + 2*((y-32)/40), wide) :
                        wide ? 0x7eff00ff : 0xf81f;
        actual = buffer_read3((const BYTE *)rows[y] + x*(wide ? 4 : 2), wide);
        if (actual != wanted) {
            failed_x = x; failed_y = y;
            return FALSE;
        }
        ++samples;
    }
    hold_screen();
    return grSstWinClose(context);
}

static BOOL buffer_screens3(HWND window)
{
    static const unsigned modes[] = {7, 8, 12}, widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
    TextureBufferExt3 image = (TextureBufferExt3)grGetProcAddress("grTextureBufferExt");
    TextureBufferExt3 aux = (TextureBufferExt3)grGetProcAddress("grTextureAuxBufferExt");
    AuxBufferExt3 pick = (AuxBufferExt3)grGetProcAddress("grAuxBufferExt");
    if (!open || !clear || !func || !write || !op || !image || !aux || !pick) {
        missing_extension = "Glide 3 TEXTUREBUFFER";
        return FALSE;
    }
    if (buffer15_test) return texture15(window, open, image, aux, pick);
    for (unsigned mode = 0; mode < 3; ++mode) for (unsigned wide = 0; wide < 2; ++wide) {
        width = widths[mode];
        step = wide ? "ARGB context" : "565 context";
        unsigned context = open(window, modes[mode], 0, 0, 0, wide ? 5 : 3, mode == 1 ? 3 : 2, 1);
        if (!context || !setup3(context)) return FALSE;
        unsigned bytes = wide ? 4 : 2, unit = mode ? 1 : 0;
        unsigned base = mode ? MEM_BYTES + 8192 : 8192, format = wide ? ARGB8888 : RGB565;
        unsigned target = base + 128*128*bytes, other = base + 262144;
        unsigned zbase = base + 524288, z = wide ? 0x3210ab : 0x3210;
        unsigned height = width * 3 / 4;
        if (mode) grEnable(6);
        grDitherMode(0);
        grColorMask(TRUE, wide);
        grDepthBufferMode(1);
        grDepthMask(TRUE);
        grDepthBufferFunction(7);
        if (wide) {
            grEnable(7);
            func(7, 0, 255);
            op(0, 0, 0);
            write(255);
            clear(0, 255, 0x123456, 0x7c);
        } else grBufferClear(0, 255, 0x2468);
        if (tall_test) {
            if (!tall_texture3(wide, mode != 0, image, aux, pick, clear, func) ||
                !buffer_finish3(mode, wide, context)) return FALSE;
            continue;
        }
        // Materialize a cached white sample on TMU0 before the same
        // bytes are modified by the other unit in unified mode.
        static DWORD white[64*64];
        for (unsigned j = 0; j < 64*64; ++j) white[j] = 0xffffffffu;
        Texture2 tex = {6, 6, 0, (int)format, white};
        grTexDownloadMipMap(0, target, 3, &tex);
        grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
        grTexFilterMode(0, 0, 0);
        grTexMipMapMode(0, 0, FALSE);
        grTexSource(0, target, 3, &tex);
        grColorCombine(3, 8, 0, 1, FALSE);
        grAlphaCombine(1, 0, 0, 0, FALSE);
        step = "Cached colour";
        buffer_rect3(0, 0, 8, 8, ~0u, 0, 8, 8);
        if (!buffer_expect3(BACK, 2, 2, wide, wide ? ~0u : 65535)) return FALSE;
        grClipWindow(11, 13, 25, 27);
        grColorCombine(1, 0, 0, 0, FALSE);
        // The smaller level follows the whole 128x128 top level.
        image(unit, base, 6, 7, 0, format, 3);
        aux(unit, zbase, 6, 6, 0, format, 3);
        if (no_tall_test) {
            // Either the display driver or the Mac lacks tall targets.
            // Both calls must fail before replacing the valid 64x64 pair.
            unsigned start = MEM_BYTES - bytes*1024*1024;
            step = "Tall target fallback";
            tall_errors = 0;
            grErrorSetCallback(tall_error3);
            image(0, start, 10, 10, 0, format, 3);
            BOOL rejected = tall_errors == 1;
            aux(1, (mode ? MEM_BYTES : 0) + start, 10, 10, 0, format, 3);
            grErrorSetCallback(NULL);
            if (!rejected || tall_errors != 2) return FALSE;
        }
        grRenderBuffer(TEXTURE_BUFFER3);
        pick(TEXTURE_AUX3);
        if (wide) clear(0, 0, 0x654321, 0xa5);
        else grBufferClear(0, 0, 0x6543);
        step = "Texture clear";
        if (!buffer_expect3(TEXTURE_AUX3, 15, 15, wide, wide ? 0xa5654321 : 0x6543)) return FALSE;
        for (unsigned i = 0; i < 2; ++i) {
            if (i) {
                // Keep the auxiliary selection across a change of colour
                // buffer. Require the previously written depth and stencil.
                image(0, other, 6, 6, 0, format, 3);
                grDepthMask(FALSE);
                grDepthBufferFunction(2);
                if (wide) func(2, 0xa5, 255);
            }
            for (unsigned y = 0; y < 64; y += 16) for (unsigned x = 0; x < 64; x += 16)
                buffer_rect3(x, y, 16, 16, buffer_color3(buffer_index3(i, x, y), TRUE), z, 0, 0);
            step = i ? "Rebound colour" : "Texture colour";
            if (!buffer_map3(wide, i, FALSE, FALSE)) return FALSE;
            step = i ? "Rebound depth" : "Texture depth";
            if (!buffer_map3(wide, i, FALSE, TRUE)) return FALSE;
        }
        // An explicit BACK or FRONT access still names a display
        // page. Even a failed lock must restore the texture binding.
        step = "Named display pages";
        DWORD marker = buffer_color3(3, wide);
        unsigned x = width - 4, y = height - 6;
        if (!grLfbWriteRegion(BACK, x, y, wide ? 5 : 0, 1, 1, FALSE, 4, &marker) ||
            !buffer_expect3(BACK, x, y, wide, marker)) return FALSE;
        marker = buffer_color3(4, wide);
        if (!grLfbWriteRegion(FRONT, x, y, wide ? 5 : 0, 1, 1, FALSE, 4, &marker) ||
            !buffer_expect3(FRONT, x, y, wide, marker) ||
            !buffer_expect3(BACK, x, y, wide, buffer_color3(3, wide)) ||
            !buffer_expect3(AUX_BUFFER, 31, 19, wide, wide ? 0x7c123456 : 0x2468)) return FALSE;
        step = "Texture lock";
        Mapping2 view = {.size = sizeof view};
        if (grLfbLock(READ_BUFFER, BACK, 0, 2, FALSE, &view) ||
            !grLfbLock(READ_BUFFER, TEXTURE_BUFFER3, 0, 1, FALSE, &view) ||
            grLfbUnlock(READ_BUFFER, BACK)) return FALSE;
        wanted = buffer_color3(buffer_index3(1, 0, 63), wide);
        actual = buffer_read3(view.pixels, wide);
        if (!grLfbUnlock(READ_BUFFER, TEXTURE_BUFFER3) || actual != wanted) return FALSE;
        ++samples;
        static DWORD patch[64];
        for (unsigned j = 0; j < 64; ++j) {
            DWORD v = buffer_color3(5, wide);
            if (wide) patch[j] = v;
            else __builtin_memcpy((BYTE *)patch + j * 2, &v, 2);
        }
        step = "Texture region";
        if (!grLfbWriteRegion(TEXTURE_BUFFER3, 0, 0, wide ? 5 : 0, 5, 3, FALSE, 6*bytes, patch) ||
            !buffer_map3(wide, 1, TRUE, FALSE)) return FALSE;
        image(unit, base, 6, 7, 0, format, 3);
        step = "Original texture";
        if (!buffer_map3(wide, 0, FALSE, FALSE)) return FALSE;
        grTexDownloadMipMapLevelPartial(0, target, 6, 6, 0, format, 3, patch, 62, 62);
        step = "Overlap upload";
        if (!buffer_map3(wide, 0, TRUE, FALSE)) return FALSE;
        // Bottom-origin clip row 2 is top-origin row 61. The saved
        // display clip must survive returning under the other origin.
        step = "Texture origin";
        grSstOrigin(1);
        grClipWindow(0, 2, 64, 3);
        grBufferClear(buffer_color3(2, TRUE), 255, 0);
        if (!buffer_map3(wide, 0, 2, FALSE)) return FALSE;
        grRenderBuffer(BACK);
        pick(AUX_BUFFER);
        grSstOrigin(0);
        step = "Restored depth";
        if (!buffer_expect3(AUX_BUFFER, 31, 19, wide, wide ? 0x7c123456 : 0x2468)) return FALSE;
        grDepthBufferMode(0);
        if (wide) grDisable(7);
        grBufferClear(0xff00ff00, 255, 0);
        step = "Restored clip";
        if (!buffer_expect3(BACK, 11, 13, wide, wide ? 0xff00ff00u : 0x7e0) ||
            !buffer_expect3(BACK, 10, 13, wide, wide ? 0xff000000u : 0)) return FALSE;
        grClipWindow(0, 0, width, height);
        grColorCombine(3, 8, 0, 1, FALSE);
        for (unsigned i = 0; i < 2; ++i) {
            grTexSource(0, i ? other : target, 3, &tex);
            for (unsigned y = 0; y < 3; ++y) for (unsigned x = 0; x < 4; ++x)
                buffer_rect3((4*i+x)*(width/8), y*(width/4), width/8, width/4, ~0u, 0, 16*x+8, 16*y+8);
        }
        if (!buffer_finish3(mode, wide, context)) return FALSE;
    }
    return TRUE;
}
