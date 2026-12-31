/* Win32 caller for the original, handle-free Glide 2.1 interface.
 * Independent pixel values; no adapter state or D3D entry points.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "layout.h"
int _fltused;

#define API(result, name, ...) __declspec(dllimport) result WINAPI name(__VA_ARGS__)
API(void, grGlideInit, void);
API(void, grGlideShutdown, void);
API(void, grGlideGetVersion, char *);
API(void, grGlideGetState, void *);
API(void, grGlideSetState, const void *);
API(void, grFogMode, unsigned);
API(void, grFogColorValue, DWORD);
API(void, grFogTable, const BYTE *);
API(void, grSstSelect, int);
API(BOOL, grSstQueryHardware, void *);
API(BOOL, grSstOpen, unsigned, unsigned, unsigned, unsigned, unsigned, int);
API(unsigned, grSstScreenWidth, void);
API(unsigned, grSstScreenHeight, void);
API(void, grSstClose, void);
API(void, grSstIdle, void);
API(void, grSstPerfStats, DWORD *);
API(void, grSstResetPerfStats, void);
API(void, grSstPassthruMode, unsigned);
API(void, grBufferClear, DWORD, BYTE, unsigned);
API(void, grBufferSwap, int);
API(void, grClipWindow, unsigned, unsigned, unsigned, unsigned);
API(void, grSstOrigin, unsigned);
API(void, guDrawTriangleWithClip, const Vertex2 *, const Vertex2 *, const Vertex2 *);
API(void, grColorMask, BOOL, BOOL);
API(void, grDrawTriangle, const void *, const void *, const void *);
API(void, guColorCombineFunction, unsigned);
API(void, guAlphaSource, unsigned);
API(void, grConstantColorValue, DWORD);
API(void, grConstantColorValue4, float, float, float, float);
API(void, grDrawPlanarPolygon, int, const int *, const Vertex2 *);
API(void, grTexCombine, unsigned, unsigned, unsigned, unsigned, unsigned, BOOL, BOOL);
API(void, guTexCombineFunction, unsigned, unsigned);
API(void, grAlphaTestFunction, unsigned);
API(void, grAlphaControlsITRGBLighting, BOOL);
API(void, grAlphaTestReferenceValue, BYTE);
API(void, grTexDownloadMipMap, unsigned, unsigned, unsigned, const Texture2 *);
API(void, grTexSource, unsigned, unsigned, unsigned, const Texture2 *);
API(void, grTexMultibase, unsigned, BOOL);
API(void, grTexMultibaseAddress, unsigned, unsigned, unsigned, unsigned, const Texture2 *);
API(void, grTexCombineFunction, unsigned, unsigned);
API(void, grTexNCCTable, unsigned, unsigned);
API(void, grTexDownloadTable, unsigned, unsigned, const void *);
API(void, grAlphaBlendFunction, unsigned, unsigned, unsigned, unsigned);
API(void, grLfbBegin, void);
API(void, grLfbEnd, void);
API(void *, grLfbGetReadPtr, unsigned);
API(void *, grLfbGetWritePtr, unsigned);
API(void, grLfbConstantAlpha, BYTE);
API(void, grLfbWriteMode, unsigned);
API(void, grLfbOrigin, unsigned);
API(void, grLfbBypassMode, unsigned);
API(void, guFbWriteRegion, int, int, int, int, const void *, int);
API(void, guFbReadRegion, int, int, int, int, void *, int);
#include "check-fpu.inc"
#include "check-files.inc"
#include "check-handles.inc"

enum { X = 16, Y = 24, N = 32, W = 8 * N, STRIDE = 1024 };
static WORD block[N][N+3], image[N][W+1];
static BYTE saved[512];
static unsigned samples, stage, frames, px, py, actual;
static BOOL live, fog_test, smooth_test, stats_test;

#include "check-smooth.inc"
#define CHECK_EARLY
#include "check-ordered.inc"
#include "check-dither.inc"
#include "check-alpha.inc"
#include "check-clip.inc"
#include "check-mp.inc"

static BOOL read_stripes(unsigned page)
{
    if (!grLfbGetReadPtr(page)) return FALSE;
    for (unsigned j = 0; j < N; ++j) for (unsigned i = 0; i < W; ++i)
        image[j][i] = 0;
    guFbReadRegion(X, Y+2*N, W, N, image, sizeof image[0]);
    for (py = 0; py < N; ++py) for (px = 0; px < W; ++px) {
        actual = image[py][px];
        if (actual != stripe(px, py)) return FALSE;
        ++samples;
    }
    return TRUE;
}
static const WORD colors[] = {0xf800,0x07e0,0x001f,0xffff,0x07ff,0xf81f,0xffe0,0xc007};

static BOOL pixels(const volatile WORD *p, int stride, unsigned w, unsigned plane)
{
    if (!p) return FALSE;
    for (py = 0; py < N; ++py) {
        for (px = 0; px < w; ++px) {
            actual = p[px];
            ++samples;
            unsigned wanted = plane ? plane : colors[px/N];
            if (fog_test && !plane && px < N) {
                unsigned pos = 0, q = 63 - 2*px;
                while (q < 32) { q <<= 1; pos += 32; }
                unsigned f = (pos + 64 - q) * 7 / 2;
                if (f > 252) f = 252;
                unsigned r = frames == 2 ? 0 : 254 - f;
                unsigned b = frames == 1 ? 0 : f;
                wanted = (r >> 3) << 11 | (b >> 3);
            }
            if (actual != wanted) return FALSE;
        }
        if (py + 1 < N) p += stride;
    }
    return TRUE;
}

static BOOL square(void)
{
    static Vertex2 p[4];
    unsigned variant = frames % 6;
    WORD texel = variant < 2 ? 0xfc00 : variant == 2 ? 0x7fff : 0x80ff;
    Texture2 map = {8, 8, 3, variant < 2 ? ARGB1555 : AI88, &texel};
    if (!variant && files_test) {
        if (!file_texture(sample)) return FALSE;
    } else if (!variant) {
        DWORD table[28] = {0};
        // Y[5]=0. The red component of Q[2] is +255.
        table[16+10] = 255u << 18;
        grTexDownloadTable(0, 1, table);
        grTexNCCTable(0, 1);
        texel = 0xff52;
        map.format = frames ? AYIQ8422 : YIQ422;
    }
    if (variant || !files_test) {
        // Exercise 2.1's tail register on the alpha test. The primary
        // address has the opposite texture alpha.
        if (variant == 2) {
            grTexMultibase(0, TRUE);
            grTexMultibaseAddress(0, 3, 0x4000, 3, &map);
            grTexDownloadMipMap(0, 0x4000, 3, &map);
            texel ^= 0xff00;
        }
        grTexDownloadMipMap(0, 0, 3, &map);
        grTexSource(0, 0, 3, &map);
    }
    if (variant == 1) grConstantColorValue4(0, 255, 0, 0);
    guColorCombineFunction(variant == 1 ? 7 : !variant ? 4 : 6);
    guAlphaSource(variant == 1 ? 3 : 1);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    grTexCombineFunction(0, 0);
    guTexCombineFunction(0, 1);
    if (variant >= 2) {
        // Alpha 127 selects red from the vertices, 128 selects the
        // constant red instead. Inversion or disabling it selects red
        // from the vertices again. The alpha test still uses vertex A.
        grConstantColorValue(variant == 3 ? 0xffff0000 : 0xff00ff00);
        if (variant == 4) grTexCombine(0, 1, 0, 1, 0, FALSE, TRUE);
        grAlphaControlsITRGBLighting(TRUE);
        grGlideGetState(saved);
        grAlphaControlsITRGBLighting(FALSE);
        if (variant != 5) grGlideSetState(saved);
    }
    for (unsigned i = 0; i < 4; ++i) {
        p[i].x = (float)(X + (i & 1) * N);
        p[i].y = (float)(Y + (i >> 1) * N);
        p[i].a = 255;
        p[i].r = variant < 2 || variant == 3 ? 0 : 255;
        p[i].g = 255 - p[i].r;
        p[i].oow = p[i].uv[0].q = 1;
        if (fog_test && (i & 1)) p[i].oow = 0;
    }
    if (fog_test) {
        BYTE table[64];
        for (unsigned i = 0; i < 64; ++i) table[i] = i < 9 ? (BYTE)(28*i) : 252;
        grFogTable(table);
        grFogColorValue(0xff0000ff);
        grFogMode(variant == 1 ? 0x202 : variant == 2 ? 0x102 : 2);
    }
    if (variant == 1) {
        static const int fan[] = {0,1,3,2};
        grDrawPlanarPolygon(4, fan, p);
    } else {
        grDrawTriangle(p, p+1, p+2);
        grDrawTriangle(p+2, p+1, p+3);
    }
    if (fog_test) grFogMode(0);
    grAlphaControlsITRGBLighting(FALSE);
    grAlphaTestFunction(7);
    return TRUE;
}

static BOOL scene(unsigned width, unsigned height, BOOL triple)
{
    stage = 2;
    if (grSstScreenWidth() != width || grSstScreenHeight() != height ||
        grLfbGetReadPtr(6) || grLfbGetWritePtr(~0u)) return FALSE;
    grSstPassthruMode(1);
    if (stats_test) grSstResetPerfStats();
    grBufferClear(0, 0, 65535);
    if (!square()) return FALSE;
    if (stats_test) {
        stage = 9;
        DWORD counts[5] = {~0u};
        grSstPerfStats(counts);
        if (counts[0] != N*N || counts[1] || counts[2] || counts[3] ||
            counts[4] != width*height + N*N) return FALSE;
        grSstResetPerfStats();
        grSstPerfStats(counts);
        for (unsigned i = 0; i < 5; ++i) if (counts[i]) return FALSE;
    }
    grSstIdle();

    // Obtain the write address before Begin and keep using it after
    // changing the origin, write size and physical page.
    stage = 3;
    grLfbBypassMode(1);
    grColorMask(FALSE, FALSE);
    grClipWindow(0, 0, X, Y);
    grLfbWriteMode(5);
    grLfbOrigin(1);
    grGlideGetState(saved);
    grLfbOrigin(0);
    grLfbWriteMode(0);
    grLfbBypassMode(0);
    grGlideSetState(saved);
    volatile DWORD *wide = grLfbGetWritePtr(BACK);
    if (!wide) return FALSE;
    const volatile WORD *read = live ? grLfbGetReadPtr(BACK) : NULL;
    if (live && (!read || (const volatile void *)read == (const volatile void *)wide)) return FALSE;
    grLfbBegin();
    for (unsigned j = 0; j < N; ++j) for (unsigned i = 0; i < N; ++i)
        wide[(height-1-Y-j) * STRIDE + X + N + i] = 0xff00ff00;
    if (live && !pixels(read + (height-Y-N)*STRIDE + X+N, STRIDE, N, 0x07e0)) return FALSE;
    grLfbEnd();

    stage = 4;
    grLfbOrigin(0);
    grLfbWriteMode(1);
    for (unsigned j = 0; j < N; ++j)
        for (unsigned i = 0; i < N; ++i) block[j][i] = 31;
    grLfbBegin();
    guFbWriteRegion(X+2*N, Y, N, N, block[N-1], -(int)sizeof block[0]);
    grLfbWriteMode(2);
    volatile WORD *words = grLfbGetWritePtr(BACK);
    if ((void *)words != (void *)wide) return FALSE;
    for (unsigned j = 0; j < N; ++j)
        for (unsigned i = 0; i < N; ++i) words[(Y+j)*STRIDE + X+3*N+i] = 0xffff;
    grLfbWriteMode(0);
    for (unsigned j = 0; j < N; ++j) for (unsigned i = 0; i < N; ++i) {
        unsigned at = (Y+j)*STRIDE + X+i;
        words[at+4*N] = 0x07ff;
        words[at+5*N] = 0xf81f;
        words[at+6*N] = 0xffe0;
        words[at+7*N] = 0x001f;
    }
    guFbWriteRegion(-1, Y, N, N, block, sizeof block[0]);
    guFbWriteRegion(X, Y, N, N, block, 1);
    guFbWriteRegion(X, Y, N, N, block, (-2147483647 - 1));
    if (live && (!pixels(read + Y*STRIDE + X+2*N, STRIDE, N, 31) ||
                 !pixels(read + Y*STRIDE + X+3*N, STRIDE, N, 0xffff))) return FALSE;
    grLfbEnd();

    // Depth on a double buffered context, the spare page on a triple.
    stage = 5;
    grLfbBegin();
    if (!triple) grLfbWriteMode(15);
    words = grLfbGetWritePtr(2);
    if (!words) return FALSE;
    if (live && grLfbGetReadPtr(triple ? 5 : 3) != read) return FALSE;
    for (unsigned j = 0; j < N; ++j)
        for (unsigned i = 0; i < N; ++i) words[(Y+j)*STRIDE + X+i] = 0x6855;
    if (!live) read = grLfbGetReadPtr(triple ? 5 : 3);
    if (!read || !pixels(read + Y*STRIDE + X, STRIDE, N, 0x6855)) return FALSE;
    if (live) {
        // Keep reading the third page. A combined colour+depth store
        // writes the depth plane. A colour-only store leaves it alone.
        unsigned at = Y*STRIDE + X;
        if (!triple) grLfbWriteMode(12);
        if (grLfbGetWritePtr(BACK) != wide) return FALSE;
        if (triple) words[at] = 0xf800;
        else wide[at] = 0x1357f800;
        actual = read[at];
        ++samples;
        if (actual != (triple ? 0x6855 : 0x1357)) return FALSE;
    }
    grLfbEnd();

    // Repeating an identical store must result in a second blend.
    stage = 6;
    grColorMask(TRUE, FALSE);
    grClipWindow(X + 7*N, Y, X + W, Y + N);
    grLfbBypassMode(0);
    grLfbWriteMode(0);
    grLfbConstantAlpha(128);
    grAlphaBlendFunction(1, 5, 4, 0);
    words = grLfbGetWritePtr(BACK);
    if (!words) return FALSE;
    if (live && grLfbGetReadPtr(BACK) != read) return FALSE;
    grLfbBegin();
    for (unsigned j = 0; j < N; ++j) for (unsigned i = 0; i < N; ++i) {
        unsigned at = (Y+j)*STRIDE + X+i;
        words[at] = 0;
        words[at+7*N] = 0xf800;
        if (live && (read[at] != 0xf800 || read[at+7*N] != 0x800f)) return FALSE;
        words[at+7*N] = 0xf800;
        if (live) {
            actual = read[at+7*N];
            samples += 3;
            if (actual != 0xc007) return FALSE;
        }
    }
    grLfbEnd();
    read = grLfbGetReadPtr(BACK);
    grLfbBegin();
    if (!read || !pixels(read + Y*STRIDE + X, STRIDE, W, 0)) return FALSE;
    grLfbEnd();
    if (smooth_test) {
        grLfbBypassMode(1);
        for (unsigned j = 0; j < N; ++j) for (unsigned i = 0; i < W; ++i)
            image[j][i] = stripe(i, j);
        guFbWriteRegion(X, Y+2*N, W, N, image, sizeof image[0]);
        if (!read_stripes(BACK)) return FALSE;
    }
    grBufferSwap(1);

    stage = 7;
    if (!grLfbGetReadPtr(FRONT)) return FALSE;
    for (unsigned j = 0; j < N; ++j) image[j][W] = 0x5aab;
    guFbReadRegion(X, Y, W, N, image[N-1], -(int)sizeof image[0]);
    if (!pixels(image[N-1], -W-1, W, 0)) return FALSE;
    for (unsigned j = 0; j < N; ++j) if (image[j][W] != 0x5aab) return FALSE;
    if (smooth_test && !read_stripes(FRONT)) return FALSE;
    ++frames;
    return TRUE;
}

#include "check-restore.inc"

static BOOL test(void)
{
    static int boards[128];
    // Keep the expectations separate from the driver and DLL tables.
    static const unsigned modes[][3] = {
        {7,640,480}, {8,800,600}, {12,1024,768},
        {3,512,384}, {0,320,200}, {1,320,240}, {2,400,256},
        {4,640,200}, {5,640,350}, {6,640,400}, {9,960,720},
        {10,856,480}, {11,512,256}, {15,400,300}
    };
    unsigned count = 3;
    for (const char *p = GetCommandLineA(); *p; ++p)
        if (*p == ' ' && !lstrcmpiA(p + 1, "/modes")) count = sizeof modes / sizeof modes[0];
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/restore")) restore_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/3df")) files_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/read")) live = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/stats")) stats_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/fog")) fog_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/smooth")) smooth_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/aa")) ordered_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/dither")) dither_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/alpha")) alpha_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/clip")) clip_test = TRUE;
        else if (*p == ' ' && !lstrcmpiA(p + 1, "/mp")) mp_test = TRUE;
    if (files_test && !load_samples()) return FALSE;
    char version[80];
    grGlideGetVersion(version);
    if (version[0] != '2' || !grSstQueryHardware(boards) || !boards[0]) return FALSE;
    if (ordered_test) {
        stage = 52;
        if (!check_callback()) return FALSE;
    }
    grSstSelect(0);
    if (restore_test) return check_restore(NULL);
    if (grSstOpen(7,0,0,0,0,1) || grSstOpen(7,0,0,0,0,4)) return FALSE;
    HWND window = NULL;
    for (unsigned i = 0; i < count * 2; ++i) {
        if (i == count) {
            WNDCLASSA wc = {.lpfnWndProc = DefWindowProcA, .hInstance = GetModuleHandleA(NULL),
                            .lpszClassName = "Glide21Test"};
            if (!RegisterClassA(&wc)) return FALSE;
            window = CreateWindowExA(0, wc.lpszClassName, "RS Glide 2.1", WS_POPUP | WS_VISIBLE,
                                     0, 0, 1024, 768, NULL, NULL, wc.hInstance, NULL);
            if (!window) return FALSE;
            UpdateWindow(window);
        }
        // Finish at 1024x768 in both tests.
        unsigned index = (i + 3) % count;
        stage = 1;
        if (!grSstOpen(modes[index][0], 0, 0, 0, (fog_test || dither_test || alpha_test || clip_test || mp_test) ? 0 : i & 1, window ? 3 : 2)) return FALSE;
        if (!check_precision()) return FALSE;
        if (mp_test && !window && !check_mp()) return FALSE;
        if (dither_test && !window && !check_dither()) return FALSE;
        if (alpha_test && !window && !check_alpha()) return FALSE;
        if (clip_test && !window && !check_clip(modes[index][1],modes[index][2])) return FALSE;
        grDitherMode(0);
        if (ordered_test && !window && !check_ordered(modes[index][2])) return FALSE;
        if (!scene(modes[index][1], modes[index][2], !!window)) return FALSE;
#ifdef RS_GLIDE_HOLD
        if (i + 1 == count * 2) {
            MSG msg;
            while (GetMessageA(&msg, NULL, 0, 0) > 0 && msg.message != WM_CLOSE &&
                   !(msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE))
                DispatchMessageA(&msg);
        }
#endif
        stage = 8;
        grSstClose();
        if (grSstScreenWidth() || grLfbGetWritePtr(BACK) || (window && !IsWindow(window))) return FALSE;
    }
    DestroyWindow(window);
    return TRUE;
}

void start(void)
{
    grGlideInit();
    BOOL ok = test();
    grGlideShutdown();
    char text[200];
    if (restore_test) restore_result(text, ok);
    else if (ok) wsprintfA(text, "PASS  %u frames / %u pixels\r\n%u RGB565 modes", frames, samples, frames / 2);
    else if (*precision_error) lstrcpyA(text, precision_error);
    else wsprintfA(text, "FAIL %u / %u at %u,%u = %04x", frames, stage, px, py, actual);
    MessageBoxA(NULL, text, "RS Glide 2.1", MB_OK);
    ExitProcess(ok ? 0 : 1);
}
