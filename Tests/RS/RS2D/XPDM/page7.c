/* Check the page seen by the CPU and the D3D7 device before and
 * after a flip, including a direct render to the visible page.
 * One 640x480 display per pixel format. The test uses the system
 * runtime and its HAL, without reading any private driver state.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

int _fltused = 0;
static HWND hwnd;
static IDirectDraw7 *dd;
static IDirect3D7 *d3;
static IDirectDrawSurface7 *primary, *back, *z;
static IDirect3DDevice7 *device;
static unsigned step, checks, bpp, bad, expected, actual;
static char line[768];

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

static HRESULT pixels(IDirectDrawSurface7 *s, DWORD rgb, BOOL write)
{
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    HRESULT hr = IDirectDrawSurface7_Lock(s, NULL, &d,
                                          DDLOCK_WAIT | (write ? DDLOCK_WRITEONLY : DDLOCK_READONLY), NULL);
    if (FAILED(hr)) return hr;
    if (!d.lpSurface || d.dwWidth != 640 || d.dwHeight != 480 || d.lPitch < (LONG)(640 * (bpp / 8)) ||
        d.ddpfPixelFormat.dwRGBBitCount != bpp ||
        d.ddpfPixelFormat.dwRBitMask != (bpp == 16 ? 0xf800u : 0xff0000u) ||
        d.ddpfPixelFormat.dwGBitMask != (bpp == 16 ? 0x7e0u : 0xff00u) ||
        d.ddpfPixelFormat.dwBBitMask != (bpp == 16 ? 31u : 255u)) {
        IDirectDrawSurface7_Unlock(s, NULL);
        return E_UNEXPECTED;
    }
    expected = pixel(rgb);
    bad = 0;
    for (unsigned y = 0; y < d.dwHeight; y++) {
        BYTE *p = (BYTE *)d.lpSurface + y * d.lPitch;
        if (write) {
            if (bpp == 16) {
                for (unsigned x = 0; x < d.dwWidth; x++)
                    ((WORD *)p)[x] = (WORD)expected;
            } else {
                for (unsigned x = 0; x < d.dwWidth; x++)
                    ((DWORD *)p)[x] = expected;
            }
            continue;
        }
        for (unsigned x = 0; x < d.dwWidth; x++) {
            DWORD got = bpp == 16 ? ((const WORD *)p)[x] : ((const DWORD *)p)[x] & 0xffffff;
            if (got != expected) {
                if (!bad) actual = got;
                ++bad;
            }
        }
    }
    hr = IDirectDrawSurface7_Unlock(s, NULL);
    if (FAILED(hr)) return hr;
    if (bad) return E_FAIL;
    if (!write) checks++;
    return DD_OK;
}

static HRESULT verify(IDirectDrawSurface7 *s, DWORD rgb)
{
    return pixels(s, rgb, FALSE);
}

static HRESULT clear7(DWORD rgb, BOOL depth)
{
    HRESULT hr = IDirect3DDevice7_BeginScene(device);
    if (FAILED(hr)) return hr;
    hr = IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET | (depth ? D3DCLEAR_ZBUFFER : 0),
                                0xff000000u | rgb, 1.0f, 0);
    HRESULT end = IDirect3DDevice7_EndScene(device);
    return FAILED(hr) ? hr : end;
}

static HRESULT open_mode(void)
{
    TRY(1, DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL));
    TRY(2, IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE));
    TRY(3, IDirectDraw7_SetDisplayMode(dd, 640, 480, bpp, 0, 0));
    TRY(4, IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3));
    return DD_OK;
}

static HRESULT create_chain(unsigned backs, BOOL render)
{
    DDSURFACEDESC2 chain = {0};
    chain.dwSize = sizeof chain;
    chain.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    chain.dwBackBufferCount = backs;
    chain.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_VIDEOMEMORY;
    if (render) chain.ddsCaps.dwCaps |= DDSCAPS_3DDEVICE;
    TRY(5, IDirectDraw7_CreateSurface(dd, &chain, &primary, NULL));
    DDSCAPS2 find = {.dwCaps = DDSCAPS_BACKBUFFER};
    TRY(6, IDirectDrawSurface7_GetAttachedSurface(primary, &find, &back));
    return DD_OK;
}

// A successful Flip must change the visible page even after an
// explicit trip through GDI. Write every page before checking it.
// Keep this independent of the device's render target bookkeeping.
static HRESULT gdi_cycle(unsigned backs)
{
    HRESULT hr = create_chain(backs, FALSE);
    if (FAILED(hr)) return hr;
    TRY(101, pixels(primary, 0xff0000, TRUE));
    TRY(102, pixels(back, 0x00ff00, TRUE));
    TRY(103, verify(primary, 0xff0000));
    TRY(104, verify(back, 0x00ff00));
    TRY(105, IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT));
    TRY(106, verify(primary, 0x00ff00));
    TRY(107, IDirectDraw7_FlipToGDISurface(dd));
    IDirectDrawSurface7 *gdi = NULL;
    TRY(108, IDirectDraw7_GetGDISurface(dd, &gdi));
    if (!gdi) return E_UNEXPECTED;
    hr = pixels(gdi, 0x0000ff, TRUE);
    IDirectDrawSurface7_Release(gdi);
    TRY(109, hr);
    TRY(110, verify(primary, 0x0000ff));
    TRY(111, pixels(back, 0xffff00, TRUE));
    TRY(112, verify(primary, 0x0000ff));
    TRY(113, verify(back, 0xffff00));
    TRY(114, IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT));
    TRY(115, verify(primary, 0xffff00));
    return DD_OK;
}

static HRESULT probe(unsigned backs, unsigned start)
{
    static const DWORD colors[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0x00ffff, 0xff00ff};
    HRESULT hr = create_chain(backs, TRUE);
    if (FAILED(hr)) return hr;
    DDSURFACEDESC2 depth = {0};
    depth.dwSize = sizeof depth;
    depth.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    depth.dwWidth = 640;
    depth.dwHeight = 480;
    depth.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    depth.ddpfPixelFormat.dwSize = sizeof depth.ddpfPixelFormat;
    depth.ddpfPixelFormat.dwFlags = DDPF_ZBUFFER;
    depth.ddpfPixelFormat.dwZBufferBitDepth = 16;
    depth.ddpfPixelFormat.dwZBitMask = 0xffff;
    TRY(7, IDirectDraw7_CreateSurface(dd, &depth, &z, NULL));
    TRY(8, IDirectDrawSurface7_AddAttachedSurface(back, z));
    TRY(9, IDirect3D7_CreateDevice(d3, &IID_IDirect3DHALDevice, back, &device));
    for (unsigned i = 0; i < start; i++)
        TRY(10, IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT));
    D3DVIEWPORT7 view = {0, 0, 640, 480, 0, 1};
    TRY(11, IDirect3DDevice7_SetViewport(device, &view));
    TRY(12, IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    TRY(13, IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
    // Lock both pages before the next flip. Clearing one must not change
    // the other. This also checks that the CPU sees the HAL's writes.
    DWORD passes = 0;
    for (unsigned i = 0; i < 6; i++) {
        TRY(20 + i * 10, clear7(colors[i], TRUE));
        TRY(21 + i * 10, IDirect3DDevice7_ValidateDevice(device, &passes));
        TRY(22 + i * 10, verify(back, colors[i]));
        if (i) TRY(23 + i * 10, verify(primary, colors[i - 1]));
        TRY(24 + i * 10, IDirectDrawSurface7_Flip(primary, NULL, DDFLIP_WAIT));
        TRY(25 + i * 10, verify(primary, colors[i]));
    }
    // Avoid relying on the previous contents of a discarded back.
    // The Z attachment belongs to the back, so clear only RGB in front.
    TRY(80, clear7(colors[2], TRUE));
    TRY(81, verify(back, colors[2]));
    TRY(82, IDirect3DDevice7_SetRenderTarget(device, primary, 0));
    TRY(83, clear7(colors[3], FALSE));
    TRY(84, verify(primary, colors[3]));
    TRY(85, verify(back, colors[2]));
    TRY(86, IDirect3DDevice7_SetRenderTarget(device, back, 0));
    TRY(87, clear7(colors[4], TRUE));
    TRY(88, verify(primary, colors[3]));
    TRY(89, verify(back, colors[4]));
    step = 0;
    return DD_OK;
}

static void release_pages(void)
{
    if (device) IDirect3DDevice7_Release(device);
    if (z) IDirectDrawSurface7_Release(z);
    if (back) IDirectDrawSurface7_Release(back);
    if (primary) IDirectDrawSurface7_Release(primary);
    device = NULL;
    z = back = primary = NULL;
}

static void close_mode(void)
{
    if (d3) IDirect3D7_Release(d3);
    if (dd) {
        IDirectDraw7_RestoreDisplayMode(dd);
        IDirectDraw7_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL);
        IDirectDraw7_Release(dd);
    }
    d3 = NULL;
    dd = NULL;
}

static LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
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
        .lpfnWndProc = procedure, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "Page7"};
    if (!RegisterClassA(&wc)) ExitProcess(2);
    hwnd = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "", WS_VISIBLE | WS_POPUP, 0, 0, 640, 480, NULL,
                           NULL, wc.hInstance, NULL);
    if (!hwnd) ExitProcess(2);
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);
    unsigned runs = 0, errors = 0, passed = 0;
    char *p = line;
    for (bpp = 16; bpp <= 32; bpp += 16) {
        HRESULT opened = open_mode();
        for (unsigned backs = 1; backs <= 3; ++backs) {
            // First exercise GDI, then recreate the surfaces and include
            // every rotation and a full circuit before the first Clear.
            for (int initial = -1; initial <= (int)backs + 1; ++initial) {
                checks = bad = expected = actual = 0;
                MSG msg;
                while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageA(&msg);
                }
                HRESULT hr = opened;
                if (SUCCEEDED(hr)) hr = initial < 0 ? gdi_cycle(backs) : probe(backs, (unsigned)initial);
                release_pages();
                ++runs;
                passed += checks;
                if (FAILED(hr) && ++errors <= 4) {
                    p += wsprintfA(p, "%u bpp, %u pages, ", bpp, backs + 1);
                    if (initial < 0)
                        p += wsprintfA(p, "GDI");
                    else
                        p += wsprintfA(p, "%d flips", initial);
                    p += wsprintfA(p, " step %u, %08lX", step, (DWORD)hr);
                    if (bad) p += wsprintfA(p, "  %u pixels %06X/%06X", bad, actual, expected);
                    *p++ = '\n';
                }
            }
        }
        close_mode();
    }
    wsprintfA(p, "%u of %u cases passed, %u full page checks", runs - errors, runs, passed);
    DestroyWindow(hwnd);
    MessageBoxA(NULL, line, errors ? "D3D7 Page check FAILED" : "D3D7 Page check OK", MB_OK);
    ExitProcess(errors != 0);
}
