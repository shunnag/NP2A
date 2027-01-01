/* Independent Win32 consumer of the DLL's decorated exports. The checks
 * run on the lockable HAL surface, not on a shadow of the expected image.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include "layout.h"

int _fltused;
#define API(result, name, ...) __declspec(dllimport) result WINAPI name(__VA_ARGS__)
API(void, grGlideInit, void);
API(void, grGlideShutdown, void);
API(void, grSstSelect, int);
API(unsigned, grSstWinOpen, HWND, unsigned, unsigned, unsigned, unsigned, int, int);
API(void, grGlideGetState, void *);
API(void, grGlideSetState, const void *);
API(void, grSplash, float, float, float, float, DWORD);
#ifndef RS_GLIDE3
API(void, grGlideShamelessPlug, BOOL);
API(void, grDrawPlanarPolygon, int, const int *, const Vertex2 *);
API(void, grDrawPlanarPolygonVertexList, int, const Vertex2 *);
API(void, guDrawPolygonVertexListWithClip, int, const Vertex2 *);
API(void, guDrawTriangleWithClip, const Vertex2 *, const Vertex2 *, const Vertex2 *);
static BOOL legacy_test;
API(BOOL, grSstQueryHardware, Board2 *);
#include "check-fpu.inc"
API(void, grSstWinClose, void);
API(void, grTexDownloadTable, unsigned, unsigned, const void *);
API(void, grTexDownloadTablePartial, unsigned, unsigned, const void *, int, int);
API(BOOL, grLfbWriteRegion, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, int, const void *);
API(int, guEncodeRLE16, void *, const void *, unsigned, unsigned);
#endif
API(void, grSstOrigin, unsigned);
API(void, grClipWindow, unsigned, unsigned, unsigned, unsigned);
API(void, grBufferSwap, int);
API(void, grCheckForRoom, int);
API(void, grRenderBuffer, unsigned);
API(void, grBufferClear, DWORD, BYTE, unsigned);
API(void, grDepthBufferMode, unsigned);
API(void, grDepthBufferFunction, unsigned);
API(void, grDepthMask, BOOL);
API(void, grColorMask, BOOL, BOOL);
#ifdef RS_GLIDE3
API(void, grDepthBiasLevel, int);
#else
API(void, grDepthBiasLevel, short);
#endif
API(void, grDrawTriangle, const void *, const void *, const void *);
API(void, grColorCombine, unsigned, unsigned, unsigned, unsigned, BOOL);
API(void, grAlphaCombine, unsigned, unsigned, unsigned, unsigned, BOOL);
API(void, grConstantColorValue, DWORD);
API(void, grAlphaBlendFunction, unsigned, unsigned, unsigned, unsigned);
API(void, grAlphaTestFunction, unsigned);
API(void, grAlphaControlsITRGBLighting, BOOL);
API(void, grAlphaTestReferenceValue, BYTE);
API(void, grChromakeyMode, unsigned);
API(void, grChromakeyValue, DWORD);
API(void, grTexCombine, unsigned, unsigned, unsigned, unsigned, unsigned, BOOL, BOOL);
API(void, grFogMode, unsigned);
API(void, grFogColorValue, DWORD);
API(void, grFogTable, const BYTE *);
API(float, guFogTableIndexToW, int);
API(void, guFogGenerateLinear, BYTE *, float, float);
API(void, guFogGenerateExp, BYTE *, float);
API(void, guFogGenerateExp2, BYTE *, float);
API(void, grTexSource, unsigned, unsigned, unsigned, const Texture2 *);
API(unsigned, grTexMaxAddress, unsigned);
API(void, grTexDownloadMipMap, unsigned, unsigned, unsigned, const Texture2 *);
API(void, grTexDownloadMipMapLevelPartial, unsigned, unsigned, int, int, int, int,
    unsigned, const void *, int, int);
API(void, grTexFilterMode, unsigned, unsigned, unsigned);
API(void, grTexMipMapMode, unsigned, unsigned, BOOL);
API(void, grTexLodBiasValue, unsigned, float);
API(void, grTexClampMode, unsigned, unsigned, unsigned);
API(unsigned, grTexTextureMemRequired, unsigned, const Texture2 *);
API(BOOL, grLfbLock, unsigned, unsigned, unsigned, unsigned, BOOL, Mapping2 *);
API(BOOL, grLfbUnlock, unsigned, unsigned);
API(void, grLfbConstantAlpha, BYTE);
API(void, grLfbConstantDepth, unsigned);
API(void, grLfbWriteColorFormat, unsigned);
API(void, grLfbWriteColorSwizzle, BOOL, BOOL);
API(BOOL, grLfbReadRegion, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *);

enum { SIDE = 32, W = SIDE * 8, H = SIDE * 9, LEFT = 16, TOP = 24 };
static BOOL key_test, pair_test, depth_test, gamma_test, lod_test, scanout_test, front_test;
static BOOL lfb_test, aux_test, pipe_test, triple_test, ncc_test, palette_test, pointcast_test;
static BOOL combine_test, detail_test, multibase_test, fog_test, range_test, uma_test;
#ifdef RS_GLIDE3
static BOOL window_test, window_buffer_test, no_window_buffer;
static BOOL window_pipe_test, no_window_pipe, window_desktop16;
static BOOL blend16_test, argb1555_test, ss8_test, ss4_test, ss_test, ss_a1_test, ss_a8_test;
static BOOL big_test, fxt1_test, no_combine_test, rgba_test, pixel_test, prefog_test, aux32_test, pipe32_test;
static BOOL texchroma_test, dxt_test, video_test, history_test, no_history32, mirror_test;
static BOOL stats32_test, no_stats32, stipple32_test, no_stipple32;
static BOOL raw32_test, no_raw32, rawz32_test, no_rawz32;
static BOOL buffer_test, buffer15_test, no_buffer_test, tall_test, no_tall_test;
#endif
static WORD pixels[H][W + 1], column[SIDE][SIDE + 1];
static DWORD palette[256];
static unsigned samples, width, failed_x, failed_y, wanted, actual;
static unsigned frames;
static const char *step;
static unsigned state_bytes = 312;
static BYTE saved[512];
#ifdef RS_GLIDE3
#include "check3.inc"
#define TITLE "RS Glide 3"
enum { LOD_1 = 0, LOD_2 = 1, LOD_8 = 3, SQUARE = 0, FOG_ALPHA = 4 };
#else
#define TITLE "RS Glide 2"
enum { LOD_1 = 8, LOD_2 = 7, LOD_8 = 5, SQUARE = 3, FOG_ALPHA = 1 };
#endif

// Each group has eight 32x32 tiles. Two triangles per tile share a
// diagonal. Checking the diagonal also catches cracks and double blends.
static void draw(unsigned at, DWORD rgba, float z, float q, float u, float v, BOOL flip)
{
    Vertex2 p[4];
    for (unsigned i = 0; i < 4; ++i) {
        unsigned x = LEFT + SIDE * ((at % 8) + (i & 1));
        unsigned y = TOP + SIDE * ((at / 8) + (i >> 1));
        p[i].x = (float)x;
        p[i].y = (float)(flip ? width * 3 / 4 - y : y);
        p[i].r = (float)((rgba >> 16) & 255);
        p[i].g = (float)((rgba >> 8) & 255);
        p[i].b = (float)(rgba & 255);
        p[i].a = (float)(rgba >> 24);
        p[i].ooz = z;
        p[i].oow = q;
        if (depth_test && at == 43 && rgba == 0xff00ff00) p[i].oow = i & 1 ? 1.f : .125f;
        if (depth_test && at == 45 && rgba == 0xffff0000) p[i].ooz += i & 1 ? 32.f : 0.f;
        p[i].uv[0] = (Projected){u * q, v * q, 0};
        if (at == 8) {
            // Clip halfway across a perspective-mapped quad. The
            // left edge's small negative S/W keeps U below 1/2
            // at every pixel centre. Losing it selects green.
            if (!(i & 1)) p[i].x -= SIDE;
            p[i].oow = (i & 1) ? 1.f : 0x1p-26f;
            float s = (i & 1) ? 128.f : -61440.f * 256.f;
            p[i].uv[0] = (Projected){s * p[i].oow, v * p[i].oow, 0};
        }
#ifdef RS_GLIDE3
        if (big_test && at >= 44) p[i].uv[0].s = (i & 1) ? u : 0;
#endif
        if ((lod_test || detail_test || multibase_test || combine_test) && at >= 40) {
            p[i].uv[0].s = (i & 1) ? u : 0;
            p[i].uv[1] = (Projected){p[i].uv[0].s, 0, 1};
        }
        else if (at >= 48 || ((pointcast_test || uma_test) && at >= 40) || ((ncc_test || palette_test || range_test) && at == 47))
            p[i].uv[1] = (Projected){48.f, 16.f, .25f};
        if (at == 71) p[i].uv[1] = (Projected){112.f, 80.f, .25f};
        if (at == 43 && rgba == 0xffff00ff) {
            // 0 <= green < 0.5 in the first quarter of the tile.
            p[i].g = i & 1 ? 2.f : 0.f;
            p[i].oow = i & 1 ? 1.f : .125f;
        }
    }
#ifdef RS_GLIDE3
    draw3(p, at, rgba);
#else
    if (legacy_test && at >= 68) {
        static const int fan[] = {0,1,3,2};
        if (at == 68) grDrawPlanarPolygon(4, fan, p);
        else {
            Vertex2 v[] = {p[0], p[1], p[3], p[2]};
            if (at == 69) grDrawPlanarPolygonVertexList(4, v);
            else guDrawPolygonVertexListWithClip(4, v);
        }
        return;
    }
    grDrawTriangle(p, p+1, p+2);
    grDrawTriangle(p+2, p+1, p+3);
#endif
}

static void tile(unsigned i, DWORD color)
{
    draw(i, color, 0, 1, 64, 64, FALSE);
}

// Test the comparator and then the value actually written, by switching
// to an unbiased EQUAL draw. All eight tiles share the initial 65535.
static void depth_tiles(void)
{
    const DWORD red = 0xffff0000, green = 0xff00ff00, blue = 0xff0000ff;
    grDepthBufferMode(1);
    grDepthBufferFunction(7);
    draw(40, red, 1000, 1, 0, 0, FALSE);
    draw(41, red, 4096, 1, 0, 0, FALSE);
    draw(43, red, 4096, 1, 0, 0, FALSE);
    draw(45, blue, 1016, 1, 0, 0, FALSE);
    draw(46, green, 32768, 1, 0, 0, FALSE);
    grDepthBufferFunction(2);
    grDepthBiasLevel(-9);
    draw(40, green, 1009, 1, 0, 0, FALSE);
    grDepthBufferMode(3);
    grDepthBufferFunction(1);
    grDepthBiasLevel(10);
    draw(41, blue, 10000, 1, 0, 0, FALSE);
    grDepthBiasLevel(-1);
    draw(46, red, 50, 1, 0, 0, FALSE); // 65535 is not less than 32768
    grDepthBufferMode(4);
    grDepthBufferFunction(2);
    draw(42, red, 0, .25f, 0, 0, FALSE);
    grDepthBufferMode(1);
    grDepthBiasLevel(0);
    draw(41, green, 10000, 1, 0, 0, FALSE);
    grDepthBufferMode(2);
    draw(42, blue, 0, .25f, 0, 0, FALSE);
    grDepthBufferFunction(1);
    draw(43, green, 0, 1, 0, 0, FALSE); // 1/W > 0.5 from column 14
    grDepthBiasLevel(-4097);
    draw(44, green, 0, .5f, 0, 0, FALSE);
    grDepthBiasLevel(0);
    draw(44, red, 0, 1, 0, 0, FALSE); // zero cannot beat saturated zero
    grDepthBufferMode(1);
    draw(45, red, 1000, 1, 0, 0, FALSE);
    grDepthBufferFunction(2);
    grDepthBiasLevel(32767);
    draw(47, blue, 50000, 1, 0, 0, FALSE);
    grDepthBiasLevel(0);
    grDepthBufferFunction(1);
}

static void chroma(void)
{
    for (unsigned i = 40; i < 48; ++i) tile(i, 0xff0000ff);
    grChromakeyMode(1);
    grChromakeyValue(0xaaff00ff);
    grConstantColorValue(0x00ff00ff);
    grColorCombine(1, 0, 0, 2, FALSE);
    tile(40, 0xffffff00); // matching constant, ignore alpha
    grConstantColorValue(0x00fe00ff);
    tile(41, 0xff00ff00); // difference of one in red
    grConstantColorValue(0xffffff00);
    grColorCombine(1, 0, 1, 0, FALSE);
    tile(42, 0xffff00ff); // matching iterated colour
    grColorCombine(3, 4, 1, 0, FALSE);
    tile(43, 0xffff00ff); // vertex colour ramp, texture alpha
    grColorCombine(3, 1, 0, 1, FALSE);
    tile(44, 0xff00ff00); // magenta texel, black after combination
    grChromakeyValue(0xffff01ff);
    tile(45, 0xffff0000); // difference of one in green
    grChromakeyValue(0xffff00ff);
    grColorCombine(1, 0, 0, 1, FALSE);
    grDepthMask(TRUE);
    grDepthBufferMode(1);
    draw(46, 0xffff0000, 50, 1, 64, 64, FALSE);
    grChromakeyMode(0);
    draw(46, 0xffffff00, 2000, 1, 64, 64, FALSE); // discarded pixels must leave Z intact
    grDepthBufferMode(0);
    grDepthMask(FALSE);
    grChromakeyMode(1);
    grChromakeyValue(0xff00ff00);
    grTexCombine(0, 1, 0, 1, 0, TRUE, FALSE);
    grColorCombine(3, 8, 0, 1, FALSE);
    tile(47, 0xffffffff); // inverted magenta texel
    grChromakeyMode(0);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
}

static BOOL pair(void)
{
    if (grTexMaxAddress(1) != MEM_BYTES - 8 || grTexMaxAddress(2)) return FALSE;
#ifdef RS_GLIDE3
    int units;
    if (grGet(0x13, 4, &units) != 4 || units != 2) return FALSE;
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
#else
    Board2 hw;
    if (!grSstQueryHardware(&hw) || hw.units != 2 || hw.texture[1].mb != 4) return FALSE;
    grHints(0, 8 | 16);
#endif
    // Both images start at address 0. The first sample is at (1/4,1/4)
    // and only the second has q=1/4, moving it to the upper right.
    WORD a[4] = {0xffe0, 0xffff, 0xffff, 0xffff};
    WORD b[4] = {0xffff, 0x83ff, 0xffff, 0xffff};
    Texture2 map = {LOD_2, LOD_2, SQUARE, ARGB1555, a};
    grTexFilterMode(0, 0, 0);
    grTexFilterMode(1, 0, 0);
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    map.pixels = b;
    grTexDownloadMipMap(1, 0, 3, &map);
    grTexSource(1, 0, 3, &map);
    grColorCombine(3, 8, 0, 1, FALSE);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 1, 3, 1, FALSE, FALSE);
    tile(48, 0xffffffff); // yellow * cyan
    grChromakeyValue(0x00ff00);
    grChromakeyMode(1);
    tile(49, 0xffffffff);
    grChromakeyMode(0);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    tile(50, 0xffffffff); // pass the upstream sample through
    saved[state_bytes] = 0x4a;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x4a) return FALSE;
    grTexSource(1, 1024, 3, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    tile(51, 0xffffffff);
    grGlideSetState(saved);
    tile(52, 0xffffffff);
    b[1] = 0xfc1f;
    grTexDownloadMipMapLevelPartial(1, 0, LOD_2, LOD_2, SQUARE, ARGB1555, 3, b, 0, 0);
    tile(53, 0xffffffff);
    grTexCombine(0, 4, 8, 1, 0, FALSE, FALSE);
    grClipWindow(0, 0, LEFT + 6*SIDE + SIDE/2, width*3/4);
    tile(54, 0xffffffff); // add, then clip halfway across
    grClipWindow(0, 0, width, width*3/4);
    grTexCombine(1, 1, 0, 1, 0, TRUE, FALSE);
    grTexCombine(0, 3, 1, 3, 1, FALSE, FALSE);
    grAlphaTestFunction(4);
    grAlphaCombine(3, 8, 1, 1, FALSE);
    tile(55, 0xffffffff);
    // Upstream magenta yields green with alpha one. At unit 0
    // scale that difference from yellow and add local alpha: cyan.
    // Keys are tested on cyan, before framebuffer combination.
    grTexCombine(1, 0x10, 1, 9, 3, FALSE, TRUE);
    grTexCombine(0, 8, 2, 7, 3, FALSE, FALSE);
    grColorCombine(8, 5, 0, 1, TRUE);
    grAlphaCombine(7, 3, 2, 1, TRUE);
    grAlphaTestReferenceValue(160);
    grChromakeyValue(0x00ffff);
    grChromakeyMode(1);
    tile(56, 0xff0000ff);
    grChromakeyValue(0x00fffe);
    tile(57, 0xff0000ff);
    grChromakeyMode(0);
    tile(58, 0xff000000);
    // Repeat at full cost with a key on the iterated colour. Final
    // texture alpha is one, selecting the constant over local RGB.
    grConstantColorValue(0);
    grAlphaControlsITRGBLighting(TRUE);
    grColorCombine(8, 5, 0, 0, TRUE);
    grChromakeyValue(0x0000ff);
    grChromakeyMode(1);
    tile(59, 0xff0000ff);
    grChromakeyValue(0x0000fe);
    tile(60, 0xff0000ff);
    grAlphaControlsITRGBLighting(FALSE);
    grChromakeyMode(0);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 1, 1, FALSE);
    grTexCombine(1, 0x10, 1, 9, 3, FALSE, FALSE);
    tile(61, 0xffffffff); // zero upstream alpha
    grAlphaTestFunction(7);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grTexCombine(1, 0, 0, 0, 0, FALSE, FALSE);
    grTexCombine(0, 3, 8, 3, 8, TRUE, FALSE);
    tile(62, 0xff000000); // constant white, no sampled units
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    tile(63, 0xff000000); // only TMU 1
    grTexCombine(1, 0, 0, 0, 0, FALSE, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
#ifdef RS_GLIDE3
    grGlideSetVertexLayout(layout_bytes);
#else
    grHints(0, 0);
#endif
    return TRUE;
}

#ifdef RS_GLIDE3
static void mirror(void)
{
    WORD texels[4] = {0xfc00, 0x83e0, 0x801f, 0xffff};
    Texture2 map = {LOD_2, LOD_2, SQUARE, ARGB1555, texels};
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    grColorCombine(3, 8, 0, 1, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexClampMode(0, 2, 2);
    draw(64, ~0u, 0, 1, 320, 64, FALSE);
    grGlideGetState(saved);
    grTexClampMode(0, 1, 1);
    grGlideSetState(saved);
    draw(65, ~0u, 0, 1, 448, 64, FALSE);
    draw(66, ~0u, 0, 1, -192, -64, FALSE);
    draw(67, ~0u, 0, 1, 64, -192, FALSE);
    grTexClampMode(0, 0, 2);
    draw(68, ~0u, 0, 1, -64, 448, FALSE);
    grTexClampMode(0, 1, 2);
    draw(69, ~0u, 0, 1, -64, 448, FALSE);
    grTexClampMode(0, 2, 0);
    grTexFilterMode(0, 1, 1);
    draw(70, ~0u, 0, 1, 256, 64, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexClampMode(0, 0, 0);
    // Project to (448,320) on the second unit only.
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    grTexDownloadMipMap(1, 0, 3, &map);
    grTexSource(1, 0, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    grTexClampMode(1, 2, 2);
    tile(71, ~0u);
    grTexClampMode(1, 0, 0);
    grTexCombine(1, 0, 0, 0, 0, FALSE, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
    grGlideSetVertexLayout(layout_bytes);
}
#endif

#include "check-detail.inc"
#include "check-fog.inc"
#include "check-ordered.inc"
#include "check-dither.inc"
#include "check-alpha.inc"
#ifndef RS_GLIDE3
#include "check-clip.inc"
#endif
#include "check-multibase.inc"
#include "check-lfb.inc"
#include "check-aux.inc"
#include "check-pipe.inc"
#include "check-ncc.inc"
#include "check-files.inc"

static void hold_screen(void)
{
#ifdef RS_GLIDE_HOLD
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0 && msg.message != WM_CLOSE &&
           !(msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE))
        DispatchMessageA(&msg);
#endif
}

#ifdef RS_GLIDE3
#include "check-palette.inc"
#include "check-range.inc"
#include "check-texchroma.inc"
#include "check-fxt1.inc"
#include "check-dxt.inc"
#include "check-video.inc"
static BOOL check_scanout(unsigned mode);
API(void, grStippleMode, unsigned);
API(void, grStipplePattern, DWORD);
static BOOL unavailable32(void);
static BOOL counters32(void);
static BOOL check_stipple(void);
#include "check-rgba.inc"
#include "check-pixel.inc"
#include "check-buffer3.inc"
#include "check-uma.inc"
#include "check-big.inc"
#include "check-h5.inc"
#else
#include "check-legacy.inc"
#include "check-handles.inc"
#include "check-mp.inc"
#endif

#include "check-lod.inc"

static BOOL file_tiles(void)
{
    BYTE initial[512];
    grGlideGetState(initial);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexMipMapMode(0, 0, FALSE);
    for (unsigned i = 0; i < 5; ++i) {
        const FileInfo *f = sample + i;
#ifdef RS_GLIDE3
        Texture2 map = {f->small, f->large, f->aspect, f->format, f->pixels};
        if (i) grTexDownloadTable(i < 3 ? 2 : 0, f->table);
        if (i >= 3) grTexNCCTable(0);
        grTexDownloadMipMap(0, 4096, 3, &map);
        grTexSource(0, 4096, 3, &map);
#else
        if (i == 1 || i == 2) grTexDownloadTable(0, 2, f->table);
        if (!file_texture(f)) return FALSE;
#endif
        if (!i) {
            draw(40, 0, 0, 1, 32, 32, FALSE);
            draw(41, 0, 0, 1, 224, 32, FALSE);
            draw(42, 0, 0, 1, 32, 96, FALSE);
            Texture2 tail = {LOD_1, LOD_1, SQUARE, RGB565, f->pixels + 20};
            grTexDownloadMipMap(0, 4096, 3, &tail);
            grTexSource(0, 4096, 3, &tail);
        }
        if (i == 2) {
            grAlphaTestFunction(4);
            grAlphaTestReferenceValue(127);
        }
        tile(43+i, 0);
    }
#ifdef RS_GLIDE3
    // File decoding is independent of the display. On earlier drivers
    // upload the 256 level only. Exercise both levels on H5.
    int limit;
    if (grGet(0x0a, 4, &limit) != 4 || (limit != 256 && limit != 2048)) return FALSE;
    Texture2 tail = {8, 8, 3, ARGB8888, rgba_file + 1 + FILE_TOP_BYTES};
    Texture2 chain = {8, 9, 3, ARGB8888, rgba_file + 1};
    for (unsigned i = 0; i < 2; ++i) {
        const Texture2 *t = i || limit == 256 ? &tail : &chain;
        grTexDownloadMipMap(0, 4096, 3, t);
        grTexSource(0, 4096, 3, t);
        for (unsigned j = 0; j < 4; ++j) {
            unsigned k = 4*i + j;
            draw(48+k, 0, 0, 1, 32*k + 16, 16, FALSE);
        }
    }
#endif
    grGlideSetState(initial);
    return TRUE;
}

#ifdef RS_GLIDE3
static BOOL stipple_test;
static void show_stipple(void);
#endif

static BOOL check_fifo(unsigned vertices, BOOL drain);

static BOOL scene(void)
{
    static const WORD reference[] = {
        0xf800, 0x07e0, 0x001f, 0xffff, 0x07ff, 0x001f, 0xf81f, 0xffe0,
        // Alpha 128 over opaque blue leaves 127 blue. 128:0:127 -> 16:0:15.
        0xf800, 0x07e0, 0x001f, 0xffff, 0x800f, 0x001f, 0xf800, 0x07e0,
        0x07ff, 0xf81f, 0x001f, 0xf800, 0xffe0, 0x07e0, 0xa00b, 0x6812,
        0x0000, 0xf800, 0x07e0, 0xffe0, 0x001f, 0xf81f, 0x07ff, 0xffff,
        0x83f0, 0x7c0f, 0x07f0, 0x8010, 0x8410, 0x4208, 0xffe0, 0xf800,
        0x001f, 0x07e0, 0x001f, 0xf81f, 0x001f, 0xf800, 0xffe0, 0x001f,
        0x07e0, 0, 0x07ff, 0xffe0, 0x07ff, 0xf81f, 0xffff, 0x07e0,
        0, 0xf81f, 0xf800, 0, 0xffe0, 0, 0xffff, 0xf81f,
        0x07e0, 0xf800, 0x07e0, 0x001f, 0x07e0, 0xf800, 0x07e0, 0x001f
    };
    grDepthMask(TRUE);
    grBufferClear(0, 0, 65535);
    grDepthMask(FALSE);
    step = "LFB stride / lock";
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 0xf800;
    if (!grLfbWriteRegion(BACK, LEFT, TOP, 0, SIDE, SIDE,
#ifdef RS_GLIDE3
                          FALSE,
#endif
                          sizeof column[0], column)) return FALSE;
    Mapping2 m = {.size = sizeof m};
    if (!grLfbLock(WRITE_BUFFER, BACK, 2, 1, FALSE, &m)) return FALSE;
    for (unsigned y = TOP; y < TOP + SIDE; ++y) {
        WORD *row = (WORD *)((BYTE *)m.pixels + (width * 3 / 4 - y - 1) * m.stride);
        for (unsigned x = LEFT + SIDE; x < LEFT + 2 * SIDE; ++x) row[x] = 0x83e0;
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    tile(2, 0xff0000ff);
    if (scanout_test) {
#ifndef RS_GLIDE3
        grGlideShamelessPlug((frames & 1) == 0);
#endif
        grSplash(0.f, 0.f, (float)width, (float)(width*3/4), frames);
        // Only Glide 3 flushed the initial strip before its continuation.
#ifdef RS_GLIDE3
        if (!check_fifo(3, FALSE)) return FALSE;
#else
        if (!check_fifo(6, FALSE)) return FALSE;
#endif
    }
    // Submit enough consecutive faces to also test the Metal path.
    for (unsigned i = 0; i < 8; ++i) {
        DWORD color = (i & 1 ? 0xff0000 : 0) | (i & 2 ? 0xff00 : 0) | (i & 4 ? 0xff : 0);
        tile(24 + i, color | 0xff000000);
        if (scanout_test && i == 5 && !check_fifo(36, FALSE)) return FALSE;
    }
    if (scanout_test && !check_fifo(0, TRUE)) return FALSE;
    grSstOrigin(1);
    draw(3, 0xffffffff, 0, 1, 0, 0, TRUE);
    grSstOrigin(0);
    grConstantColorValue(0xff00ffff);
    grColorCombine(1, 0, 1, 0, FALSE);
    tile(4, 0xff000000);
    grColorCombine(1, 0, 0, 0, FALSE);
    tile(5, 0xff0000ff);
    grClipWindow(LEFT + 6 * SIDE, TOP, LEFT + 7 * SIDE, TOP + SIDE);
    tile(5, 0xffff0000);
    tile(6, 0xffff00ff);
    grClipWindow(0, 0, width, width * 3 / 4);
    grFogColorValue(0xffffff00);
    grFogMode(FOG_ALPHA);
    tile(7, 0xff00ffff);
    grFogMode(0);

    step = "Texture upload / overlapping writes";
    WORD texels[4] = {0xfc00, 0x83e0, 0x801f, 0xffff};
    Texture2 map = {LOD_2, LOD_2, SQUARE, ARGB1555, texels};
    if (grTexTextureMemRequired(3, &map) != 8) return FALSE;
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    grColorCombine(3, 1, 0, 1, FALSE);
    grAlphaCombine(3, 8, 1, 1, FALSE);
    saved[state_bytes] = 0x4a;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x4a) return FALSE;
    grColorCombine(0, 0, 0, 0, FALSE);
    grClipWindow(0, 0, 0, 0);
    grTexSource(0, ~0u, 3, &map);
    grGlideSetState(saved);
    grTexFilterMode(0, 0, 0); // The previous frame left bilinear filtering on.
    grClipWindow(LEFT, 0, width, width * 3 / 4);
    WORD saved_cw;
    __asm__ volatile ("fnstcw %0" : "=m"(saved_cw) : : "memory");
    WORD single = saved_cw & ~0x0300u;
    __asm__ volatile ("fldcw %0" : : "m"(single) : "memory");
    draw(8, 0xffffffff, 0, .25f, 64, 64, FALSE);
    __asm__ volatile ("fldcw %0" : : "m"(saved_cw) : "memory");
    grClipWindow(0, 0, width, width * 3 / 4);
    for (unsigned i = 1; i < 4; ++i)
        draw(8 + i, 0xffffffff, 0, .25f, (i & 1) ? 192 : 64, (i & 2) ? 192 : 64, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
    tile(12, 0xff0000ff);
    tile(13, 0xff0000ff);
    grColorCombine(3, 1, 0, 1, FALSE);
    grAlphaTestReferenceValue(16);
    grAlphaTestFunction(4);
    grAlphaBlendFunction(1, 5, 4, 0);
    grAlphaCombine(3, 3, 0, 1, FALSE);
    tile(12, 0x80ffffff);
    tile(13, 0x10ffffff);
    grAlphaTestFunction(7);
    grAlphaBlendFunction(4, 0, 4, 0);
    tile(14, 0xffffffff);
    WORD row[2] = {0x83e0, 0xfc00};
    grTexDownloadMipMapLevelPartial(0, 0, LOD_2, LOD_2, SQUARE, ARGB1555, 3, row, 0, 0);
    tile(15, 0xffffffff);

    BYTE indices[4] = {97, 97, 97, 97};
    map.format = PAL8;
    map.pixels = indices;
    palette[97] = 0x00ffff;
#ifdef RS_GLIDE3
    grTexDownloadTable(2, palette);
#else
    grTexDownloadTable(0, 2, palette);
#endif
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    grTexFilterMode(0, 1, 1);
    tile(16, 0xffffffff);
    palette[97] = 0xff00ff;
#ifdef RS_GLIDE3
    grTexDownloadTablePartial(2, palette, 97, 97);
#else
    grTexDownloadTablePartial(0, 2, palette, 97, 97);
#endif
    tile(17, 0xffffffff);

    step = "Z / W / fog";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grDepthMask(TRUE);
    grDepthBufferFunction(1);
    grDepthBufferMode(1);
    draw(18, 0xff0000ff, 1000, 1, 0, 0, FALSE);
    draw(18, 0xffff0000, 5000, 1, 0, 0, FALSE);
    grDepthBufferMode(2);
    draw(19, 0xff0000ff, 0, .25f, 0, 0, FALSE);
    draw(19, 0xffff0000, 0, .5f, 0, 0, FALSE);
    if (depth_test) depth_tiles();
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    BYTE table[64];
    for (unsigned i = 0; i < 64; ++i) table[i] = i == 4 ? 255 : 0;
    grFogTable(table);
    grFogMode(2);
    draw(20, 0xff00ff00, 0, .5f, 0, 0, FALSE);
    draw(21, 0xff00ff00, 0, .25f, 0, 0, FALSE);
    // At W = 4 and 2 the generated tables mix red into blue with
    // weights 161 and 109, respectively. The first table must stay
    // valid even when the application immediately reuses its buffer.
    grFogColorValue(0xffff0000);
    guFogGenerateExp(table, .25f);
    grFogTable(table);
    guFogGenerateExp2(table, .375f);
    draw(22, 0xff0000ff, 0, .25f, 0, 0, FALSE);
    grFogTable(table);
    draw(23, 0xff0000ff, 0, .5f, 0, 0, FALSE);
    grFogMode(0);

    step = "Combine";
    grConstantColorValue(0x800000ff);
    grAlphaCombine(1, 0, 1, 2, FALSE);
    // Interpolate from green to a magenta texel with constant alpha 128.
    grColorCombine(7, 3, 0, 1, FALSE);
    tile(32, 0xff00ff00);
    grColorCombine(7, 3, 0, 1, TRUE);
    tile(33, 0xff00ff00);
    grColorCombine(4, 3, 0, 2, FALSE);
    tile(34, 0xff00ff00);
    grColorCombine(0x10, 8, 0, 0, FALSE);
    tile(35, 0xff00ff00);
    grColorCombine(3, 2, 0, 0, FALSE);
    tile(36, 0xffffffff);
    grAlphaCombine(1, 0, 2, 0, FALSE);
    grColorCombine(2, 0, 0, 0, FALSE);
    draw(37, 0xff000000, 16384, 1, 0, 0, FALSE);
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(32);
    grAlphaCombine(6, 8, 0, 2, FALSE);
    tile(38, 0x40ffff00);
    grConstantColorValue(0);
    grAlphaTestReferenceValue(160);
    grAlphaCombine(7, 3, 0, 2, TRUE);
    tile(39, 0x80ff0000);
    grAlphaTestFunction(7);
    grAlphaCombine(1, 0, 0, 0, FALSE);

    unsigned height = SIDE * (pair_test ? 8 : key_test || depth_test || lod_test || lfb_test ||
                              aux_test || pipe_test || ncc_test || palette_test || pointcast_test || range_test || files_test ? 6 : 5);
    step = "3df textures";
    if (files_test && !file_tiles()) return FALSE;
#ifdef RS_GLIDE3
    if (files_test) height = 7 * SIDE;
    if (palette_test) palette_tiles();
    if (pointcast_test) {
        step = "Per-TMU tables";
        if (!pointcast_tiles()) return FALSE;
    }
    if (combine_test) {
        if (!combine_tiles()) return FALSE;
        height = 8 * SIDE;
    }
    if (big_test) {
        step = "2048 textures";
        if (!big_tiles()) return FALSE;
        height = H;
    }
    if (uma_test) {
        step = "Shared texture memory";
        if (!uma_tiles()) return FALSE;
        height = 7 * SIDE;
    }
    if (video_test) {
        step = "YUYV, UYVY and AYUV";
        if (!video_tiles()) return FALSE;
        height = 7 * SIDE;
    }
    if (dxt_test) {
        step = "DXT1 to DXT5";
        if (!dxt_tiles()) return FALSE;
        height = 7 * SIDE;
    }
    if (fxt1_test) {
        step = "FXT1";
        if (!fxt1_tiles()) return FALSE;
        height = 6 * SIDE;
    }
    if (texchroma_test) {
        step = "TMU chroma";
        if (!tex_chroma_tiles()) return FALSE;
        height = 7 * SIDE;
    }
    if (range_test) {
        step = "Chroma range";
        if (!range_tiles()) return FALSE;
    }
#else
    if (legacy_test) {
        step = "Glide 2 utilities";
        if (!legacy_tiles()) return FALSE;
        height = H;
    }
#endif
    step = "NCC textures";
    if (ncc_test && !ncc_tiles()) return FALSE;
    if (lfb_test && !lfb_tiles()) return FALSE;
    if (aux_test && !aux_tiles()) return FALSE;
    if (pipe_test && !pipe_tiles()) return FALSE;
    if (lod_test && !lod_tiles()) return FALSE;
    if (detail_test) {
        if (!detail_tiles()) return FALSE;
        height = H;
    }
    if (multibase_test) {
        if (!multibase_tiles()) return FALSE;
        height = 8 * SIDE;
    }
    if (fog_test) {
        if (!fog_tiles()) return FALSE;
        height = 8 * SIDE;
    }
    if (key_test) chroma();
    step = "Texture units";
    if (pair_test && !pair()) return FALSE;
#ifdef RS_GLIDE3
    if (mirror_test) {
        mirror();
        height += SIDE;
    }
#endif
    step = "LFB read";
    for (unsigned y = 0; y < height; ++y) pixels[y][W] = 0x49c3;
    if (!grLfbReadRegion(BACK, LEFT, TOP, W, height, sizeof pixels[0], pixels)) return FALSE;
    step = "RGB565";
    for (unsigned y = 0; y < height; ++y) {
        if (pixels[y][W] != 0x49c3) return FALSE;
        for (unsigned x = 0; x < W; ++x) {
            unsigned slot = x / SIDE + 8 * (y / SIDE);
            wanted = reference[slot];
#ifdef RS_GLIDE3
            if (combine_test && slot >= 40) {
                static const WORD colors[] = {
                    0x2210, 0x07e0, 0x801f, 0x038f, 0x7be0, 0x07ff, 0x39e7, 0x8410,
                    0xf800, 0x07e0, 0x7be0, 0x2210, 0x461f, 0xf800, 0x0000, 0x7bef,
                    0x8204, 0x8204, 0x07e0, 0xf800, 0x0000, 0xf800, 0x7c00, 0xba00
                };
                wanted = colors[slot - 40];
            } else if (uma_test && slot >= 40) {
                static const WORD colors[] = {
                    0xf800, 31, 0xf800, 0x07e0, 31, 0xffe0, 0xffe0, 0xf81f,
                    31, 0xf800, 0xf800, 0x07e0, 0x07e0, 0xf800, 0x07e0, 31
                };
                wanted = colors[slot - 40];
            } else if (video_test && slot >= 40) {
                static const WORD colors[] = {
                    0, 0xffff, 0xf800, 31, 0xffff, 0x07e0,
                    0, 0xffff, 0xf800, 31, 0xffff, 0x07e0,
                    0, 0x07e0, 31, 0
                };
                wanted = colors[slot - 40];
            } else if (dxt_test && slot >= 40) {
                static const WORD colors[] = {
                    0xf800, 0x07e0, 31, 0x07ff, 0xffe0, 0xffff, 0xf800, 0x07e0,
                    0, 0xf800, 0x07e0, 0, 31, 0, 0, 0xffe0
                };
                wanted = colors[slot - 40];
            } else if (fxt1_test && slot >= 40) {
                static const WORD colors[] = {0x8010, 0x07e0, 0xffe0, 0, 0xad5f, 0xaaa0, 0x780f, 0x07ff};
                wanted = colors[slot - 40];
            } else if (texchroma_test && slot >= 40) {
                static const WORD colors[] = {
                    0xf800, 0, 0x07e0, 0x0400, 0xf800, 0, 31, 31,
                    0, 0x07e0, 0, 0x07ff, 0, 0, 0x07e0, 0x07e0
                };
                wanted = colors[slot - 40];
            } else if (range_test && slot >= 40) wanted = range_pixel(slot, x);
            else
#endif
            if (files_test && slot >= 40) {
                static const WORD colors[] = {
                    0xf800, 0x07e0, 31, 0xffe0, 0x07ff, 0, 0xf81f, 0x07e0,
#ifdef RS_GLIDE3
                    0xf800, 0x07e0, 31, 0, 0x07ff, 0xf81f, 0xffe0, 0xffff,
#endif
                };
                wanted = colors[slot - 40];
            } else if (pointcast_test && slot >= 40) {
                static const WORD colors[] = {0xffe0, 0x07ff, 0xf81f, 0x07e0, 0xffe0, 0xf81f, 0x07ff, 0xf800};
                wanted = colors[slot - 40];
            } else if (palette_test && slot >= 40) {
                static const WORD colors[] = {0, 0xf800, 0x07e0, 0x001f, 0, 0x8204, 0xf821, 0x8204};
                wanted = colors[slot - 40];
            } else if (ncc_test && slot >= 40) {
                static const WORD colors[] = {0xf800, 0x07e0, 0x001f, 0xf800, 0x001f, 0, 0xf800, 0xffe0};
                wanted = colors[slot - 40];
#ifdef RS_GLIDE3
                if (slot == 47) wanted = 0x07e0;
#endif
            } else if (lfb_test && slot >= 40) wanted = lfb_reference(slot, x, y);
            else if (aux_test && slot >= 40) wanted = aux_reference(slot, x);
            else if (pipe_test && slot >= 40) wanted = pipe_reference(slot, x);
            else if (lod_test && slot >= 40) wanted = lod_pixel(slot, LEFT + x, TOP + y);
            else if (detail_test && slot >= 40) wanted = detail_pixel(slot, x % SIDE);
            else if (multibase_test && slot >= 40) wanted = multibase_pixel(slot);
            else if (fog_test && slot >= 40) wanted = fog_pixel(slot, x);
            else if (depth_test && slot >= 40) {
                static const WORD colors[] = {0x07e0, 0x07e0, 0x001f, 0x07e0, 0x07e0, 0x001f, 0x07e0, 0x001f};
                wanted = colors[slot - 40];
                if ((slot == 43 && x % SIDE < 14) || (slot == 45 && x % SIDE < 16)) wanted = 0xf800;
            } else if (slot == 43 && (x % SIDE) < SIDE / 4) wanted = 0x001f;
            if (pair_test && slot == 54 && (x % SIDE) >= SIDE / 2) wanted = 0;
#ifdef RS_GLIDE3
            if (big_test && slot >= 40) wanted = big_pixel(slot);
#else
            if (legacy_test && slot >= 40) wanted = legacy_reference(slot, x);
#endif
            actual = pixels[y][x];
            if (actual != wanted) {
                failed_x = x;
                failed_y = y;
                return FALSE;
            }
            ++samples;
        }
    }
#ifdef RS_GLIDE3
    if (stipple_test) show_stipple();
    if (smooth_test && (!smooth_tiles3() || !read_stripes3(BACK))) return FALSE;
#endif
    grBufferSwap(1);
#ifdef RS_GLIDE3
    if (smooth_test && !read_stripes3(FRONT)) return FALSE;
#endif
    ++frames;
    return TRUE;
}

// Query the device independently via GDI. The LFB comparison below
// must still see exactly the original 565 words with this ramp active.
#ifdef RS_GLIDE3
API(void, guGammaCorrectionRGB, float, float, float);
API(void, grLoadGammaTable, unsigned, const unsigned *, const unsigned *, const unsigned *);
#else
API(void, grGammaCorrectionValue, float);
#endif
static BOOL check_gamma(void)
{
    step = "Display gamma";
#ifdef RS_GLIDE3
    int entries = 0, bits = 0;
    if (grGet(5, 4, &entries) != 4 || entries != 32 ||
        grGet(0x2a, 4, &bits) != 4 || bits != 8 ||
        !grGetProcAddress("guGammaCorrectionRGB") || !grGetProcAddress("grLoadGammaTable")) return FALSE;
    typedef void (WINAPI *GetTable)(unsigned, unsigned *, unsigned *, unsigned *);
    GetTable readback = (GetTable)grGetProcAddress("grGetGammaTableExt");
    if (!readback || !has_extension("GETGAMMA")) return FALSE;
    unsigned red[32], green[32], blue[32];
    for (unsigned i = 0; i < 32; ++i) red[i] = green[i] = blue[i] = i * 8;
    grLoadGammaTable(40, red, green, blue);
    unsigned output[3][33];
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < 33; ++i) output[c][i] = 0x12340000u + i;
    readback(0, output[0], output[1], output[2]);
    readback(32, output[0], output[1], NULL);
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < 33; ++i) if (output[c][i] != 0x12340000u + i) return FALSE;
    readback(9, output[0], output[1], output[2]);
    for (unsigned c = 0; c < 3; ++c)
        for (unsigned i = 0; i < 33; ++i)
            if (output[c][i] != (i < 9 ? i*8 : 0x12340000u + i)) return FALSE;
    guGammaCorrectionRGB(2.f, 1.f, .5f);
    for (unsigned i = 0; i <= 8; ++i) {
        red[i] = i*12;
        green[i] = i*5;
        blue[i] = i;
    }
    grLoadGammaTable(9, red, green, blue);
    guGammaCorrectionRGB(1.f, 0.f, 1.f);
#else
    grGammaCorrectionValue(2.f);
    grGammaCorrectionValue(-1.f);
#endif
    HDC dc = GetDC(NULL);
    if (!dc) return FALSE;
    WORD ramp[3][256];
    BOOL ok = GetDeviceGammaRamp(dc, ramp);
    ReleaseDC(NULL, dc);
    if (!ok) return FALSE;
#ifdef RS_GLIDE3
    readback(40, output[0], output[1], output[2]);
    for (unsigned c = 0; c < 3; ++c) {
        if (output[c][32] != 0x12340020u) return FALSE;
        for (unsigned i = 0; i < 32; ++i)
            if (output[c][i] > 255 || output[c][i]*257 != ramp[c][8*i]) return FALSE;
    }
    return ramp[0][64] == 96*257 && ramp[1][64] == 40*257 && ramp[2][64] == 8*257 &&
           ramp[0][128] == 181*257 && ramp[1][128] == 128*257 && ramp[2][128] == 64*257;
#else
    for (unsigned i = 0; i < 3; ++i)
        if (ramp[i][64] != 128*257 || ramp[i][128] != 181*257) return FALSE;
    return TRUE;
#endif
}

#include "check-scanout.inc"
#include "check-stats.inc"
#ifdef RS_GLIDE3
#include "check-stipple.inc"
#endif
#include "check-front.inc"

#ifdef RS_GLIDE3
// Read the composited desktop, independently of the D3D8 back buffer.
static BOOL window_pixel(unsigned x, unsigned y, COLORREF value)
{
    HDC dc = GetDC(NULL);
    COLORREF got = dc ? GetPixel(dc, x, y) : CLR_INVALID;
    if (dc) ReleaseDC(NULL, dc);
    if (got != value || got == CLR_INVALID) {
        failed_x = x; failed_y = y;
        actual = got; wanted = value;
        return FALSE;
    }
    ++samples;
    return TRUE;
}

// The desktop must remain untouched until Present. Read the back
// buffer independently, including alpha and the packed stencil byte.
static BOOL window_sample(BOOL wide, unsigned page, unsigned x, unsigned y, DWORD expected)
{
    if (wide) return rgba_pixel(page, x, y, expected);
    WORD pixel;
    if (!grLfbReadRegion(page, x, y, 1, 1, sizeof pixel, &pixel)) return FALSE;
    WORD value = page == AUX_BUFFER ? (WORD)expected :
                 (WORD)(((expected >> 8) & 0xf800) | ((expected >> 5) & 0x7e0) | ((expected >> 3) & 31));
    if (pixel != value) {
        failed_x = x; failed_y = y;
        actual = pixel; wanted = value;
        return FALSE;
    }
    ++samples;
    return TRUE;
}

static BOOL window_pipe(BOOL depth, BOOL wide)
{
    int pipe = -1;
    if (grGet(0x09, sizeof pipe, &pipe) != sizeof pipe || !!pipe != !no_window_pipe) return FALSE;
    Mapping2 m = {.size=sizeof m};
    if (no_window_pipe) return !grLfbLock(WRITE_BUFFER, BACK, 5, 0, TRUE, &m);
    BlendExt3 blend = (BlendExt3)grGetProcAddress("grAlphaBlendFunctionExt");
    if ((wide && !blend) || grLfbLock(WRITE_BUFFER, FRONT, 5, 0, TRUE, &m)) return FALSE;
    grColorMask(TRUE, wide);
    grDitherMode(0);
    if (depth && !wide) {
        grDepthBufferMode(1);
        grDepthBufferFunction(3);
        grDepthMask(TRUE);
        grBufferClear(0xff, 255, 0xffff);
        grLfbConstantDepth(0x3456);
    } else if (depth) {
        FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
        FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
        WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
        OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
        if (!clear || !func || !write || !op) return FALSE;
        grDepthBufferMode(1);
        grDepthBufferFunction(3);
        grDepthMask(TRUE);
        grEnable(7);
        write(255);
        func(7, 0, 255);
        op(0, 0, 6);
        clear(0xff, 255, 0xffffff, 0xfe);
        grLfbConstantDepth(0x123456);
    } else {
        if (grLfbLock(WRITE_BUFFER, AUX_BUFFER, 8, 0, TRUE, &m)) return FALSE;
        if (!grReset(0x29)) return FALSE;
        vertex_layout3();
        grDitherMode(0);
        grBufferClear(0xdc3311, 255, 0);
        grColorCombine(1, 0, 0, 0, FALSE);
        grAlphaCombine(1, 0, 0, 0, FALSE);
        buffer_rect3(0, 0, 391, 225, 0xff0000ff, 0, 0, 0);
    }
    unsigned w = depth ? 384 : 391, h = depth ? 224 : 225;
    grClipWindow(1, 1, w, h);
    if (wide) blend(1, 5, 0, 4, 0, 0);
    else grAlphaBlendFunction(1, 5, 4, 0);
    step = "window lower-left lock";
    if (!grLfbLock(WRITE_BUFFER, BACK, 5, 1, TRUE, &m) ||
        m.origin != 1 || m.format != 5 || m.stride < w*4) return FALSE;
    volatile DWORD *bottom = (volatile DWORD *)m.pixels;
    bottom[0] = bottom[w-1] = 0x80ff0000;
    bottom[w-1] = 0x80ff0000;
    if (!grLfbUnlock(WRITE_BUFFER, BACK) ||
        !window_sample(wide, BACK, 0, h-1, 0xff0000ff) || !window_sample(wide, BACK, w-1, h-1, 0x80c0003f)) return FALSE;
    if (depth) {
        step = wide ? "window Z and stencil" : "window D16";
        if (!window_sample(wide, AUX_BUFFER, w-1, h-1, 0x00123456)) return FALSE;
        grLfbConstantDepth(0x123457);
        DWORD farther = 0xff00ff00;
        if (!grLfbWriteRegion(BACK, w-1, h-1, 5, 1, 1, TRUE, 4, &farther) ||
            !window_sample(wide, BACK, w-1, h-1, 0x80c0003f)) return FALSE;
        if (wide) grDisable(7);
        grDepthBufferMode(0);
        if (!wide) {
            WORD sample = 0x2345;
            if (!grLfbWriteRegion(AUX_BUFFER, w-1, h-1, 15, 1, 1, TRUE, 2, &sample) ||
                !window_sample(FALSE, AUX_BUFFER, w-1, h-1, sample) ||
                !window_sample(FALSE, BACK, w-1, h-1, 0x80c0003f)) return FALSE;
        }
        grDepthMask(FALSE);
    } else {
        // Write a narrow input at the last pixel of an odd-width row.
        // An unpaired word swap must fail without disturbing its neighbour.
        step = "window last word";
        WORD green = 0x07e0;
        grLfbConstantAlpha(255);
        grLfbWriteColorSwizzle(FALSE, TRUE);
        if (grLfbWriteRegion(BACK, w-1, 1, 0, 1, 1, TRUE, 2, &green)) return FALSE;
        grLfbWriteColorSwizzle(FALSE, FALSE);
        if (!grLfbWriteRegion(BACK, w-1, 1, 0, 1, 1, TRUE, 2, &green) ||
            !window_sample(wide, BACK, w-1, 1, 0xff00ff00) || !window_sample(wide, BACK, 0, 2, 0xff0000ff)) return FALSE;
        // Four colours over blue. Blend the lower half twice, and
        // leave the outer pixels unchanged for the desktop check.
        step = "window bands";
        static DWORD ink[208][384];
        for (unsigned y = 0; y < 208; ++y) {
            for (unsigned x = 0; x < 384; ++x) {
                unsigned column = x / 96;
                ink[y][x] = 0x80000000 | ((column & 1) ? 0xff0000 : 0) |
                            ((column & 2) ? 0xff00 : 0);
            }
        }
        if (!grLfbWriteRegion(BACK, 4, 8, 5, 384, 208, TRUE, sizeof ink[0], ink) ||
            !grLfbWriteRegion(BACK, 4, 112, 5, 384, 104, TRUE, sizeof ink[0], ink) ||
            !window_sample(wide, BACK, 100, 111, 0x8080007f) ||
            !window_sample(wide, BACK, 100, 112, 0x80c0003f)) return FALSE;
    }
    grAlphaBlendFunction(4, 0, 4, 0);
    grClipWindow(0, 0, w, h);
    return TRUE;
}

static BOOL window_rgb565(HWND window)
{
    step = "RGB565 window";
    if (no_window_buffer) return FALSE;
    unsigned context = grSstWinOpen(window, 0xff, 0xff, 0, 0, 2, 1);
    if (!context) return FALSE;
    int v[4];
    width = 384;
    WORD pixel;
    if (window_buffer_test) return window_texture3(window, context, FALSE);
    if ((window_pipe_test || no_window_pipe) && !window_pipe(TRUE, FALSE)) return FALSE;
    if (window_pipe_test) {
        step = "RGB565 window no depth";
        if (!grSstWinClose(context) || !MoveWindow(window, 144, 104, 391, 225, TRUE)) return FALSE;
        width = 391;
        context = grSstWinOpen(window, 0xff, 0, 0, 0, 2, 0);
        if (!context) return FALSE;
        grBufferClear(0xff00ff, 255, 0);
        grBufferSwap(0);
        if (!window_pixel(534, 328, RGB(255,0,255)) || !window_pipe(FALSE, FALSE) ||
            !window_pixel(534, 328, RGB(255,0,255))) return FALSE;
        grBufferSwap(0);
        if (!window_pixel(534, 105, RGB(0,255,0)) || !window_pixel(144, 328, RGB(0,0,255))) return FALSE;
        frames += 2;
        hold_screen();
        return grSstWinClose(context);
    }
    if (grGet(0x26, sizeof v, v) != sizeof v || v[2] != 384 || v[3] != 224 ||
        grGet(0x05, 4, v) || grGet(0x09, 4, v) != 4 ||
        grLfbReadRegion(FRONT, 0, 0, 1, 1, sizeof pixel, &pixel)) return FALSE;
    for (unsigned i = 0; i < 2; ++i) {
        grBufferClear(i ? 0xff00ff : 0x00ff00, 255, 65535);
        grBufferSwap(i);
        WORD value = i ? 0xf81f : 0x07e0;
        if (!grLfbReadRegion(BACK, 383, 223, 1, 1, sizeof pixel, &pixel) ||
            pixel != value || !window_pixel(532, 353, i ? RGB(255,0,255) : RGB(0,255,0))) return FALSE;
        ++samples;
        ++frames;
    }
    return grSstWinClose(context);
}

static BOOL window_scene(HWND window)
{
    step = "window extension";
    HDC screen = GetDC(NULL);
    if (!screen) return FALSE;
    int bpp = GetDeviceCaps(screen, BITSPIXEL);
    ReleaseDC(NULL, screen);
    if (window_desktop16 && bpp != 16) return FALSE;
    if (bpp == 16) return window_rgb565(window);
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    if (!open) return FALSE;
    step = "window open";
    unsigned context = open(window, 0xff, 0xff, 0, 0, 5, 2, 1);
    if (!context) return FALSE;
    width = 384;
    int v[4];
    DWORD pixel;
    step = "window area";
    if (!grSelectContext(context) || grGet(0x26, sizeof v, v) != sizeof v ||
        v[0] || v[1] || v[2] != 384 || v[3] != 224 ||
        grGet(0x05, 4, v) || grGet(0x09, 4, v) != 4 ||
        open(window, 0xff, 0, 0, 0, 5, 3, 1) || open(window, 0xff, 0, 0, 0, 8, 2, 0) ||
        grSstWinOpen(window, 0xff, 0, 0, 0, 2, 1) || !grSelectContext(context) ||
        grLfbReadRegion(FRONT, 0, 0, 1, 1, sizeof pixel, &pixel)) return FALSE;
    if (window_buffer_test) return window_texture3(window, context, TRUE);
    if (no_window_buffer && (has_extension("TEXTUREBUFFER") || grGetProcAddress("grTextureBufferExt") ||
        grGetProcAddress("grTextureAuxBufferExt") || grGetProcAddress("grAuxBufferExt"))) return FALSE;
    step = "window pipeline with Z";
    if ((window_pipe_test || no_window_pipe) && !window_pipe(TRUE, TRUE)) return FALSE;
    step = "window first present";
    grBufferClear(0x2468ad, 0x48, 0xffffff);
    if (!rgba_pixel(BACK, 7, 211, 0x482468ad)) return FALSE;
    grBufferSwap(0);
    if (!rgba_pixel(BACK, 383, 223, 0x482468ad) ||
        !window_pixel(149, 130, RGB(36,104,173)) || !window_pixel(532, 353, RGB(36,104,173)))
        return FALSE;
    ++frames;

    step = "move and cover";
    if (!MoveWindow(window, 337, 184, 384, 224, TRUE)) return FALSE;
    HWND cover = CreateWindowExA(WS_EX_NOACTIVATE, "STATIC", NULL, WS_POPUP | WS_VISIBLE | SS_WHITERECT,
                                 405, 223, 76, 40, window, NULL, GetModuleHandleA(NULL), NULL);
    if (!cover) return FALSE;
    UpdateWindow(cover);
    HDC dc = GetDC(NULL);
    COLORREF guard = dc ? GetPixel(dc, 414, 229) : CLR_INVALID;
    if (dc) ReleaseDC(NULL, dc);
    grBufferClear(0xb43725, 0x73, 0);
    grBufferSwap(1);
    BOOL ok = guard != RGB(180,55,37) && rgba_pixel(BACK, 77, 45, 0x73b43725) &&
              window_pixel(414, 229, guard) && window_pixel(404, 229, RGB(180,55,37)) &&
              window_pixel(720, 407, RGB(180,55,37));
    if (!DestroyWindow(cover) || !ok) return FALSE;
    ++frames;
    step = "uncover";
    grBufferSwap(0);
    if (!window_pixel(414, 229, RGB(180,55,37))) return FALSE;
    ++frames;
    if (!grSstWinClose(context) || grSelectContext(context)) return FALSE;

    step = "window no depth";
    if (!MoveWindow(window, 144, 104, 391, 225, TRUE)) return FALSE;
    width = 391;
    SetActiveWindow(window);
    context = open(NULL, 0xff, 0, 0, 0, 5, 2, 0);
    if (!context || grGet(0x26, sizeof v, v) != sizeof v || v[2] != 391 || v[3] != 225) return FALSE;
    step = "odd width";
    grBufferClear(0x217a52, 0xaf, 0);
    WORD white = 0xffff;
    grLfbWriteColorSwizzle(FALSE, TRUE);
    if (grLfbWriteRegion(BACK, 390, 224, 0, 1, 1, FALSE, 2, &white)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    if (!grLfbWriteRegion(BACK, 390, 0, 0, 1, 1, FALSE, 2, &white) ||
        !rgba_pixel(BACK, 390, 0, 0xffffffff) || !rgba_pixel(BACK, 0, 1, 0xaf217a52)) return FALSE;
    grBufferSwap(0);
    if (!rgba_pixel(BACK, 390, 224, 0xaf217a52) || !window_pixel(534, 328, RGB(33,122,82))) return FALSE;
    ++frames;
    step = "window pipeline without Z";
    if ((window_pipe_test || no_window_pipe) && !window_pipe(FALSE, TRUE)) return FALSE;
    if (window_pipe_test) {
        // The last writes are still private until this copy to the desktop.
        step = "window deferred copy";
        if (!window_pixel(534, 328, RGB(33,122,82))) return FALSE;
        grBufferSwap(0);
        if (!window_pixel(534, 328, RGB(192,0,63)) ||
            !window_pixel(534, 105, RGB(0,255,0)) || !window_pixel(144, 328, RGB(0,0,255))) return FALSE;
        ++frames;
    }
    hold_screen();
    return grSstWinClose(context);
}
#endif

#include "check-restore.inc"

static BOOL test(HWND window)
{
    step = "Hardware";
#ifdef RS_GLIDE3
    if (!query3()) return FALSE;
#else
    Board2 hw;
    if (!grSstQueryHardware(&hw) || hw.count != 1) return FALSE;
#endif
    if (ordered_test) {
        step = "Board error callback";
        if (!check_callback()) return FALSE;
    }
    grSstSelect(0);
    if (restore_test) return check_restore(window);
#ifdef RS_GLIDE3
    if (window_test) return window_scene(window);
    if (big_test && !big_size()) {
        step = "2048 texture limit";
        return FALSE;
    }
    if (pixel_test || prefog_test || aux32_test || pipe32_test) return pixel_screens(window);
    if (buffer_test) return buffer_screens3(window);
    if (blend16_test) return blend_screens16(window);
    if (ss_test) return ss_screens(window);
    if (argb1555_test) return screens15(window);
    if (rgba_test) return rgba_screens(window);
#endif
    step = "3df files";
    if (files_test && !load_samples()) return FALSE;
    step = "Fog table utilities";
    BYTE ramp[66];
    ramp[0] = ramp[65] = 0xa7;
    if (guFogTableIndexToW(4) != 2.f || guFogTableIndexToW(60) != 32768.f) return FALSE;
    guFogGenerateLinear(ramp+1, 1.f, 3.f);
    if (ramp[1] || ramp[5] != 127 || ramp[9] != 255) return FALSE;
    guFogGenerateExp(ramp+1, 1.f / 65536.f);
    if (ramp[57] != 102 || ramp[61] != 182 || ramp[64] != 255) return FALSE;
    guFogGenerateExp2(ramp+1, 1.f / 65536.f);
    if (ramp[57] != 32 || ramp[61] != 119 || ramp[64] != 255) return FALSE;
    if (ramp[0] != 0xa7 || ramp[65] != 0xa7) return FALSE;
    static const unsigned modes[] = {7, 8, 12};
    static const unsigned widths[] = {640, 800, 1024};
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "Open";
#ifdef RS_GLIDE3
        if (uma_test && i == 1) grEnable(6);
#endif
        unsigned context = grSstWinOpen(window, modes[i], 0, 0, 0, triple_test ? 3 : 2, 1);
        if (!context) return FALSE;
#ifndef RS_GLIDE3
        if (!check_precision()) return FALSE;
#else
        step = "Context / layout";
        if (!setup3(context)) return FALSE;
        if (uma_test) {
            step = "Initial texture memory";
            if (!uma_size(i == 1 ? 2 * MEM_BYTES : MEM_BYTES)) return FALSE;
            grDisable(6);
        }
#endif
        BYTE initial[512];
        if (dither_test && !check_dither()) return FALSE;
        if (alpha_test && !check_alpha()) return FALSE;
#ifndef RS_GLIDE3
        if (mp_test && !check_mp()) return FALSE;
        if (clip_test && !check_clip(width,width*3/4)) return FALSE;
#endif
        // Other probes compare exact bit truncation, independent of the power-on matrix.
        grDitherMode(0);
        if (ordered_test && !check_ordered(width*3/4)) return FALSE;
#ifdef RS_GLIDE3
        if (stipple_test && !check_stipple()) return FALSE;
#endif
        if (stats_test || front_test || triple_test) grGlideGetState(initial);
        if (stats_test) {
            if (!check_pixel_stats()) return FALSE;
            grGlideSetState(initial);
        }
        if (triple_test) {
            if (!check_triple()) return FALSE;
            grGlideSetState(initial);
        }
        BOOL ok = (!scanout_test || check_scanout(i)) && (!gamma_test || check_gamma()) && scene() && scene();
        if (ok && front_test) {
            grGlideSetState(initial);
            ok = check_front();
        }
        if (ok && i == 2) hold_screen();
#ifdef RS_GLIDE3
        if (!grSstWinClose(context) || grSstWinClose(context) || grSelectContext(context)) return FALSE;
#else
        grSstWinClose();
#endif
        if (!ok) return FALSE;
    }
    return TRUE;
}

void start(void)
{
    for (const char *arg = GetCommandLineA(); *arg; ++arg) {
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/key")) key_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/restore")) restore_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/depth")) depth_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/gamma")) gamma_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/lod")) lod_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/detail")) detail_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/multibase")) multibase_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/fog")) fog_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ncc")) ncc_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/3df")) files_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/lfb")) lfb_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/aux16")) aux_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/pipe")) pipe_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/stats")) stats_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/scanout")) scanout_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/front")) front_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/triple")) triple_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/aa")) ordered_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/dither")) dither_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/alpha")) alpha_test = TRUE;
#ifndef RS_GLIDE3
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/clip")) clip_test = TRUE;
#endif
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/pair")) pair_test = key_test = TRUE;
#ifdef RS_GLIDE3
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/window")) window_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/winpipe")) window_test = window_pipe_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nowinpipe")) window_test = no_window_pipe = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/winpipe16")) window_test = window_pipe_test = window_desktop16 = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nowinpipe16")) window_test = no_window_pipe = window_desktop16 = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/winbuf")) window_test = window_buffer_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nowinbuf")) window_test = no_window_buffer = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/mirror")) mirror_test = pair_test = key_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/palette")) palette_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/pointcast")) pointcast_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/range")) range_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/texchroma")) texchroma_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/video")) video_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/blend16")) blend16_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/argb1555")) argb1555_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss8")) ss8_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss8a1")) ss_a1_test = ss8_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss8a8")) ss_a8_test = ss8_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss4")) ss4_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss4a1")) ss_a1_test = ss4_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss4a8")) ss_a8_test = ss4_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss2")) ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss2a1")) ss_a1_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/ss2a8")) ss_a8_test = ss_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/rgba")) rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/pixel")) pixel_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/prefog")) prefog_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/aux32")) aux32_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/pipe32")) pipe32_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/dxt")) dxt_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/fxt1")) fxt1_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/uma")) uma_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/big")) big_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/buffer")) buffer_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/buffer15")) buffer_test = buffer15_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/tall")) buffer_test = tall_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/notall")) buffer_test = no_tall_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nobuffer")) no_buffer_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/combine")) combine_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nocombine")) no_combine_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/stipple")) stipple_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/history")) history_test = scanout_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/history32")) history_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nohistory32")) no_history32 = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/stats32")) stats32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/raw32")) raw32_test = stats32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/noraw32")) no_raw32 = stats32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/rawz32")) rawz32_test = stats32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/norawz32")) no_rawz32 = stats32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nostats32")) no_stats32 = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/stipple32")) stipple32_test = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/nostipple32")) no_stipple32 = rgba_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/smooth")) smooth_test = TRUE;
#else
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/mp")) mp_test = TRUE;
        if (*arg == ' ' && !lstrcmpiA(arg + 1, "/legacy")) legacy_test = TRUE;
#endif
    }
    // A STATIC control repaints its background on WM_PAINT after a
    // mode change, overwriting the front buffer while the test waits.
#ifdef RS_GLIDE3
    static DEVMODEA previous_display = {.dmSize=sizeof previous_display}, desired = {.dmSize=sizeof desired};
    if (window_desktop16) {
        if (!EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &previous_display)) ExitProcess(3);
        unsigned i = 0;
        for (;;) {
            if (!EnumDisplaySettingsA(NULL, i++, &desired)) ExitProcess(4);
            if (desired.dmBitsPerPel == 16 && desired.dmPelsWidth == 1024 && desired.dmPelsHeight == 768) break;
        }
        if (ChangeDisplaySettingsA(&desired, CDS_TEST) != DISP_CHANGE_SUCCESSFUL ||
            ChangeDisplaySettingsA(&desired, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL) ExitProcess(5);
    }
#endif
    WNDCLASSA wc = {.lpfnWndProc = DefWindowProcA, .hInstance = GetModuleHandleA(NULL),
                    .lpszClassName = "RSGlideCheck"};
    if (!RegisterClassA(&wc)) ExitProcess(2);
    HWND window = CreateWindowExA(0, wc.lpszClassName, "NP2A-RS Glide", WS_POPUP | WS_VISIBLE,
                                  0, 0, 1024, 768, NULL, NULL, wc.hInstance, NULL);
    if (!window) ExitProcess(2);
#ifdef RS_GLIDE3
    if (window_test) MoveWindow(window, 149, 130, 384, 224, TRUE);
#endif
    UpdateWindow(window);
    grGlideInit();
    BOOL ok = test(window);
    grGlideShutdown();
    DestroyWindow(window);
#ifdef RS_GLIDE3
    if (window_desktop16 && ChangeDisplaySettingsA(&previous_display, 0) != DISP_CHANGE_SUCCESSFUL) ExitProcess(6);
#endif
    char message[256];
    if (restore_test) restore_result(message, ok);
    else
#ifdef RS_GLIDE3
    if (ok && window_buffer_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\nTexture in a Glide 3 window", frames, samples);
    else if (ok && window_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\nWindowed Glide 3", frames, samples);
    else if (ok && tall_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n1024 x 1024 texture and depth", frames, samples);
    else if (ok && no_tall_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\nTall targets rejected, small targets intact", frames, samples);
    else if (ok && buffer15_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\nARGB1555 texture and depth", frames, samples);
    else if (ok && buffer_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 texture buffers", frames, samples);
    else if (ok && pipe32_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 ARGB pipeline", frames, samples);
    else if (ok && aux32_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 AUX Z32", frames, samples);
    else if (ok && prefog_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 pre-fog RGB", frames, samples);
    else if (ok && pixel_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 D24S8 + blend", frames, samples);
    else if (ok && blend16_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\nRGB565 + ARGB1555 blend equations", frames, samples);
    else if (ok && ss_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 %ux %s", frames, samples,
                  ss8_test ? 8 : ss4_test ? 4 : 2,
                  ss_a8_test ? "ARGB8888" : ss_a1_test ? "ARGB1555" : "RGB565");
    else if (ok && argb1555_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 ARGB1555", frames, samples);
    else if (ok && rgba_test)
        wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 ARGB8888%s", frames, samples,
                  history_test ? " + history" : no_history32 ? " (no history)" :
                  rawz32_test ? " + raw AUX" : no_rawz32 ? " (staged AUX)" :
                  raw32_test ? " + raw locks" : no_raw32 ? " (no raw locks)" :
                  stats32_test ? " + counters" : no_stats32 ? " (no counters)" :
                  stipple32_test ? " + stipple" : no_stipple32 ? " (no stipple)" : "");
    else if (!ok && (stats32_test || stipple32_test) && *stats_error) lstrcpyA(message, stats_error);
    else if (!ok && (buffer_test || ss_test || argb1555_test || rgba_test || pixel_test || prefog_test || aux32_test || pipe32_test) && width && !missing_extension)
        wsprintfA(message, "FAIL  %s / %u wide / frame %u\r\n(%u, %u) expected %08x, got %08x",
                  step, width, frames + 1, failed_x, failed_y, wanted, actual);
    else
#endif
    if (ok) wsprintfA(message, "PASS  %u frames / %u pixels\r\n640, 800, 1024 RGB565", frames, samples);
#ifdef RS_GLIDE3
    else if (missing_extension)
        wsprintfA(message, "%s unavailable\r\nCheck the Glide DLL, RS-GPU driver and Mac app.", missing_extension);
#else
    else if (*precision_error) lstrcpyA(message, precision_error);
#endif
    else if (*stats_error) lstrcpyA(message, stats_error);
    else if (!width) wsprintfA(message, "FAIL  %s before opening the display", step);
    else wsprintfA(message, "FAIL  %s / %u wide / frame %u\r\n(%u, %u) expected %04x, got %04x",
                   step, width, frames + 1, failed_x, failed_y, wanted, actual);
    MessageBoxA(NULL, message, TITLE, MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
