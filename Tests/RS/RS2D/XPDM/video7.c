/* DirectDraw 7 packed overlay test. Use /step to inspect scanout at
 * each checkpoint. Locking the primary cannot show the overlay, so
 * compare the entire stored background independently of those images.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#include <windows.h>
#include <ddraw.h>

#define YUY2 MAKEFOURCC('Y', 'U', 'Y', '2')
#define UYVY MAKEFOURCC('U', 'Y', 'V', 'Y')
static HWND hwnd;
static IDirectDraw7 *dd;
static IDirectDrawSurface7 *primary, *overlay, *back;
static BOOL manual, advance;
static unsigned step, checks, bpp, bad;
static DWORD fourcc, caps, formats;
static char line[1536];

#define TRY(n, call)                                                                                       \
    do {                                                                                                   \
        step = (n);                                                                                        \
        HRESULT status = (call);                                                                           \
        if (FAILED(status)) return status;                                                                 \
    } while (0)

static DWORD pixel(DWORD rgb)
{
    return bpp == 32 ? rgb : ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
}

static HRESULT background(BOOL write)
{
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    HRESULT hr = IDirectDrawSurface7_Lock(primary, NULL, &d,
                                          DDLOCK_WAIT | (write ? DDLOCK_WRITEONLY : DDLOCK_READONLY), NULL);
    if (FAILED(hr)) return hr;
    if (!d.lpSurface || d.dwWidth != 640 || d.dwHeight != 480 || d.lPitch < (LONG)(640 * (bpp / 8)) ||
        d.ddpfPixelFormat.dwRGBBitCount != bpp ||
        d.ddpfPixelFormat.dwRBitMask != (bpp == 16 ? 0xf800u : 0xff0000u) ||
        d.ddpfPixelFormat.dwGBitMask != (bpp == 16 ? 0x7e0u : 0xff00u) ||
        d.ddpfPixelFormat.dwBBitMask != (bpp == 16 ? 31u : 255u)) {
        IDirectDrawSurface7_Unlock(primary, NULL);
        return E_UNEXPECTED;
    }
    bad = 0;
    for (unsigned y = 0; y < d.dwHeight; ++y) {
        BYTE *p = (BYTE *)d.lpSurface + y*d.lPitch;
        for (unsigned x = 0; x < d.dwWidth; ++x) {
            DWORD rgb = pixel(((x ^ y) & 32) ? 0xff00ff : 0x00ffff);
            if (write) {
                if (bpp == 16) ((WORD *)p)[x] = (WORD)rgb;
                else ((DWORD *)p)[x] = rgb;
            } else {
                DWORD value = bpp == 16 ? ((const WORD *)p)[x] : ((const DWORD *)p)[x] & 0xffffff;
                if (value != rgb) ++bad;
            }
        }
    }
    hr = IDirectDrawSurface7_Unlock(primary, NULL);
    if (FAILED(hr)) return hr;
    if (bad) return E_FAIL;
    if (!write) ++checks;
    return DD_OK;
}

// Four studio-range bars. Reverse them on the back buffer and
// alternate the two luma values on the bottom half of both surfaces.
static DWORD pair(unsigned x, unsigned y, BOOL reverse)
{
    static const BYTE bars[4][3] = {{81, 90, 240}, {145, 54, 34}, {41, 240, 110}, {235, 128, 128}};
    const BYTE *c = bars[reverse ? 3 - x/40 : x/40];
    DWORD lum = c[0] | ((y >= 34 ? 16u : (DWORD)c[0]) << 16);
    DWORD chroma = c[1] | ((DWORD)c[2] << 16);
    return fourcc == YUY2 ? lum | (chroma << 8) : (lum << 8) | chroma;
}

static HRESULT pixels(IDirectDrawSurface7 *s, BOOL reverse, BOOL write)
{
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    RECT part = {6, 7, 144, 87};
    RECT *area = write ? NULL : &part;
    HRESULT hr = IDirectDrawSurface7_Lock(s, area, &d,
                                          DDLOCK_WAIT | (write ? DDLOCK_WRITEONLY : DDLOCK_READONLY), NULL);
    if (FAILED(hr)) return hr;
    if (!d.lpSurface || d.lPitch < 320 || (d.lPitch & 3) ||
        !(d.ddpfPixelFormat.dwFlags & DDPF_FOURCC) || d.ddpfPixelFormat.dwFourCC != fourcc ||
        (write && (d.dwWidth != 160 || d.dwHeight != 96))) {
        IDirectDrawSurface7_Unlock(s, area);
        return E_UNEXPECTED;
    }
    if (write) part = (RECT){0, 0, 160, 96};
    bad = 0;
    for (LONG y = part.top; y < part.bottom; ++y) {
        DWORD *p = (DWORD *)((BYTE *)d.lpSurface + (y - part.top)*d.lPitch);
        for (LONG x = part.left; x < part.right; x += 2, ++p) {
            DWORD v = pair(x, y, reverse);
            if (write) *p = v;
            else if (*p != v) ++bad;
        }
    }
    hr = IDirectDrawSurface7_Unlock(s, area);
    if (FAILED(hr)) return hr;
    if (bad) return E_FAIL;
    return DD_OK;
}

static HRESULT observe(void)
{
    HRESULT hr = background(FALSE);
    if (FAILED(hr)) return hr;
    if (manual) {
        advance = FALSE;
        DWORD start = GetTickCount();
        while (!advance && GetTickCount() - start < 45000) {
            MSG msg;
            while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            Sleep(10);
        }
        if (!advance) return E_ABORT;
    }
    return DD_OK;
}

static HRESULT open_mode(void)
{
    TRY(1, DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL));
    TRY(2, IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE));
    TRY(3, IDirectDraw7_SetDisplayMode(dd, 640, 480, bpp, 0, 0));
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS;
    d.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_VIDEOMEMORY;
    TRY(4, IDirectDraw7_CreateSurface(dd, &d, &primary, NULL));
    TRY(5, background(TRUE));
    DDCAPS hw = {0};
    hw.dwSize = sizeof hw;
    TRY(6, IDirectDraw7_GetCaps(dd, &hw, NULL));
    caps = hw.dwCaps;
    DWORD required = DDCAPS_OVERLAY | DDCAPS_OVERLAYFOURCC | DDCAPS_OVERLAYSTRETCH;
    TRY(7, IDirectDraw7_GetFourCCCodes(dd, &formats, NULL));
    if ((caps & required) != required || !(hw.ddsCaps.dwCaps & DDSCAPS_OVERLAY) ||
        !hw.dwMaxVisibleOverlays || !(hw.dwCKeyCaps & DDCKEYCAPS_DESTOVERLAY) ||
        hw.dwMinOverlayStretch != 125 || hw.dwMaxOverlayStretch != 8000)
        return DDERR_NOOVERLAYHW;
    DWORD codes[128], count = 128;
    TRY(8, IDirectDraw7_GetFourCCCodes(dd, &count, codes));
    BOOL y = FALSE, u = FALSE;
    for (DWORD i = 0; i < count && i < 128; ++i) {
        if (codes[i] == YUY2) y = TRUE;
        if (codes[i] == UYVY) u = TRUE;
    }
    if (!y || !u) return DDERR_INVALIDPIXELFORMAT;
    return DD_OK;
}

static HRESULT probe(BOOL chain)
{
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = 160;
    d.dwHeight = 96;
    d.ddpfPixelFormat.dwSize = sizeof d.ddpfPixelFormat;
    d.ddpfPixelFormat.dwFlags = DDPF_FOURCC;
    d.ddpfPixelFormat.dwFourCC = fourcc;
    d.ddsCaps.dwCaps = DDSCAPS_OVERLAY | DDSCAPS_VIDEOMEMORY;
    if (chain) {
        d.dwFlags |= DDSD_BACKBUFFERCOUNT;
        d.dwBackBufferCount = 1;
        d.ddsCaps.dwCaps |= DDSCAPS_COMPLEX | DDSCAPS_FLIP;
    }
    TRY(10, IDirectDraw7_CreateSurface(dd, &d, &overlay, NULL));
    TRY(11, pixels(overlay, FALSE, TRUE));
    TRY(12, pixels(overlay, FALSE, FALSE));
    if (chain) {
        DDSCAPS2 target = {.dwCaps = DDSCAPS_BACKBUFFER};
        TRY(13, IDirectDrawSurface7_GetAttachedSurface(overlay, &target, &back));
        TRY(14, pixels(back, TRUE, TRUE));
        TRY(15, pixels(back, TRUE, FALSE));
    }
    RECT src = {3, 2, 131, 66}, dst = {36, 50, 292, 178};
    TRY(20, IDirectDrawSurface7_UpdateOverlay(overlay, &src, primary, &dst, DDOVER_SHOW, NULL));
    TRY(21, observe());
    TRY(22, IDirectDrawSurface7_SetOverlayPosition(overlay, 320, 128));
    LONG x = 0, y = 0;
    TRY(23, IDirectDrawSurface7_GetOverlayPosition(overlay, &x, &y));
    if (x != 320 || y != 128) return E_FAIL;
    TRY(24, observe());
    // Check the advertised limits and two intermediate ratios. Preserve
    // the odd source origin, which does not start a new chroma pair.
    static const struct { RECT crop, target; } scales[] = {
        {{3, 2, 131, 66}, {22, 30, 38, 38}},   // 1/8
        {{3, 2, 123, 62}, {91, 47, 115, 59}},  // 1/5
        {{3, 2, 99, 66}, {32, 48, 608, 432}},  // 6
        {{3, 2, 83, 58}, {0, 16, 640, 464}}    // 8
    };
    for (unsigned i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
        RECT crop = scales[i].crop, target = scales[i].target;
        TRY(60 + 2*i, IDirectDrawSurface7_UpdateOverlay(overlay, &crop, primary, &target, DDOVER_SHOW, NULL));
        TRY(61 + 2*i, observe());
    }
    DDOVERLAYFX fx = {0};
    fx.dwSize = sizeof fx;
    fx.dckDestColorkey.dwColorSpaceLowValue = fx.dckDestColorkey.dwColorSpaceHighValue = pixel(0xff00ff);
    dst = (RECT){148, 240, 348, 344};
    TRY(25, IDirectDrawSurface7_UpdateOverlay(overlay, &src, primary, &dst,
                                              DDOVER_SHOW | DDOVER_KEYDESTOVERRIDE, &fx));
    TRY(26, observe());
    DDCOLORKEY key = {pixel(0x00ffff), pixel(0x00ffff)};
    TRY(27, IDirectDrawSurface7_SetColorKey(primary, DDCKEY_DESTOVERLAY, &key));
    TRY(28, IDirectDrawSurface7_UpdateOverlay(overlay, &src, primary, &dst, DDOVER_SHOW | DDOVER_KEYDEST, NULL));
    TRY(29, observe());
    if (chain) {
        // Five exchanges leave the other image visible at checkpoint
        // 34. Check both NT5 surfaces after each request, even when
        // the runtime translates an explicit interval to a normal flip.
        static const DWORD policy[] = {0, DDFLIP_INTERVAL2, DDFLIP_INTERVAL3,
                                        DDFLIP_INTERVAL4, DDFLIP_NOVSYNC};
        for (unsigned i = 0; i < sizeof policy / sizeof *policy; ++i) {
            TRY(40 + 4*i, IDirectDrawSurface7_Flip(overlay, NULL, DDFLIP_WAIT | policy[i]));
            TRY(41 + 4*i, IDirectDrawSurface7_GetFlipStatus(overlay, DDGFS_ISFLIPDONE));
            TRY(42 + 4*i, pixels(overlay, !(i & 1), FALSE));
            TRY(43 + 4*i, pixels(back, i & 1, FALSE));
        }
        TRY(34, observe());
    }
    // The DirectDraw 7 method still takes the primary surface on hide.
    // Only the HAL callback can receive a missing destination.
    TRY(35, IDirectDrawSurface7_UpdateOverlay(overlay, NULL, primary, NULL, DDOVER_HIDE, NULL));
    TRY(36, observe());
    dst = (RECT){0, 0, 128, 64};
    TRY(37, IDirectDrawSurface7_UpdateOverlay(overlay, &src, primary, &dst, DDOVER_SHOW, NULL));
    TRY(38, observe());
    if (back) IDirectDrawSurface7_Release(back);
    back = NULL;
    IDirectDrawSurface7_Release(overlay);
    overlay = NULL;
    TRY(39, observe());
    return DD_OK;
}

static void close_mode(void)
{
    if (primary) IDirectDrawSurface7_Release(primary);
    if (dd) {
        IDirectDraw7_RestoreDisplayMode(dd);
        IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL);
        IDirectDraw7_Release(dd);
    }
    primary = NULL;
    dd = NULL;
}

static LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_RETURN && !(lp & (1L << 30))) advance = TRUE;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_SETCURSOR) {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcA(w, msg, wp, lp);
}
void start(void)
{
    WNDCLASSA wc = {
        .lpfnWndProc = procedure, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "Video7"};
    if (!RegisterClassA(&wc)) ExitProcess(2);
    hwnd = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "", WS_VISIBLE | WS_POPUP, 0, 0, 640, 480, NULL,
                           NULL, wc.hInstance, NULL);
    if (!hwnd) ExitProcess(2);
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);
    for (const char *a = GetCommandLineA(); *a; ++a)
        if (*a == '/' && a[1] == 's' && a[2] == 't' && a[3] == 'e' && a[4] == 'p' &&
            (!a[5] || a[5] == ' ')) manual = TRUE;
    unsigned runs = 0, errors = 0;
    char *p = line;
    for (bpp = 16; bpp <= 32; bpp += 16) {
        caps = formats = 0;
        HRESULT opened = open_mode();
        for (unsigned i = 0; i < 4; ++i) {
            fourcc = (i & 2) ? UYVY : YUY2;
            BOOL chain = i & 1;
            ++runs;
            HRESULT hr = opened;
            if (SUCCEEDED(hr)) hr = probe(chain);
            if (back) IDirectDrawSurface7_Release(back);
            if (overlay) IDirectDrawSurface7_Release(overlay);
            overlay = back = NULL;
            if (FAILED(hr)) {
                ++errors;
                p += wsprintfA(p, "%u %s %u step %u %08lX  bad %u  caps %08lX formats %lu\n",
                               bpp, (i & 2) ? "UYVY" : "YUY2", chain + 1, step, (DWORD)hr, bad, caps, formats);
            }
        }
        close_mode();
    }
    wsprintfA(p, "%u of %u cases passed, %u background checks", runs - errors, runs, checks);
    DestroyWindow(hwnd);
    MessageBoxA(NULL, line, errors ? "DirectDraw 7 Overlay FAILED" : "DirectDraw 7 Overlay OK", MB_OK);
    ExitProcess(errors != 0);
}
