/* A normal DirectDraw and Direct3D 7 test application. This file does
 * not know the private RS3D device interface. Reports go to the test
 * host, with no replacement system DLL or in-process API shim.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../../Mouse/trial.h"
#include "../../Voodoo2/directx.h"

int _fltused = 0;
enum { DEMO_X = 640, DEMO_Y = 480, CUBES = 81, TRIS = 6 * CUBES };
static DXVertex shape[TRIS * 3];
static ULONG count;
static float wave(DWORD phase)
{
    LONG p = (LONG)(phase & 127) - 64;
    return p * (64 - (p > 0 ? p : -p)) * (1.f / 1024);
}
static DXVertex vert(int x, int y, DWORD color)
{
    DXVertex v = {(float)x, (float)y, 0.25f, 1.f, color};
    return v;
}
static void quad(DXVertex a, DXVertex b, DXVertex c, DXVertex d)
{
    shape[count++] = a;
    shape[count++] = b;
    shape[count++] = c;
    shape[count++] = a;
    shape[count++] = c;
    shape[count++] = d;
}
static unsigned blend(unsigned c, unsigned e, unsigned a)
{
    unsigned d = 0xff000000u;
    for (unsigned k = 0; k < 24; k += 8)
        d |= ((((c >> k) & 255) * (256 - a) + ((e >> k) & 255) * a) >> 8) << k;
    return d;
}
static void cubes(unsigned frame)
{
    count = 0;
    for (unsigned diag = 0; diag <= 16; diag++) {
        for (int i = 0; i < 9; i++) {
            int j = (int)diag - i;
            if (j < 0 || j > 8) continue;
            unsigned k = (i - 4) * (i - 4) + (j - 4) * (j - 4);
            unsigned z = 68 + (int)(wave((int)frame * 3 - (int)k * 5) * 50);
            int x = 320 + (i - j) * 33, y = 161 + diag * 17;
            unsigned a = blend(0x57f4dc, 0x7257fa, (k * 7 + diag * 6) % 256);
            if (z > 87) a = blend(a, 0xffbb45, (z - 87) * 8);
            DWORD l = blend(a, 0x061537, 65), r = blend(a, 0x071036, 150);
            int t = y - (int)z;
            quad(vert(x - 30, t, l), vert(x, t + 15, l), vert(x, y + 15, 0xff121b54),
                 vert(x - 30, y, 0xff141644));
            quad(vert(x, t + 15, r), vert(x + 30, t, r), vert(x + 30, y, 0xff070d26),
                 vert(x, y + 15, 0xff100d33));
            quad(vert(x - 30, t, a), vert(x, t - 15, blend(a, 0xeafff8, 118)), vert(x + 30, t, a),
                 vert(x, t + 15, blend(a, 0x603aeb, 32)));
        }
    }
}

#if RS_XPDM_TEXTURE
#include "sample.h"
#endif
static HRESULT CALLBACK z_format(DDPIXELFORMAT *format, void *result)
{
    if (format->dwFlags != DDPF_ZBUFFER || format->dwZBufferBitDepth != 16 || format->dwZBitMask != 0xffff)
        return D3DENUMRET_OK;
    *(DDPIXELFORMAT *)result = *format;
    return D3DENUMRET_CANCEL;
}
static WORD indices[TRIS * 3];
static DWORD samples[240];
static HRESULT demo(unsigned frames, BOOL depth)
{
    IDirectDraw7 *dd = NULL;
    IDirectDrawSurface7 *s = NULL, *zs = NULL, *image = NULL;
    IDirect3D7 *d3 = NULL;
    IDirect3DDevice7 *dev = NULL;
    IDirectDrawSurface7 *desktop = NULL;
    IDirectDrawClipper *clipper = NULL;
    HWND w = NULL;
    DWORD step = 0;
    HRESULT hr;
    D3DVIEWPORT7 vp = {0, 0, DEMO_X, DEMO_Y, 0, 1};
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = DEMO_X;
    d.dwHeight = DEMO_Y;
    d.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
#define DO(expr)                                                                                             \
    do {                                                                                                     \
        step = __LINE__;                                                                                     \
        hr = (expr);                                                                                         \
        if (FAILED(hr)) goto out;                                                                            \
    } while (0)
    DO(DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL));
    DO(IDirectDraw7_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL));
    DO(IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3));
    DO(IDirectDraw7_CreateSurface(dd, &d, &s, NULL));
    if (depth) {
        DDSURFACEDESC2 zd = d;
        zd.dwFlags |= DDSD_PIXELFORMAT;
        zd.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        DO(IDirect3D7_EnumZBufferFormats(d3, &IID_IDirect3DHALDevice, z_format, &zd.ddpfPixelFormat));
        DO(zd.ddpfPixelFormat.dwSize ? DD_OK : DDERR_INVALIDPIXELFORMAT);
        DO(IDirectDraw7_CreateSurface(dd, &zd, &zs, NULL));
        DO(IDirectDrawSurface7_AddAttachedSurface(s, zs));
    }
    DO(IDirect3D7_CreateDevice(d3, &IID_IDirect3DHALDevice, s, &dev));
    D3DDEVICEDESC7 caps = {0};
    DO(IDirect3DDevice7_GetCaps(dev, &caps));
    report(90, caps.deviceGUID.Data1);
    report(91, caps.dwDevCaps);
    DO(IDirect3DDevice7_SetViewport(dev, &vp));
    DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE));
    DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_ZENABLE, depth));
    if (depth) {
        DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_ZWRITEENABLE, TRUE));
        DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS));
    }
    DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_LIGHTING, FALSE));
#if RS_XPDM_TEXTURE
    DDSURFACEDESC2 tex = {0};
    tex.dwSize = sizeof tex;
    tex.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    tex.dwWidth = tex.dwHeight = 256;
    tex.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    DO(IDirect3DDevice7_EnumTextureFormats(dev, sample_format, &tex.ddpfPixelFormat));
    DO(tex.ddpfPixelFormat.dwSize ? DD_OK : DDERR_INVALIDPIXELFORMAT);
    DO(IDirectDraw7_CreateSurface(dd, &tex, &image, NULL));
    DO(paint(image, 0));
    DO(IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_TEXTUREPERSPECTIVE, TRUE));
    DO(IDirect3DDevice7_SetTexture(dev, 0, image));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP, D3DTOP_DISABLE));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_MINFILTER, D3DTFN_LINEAR));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_MAGFILTER, D3DTFG_LINEAR));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_MIPFILTER, D3DTFP_NONE));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP));
    DO(IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP));
    DWORD passes = 0;
    DO(IDirect3DDevice7_ValidateDevice(dev, &passes));
    DO(passes == 1 ? DD_OK : DDERR_UNSUPPORTED);
    report(94, passes);
#endif
    RECT rc = {0, 0, DEMO_X + 16, DEMO_Y + 42};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&rc, style, FALSE);
    WNDCLASSA klass = {0};
    klass.lpfnWndProc = DefWindowProcA;
    klass.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    klass.hInstance = GetModuleHandleA(NULL);
    klass.lpszClassName = "RSProbe";
    klass.hCursor = LoadCursorA(NULL, IDC_ARROW);
    klass.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    if (!RegisterClassA(&klass)) {
        hr = E_FAIL;
        goto out;
    }
    w = CreateWindowExA(0, klass.lpszClassName, "NP2A-RS   -   Direct3D 7", style | WS_VISIBLE, 180, 96,
                        rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!w) {
        hr = E_FAIL;
        goto out;
    }
    ShowWindow(w, SW_SHOW);
    UpdateWindow(w);
    SetCursorPos(880, 620);
    POINT origin = {8, 8};
    if (!ClientToScreen(w, &origin)) {
        hr = E_FAIL;
        goto out;
    }
    report(92, ((DWORD)origin.y << 16) | (DWORD)origin.x);
#if RS_XPDM_TEXTURE
    DDSURFACEDESC2 screen = {0};
    screen.dwSize = sizeof(screen);
    screen.dwFlags = DDSD_CAPS;
    screen.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    DO(IDirectDraw7_CreateSurface(dd, &screen, &desktop, NULL));
    DO(IDirectDraw7_CreateClipper(dd, 0, &clipper, NULL));
    DO(IDirectDrawClipper_SetHWnd(clipper, 0, w));
    DO(IDirectDrawSurface7_SetClipper(desktop, clipper));
#endif
    for (unsigned f = 0; f < frames; ++f) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
#if RS_XPDM_TEXTURE
        if (f == frames / 2) DO(paint(image, 1)); // modify the same bound surface
#endif
        cubes(f * 3);
        DO(IDirect3DDevice7_Clear(dev, 0, NULL, D3DCLEAR_TARGET | (depth ? D3DCLEAR_ZBUFFER : 0), 0xff090e20,
                                  1, 0));
        DO(IDirect3DDevice7_BeginScene(dev));
        if (depth) {
            // Reverse submission order. The Z buffer must reproduce the
            // earlier back-to-front image for every overlapping triangle.
            for (unsigned k = 0; k < TRIS; ++k)
                for (unsigned v = 0; v < 3; ++v) {
                    shape[k * 3 + v].z = (TRIS - k) * (1.f / 512);
                    indices[k * 3 + v] = (TRIS - 1 - k) * 3 + v;
                }
        }
#if RS_XPDM_TEXTURE
        map_scene();
        Sample *buffer = mapped;
        DWORD type = D3DFVF_TLVERTEX;
#else
        DXVertex *buffer = shape;
        DWORD type = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
#endif
        if (depth) {
            hr = IDirect3DDevice7_DrawIndexedPrimitive(dev, D3DPT_TRIANGLELIST, type, buffer, count, indices,
                                                       count, 0);
        } else {
            // A large submission can arrive as a process-memory pointer.
            // Small ones normally arrive inside a system-memory surface.
            unsigned step_size = (f & 1) ? 6 : count;
            for (unsigned i = 0; i < count; i += step_size) {
                hr = IDirect3DDevice7_DrawPrimitive(dev, D3DPT_TRIANGLELIST, type, buffer + i, step_size, 0);
                if (FAILED(hr)) break;
            }
        }
        HRESULT end = IDirect3DDevice7_EndScene(dev);
        DO(hr);
        DO(end);
        d.dwSize = sizeof d;
        DO(IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
        HDC dc = GetDC(w);
        RECT pane = {6, 6, DEMO_X + 10, DEMO_Y + 10};
        DrawEdge(dc, &pane, EDGE_SUNKEN, BF_RECT);
#if !RS_XPDM_TEXTURE
        BITMAPINFO info = {0};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = d.lPitch / 4;
        info.bmiHeader.biHeight = -DEMO_Y;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        int rows =
            SetDIBitsToDevice(dc, 8, 8, DEMO_X, DEMO_Y, 0, 0, 0, DEMO_Y, d.lpSurface, &info, DIB_RGB_COLORS);
        report(87, rows);
#endif
        SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        const char *titles[] = {"Direct3D 7    /    HAL", "RS2D   +   RS3D",
                                depth ? "640 x 480   Z16" : "640 x 480",
                                RS_XPDM_TEXTURE ? "RGB565 texture" : "486 triangles"};
        const int bounds[] = {5, 230, 404, 510, 651};
        for (int i = 0; i < 4; i++) {
            RECT bar = {bounds[i], DEMO_Y + 16, bounds[i + 1] - 2, DEMO_Y + 39};
            DrawEdge(dc, &bar, BDR_SUNKENOUTER, BF_RECT);
            TextOutA(dc, bar.left + 8, bar.top + 4, titles[i], lstrlenA(titles[i]));
        }
        ReleaseDC(w, dc);
        // Hash the actual locked XRGB values, not the source geometry.
        DWORD hash = 2166136261u;
        for (unsigned y = 0; y < DEMO_Y; y += 13)
            for (unsigned x = 0; x < DEMO_X; x += 13) hash = (hash ^ dx_pixel(&d, x, y)) * 16777619u;
        report(85, hash);
        report(86, dx_pixel(&d, 0, 0));
        DO(IDirectDrawSurface7_Unlock(s, NULL));
#if RS_XPDM_TEXTURE
        RECT present = {origin.x, origin.y, origin.x + DEMO_X, origin.y + DEMO_Y};
        DO(IDirectDrawSurface7_Blt(desktop, &present, s, NULL, DDBLT_WAIT, NULL));
        report(96, hr);
#endif
        if (depth) {
            DO(samples[f] == hash ? DD_OK : E_FAIL);
            DDSURFACEDESC2 zd = {0};
            zd.dwSize = sizeof zd;
            DO(IDirectDrawSurface7_Lock(zs, NULL, &zd, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
            unsigned hits = 0, invalid = 0;
            for (unsigned y = 0; y < DEMO_Y; y += 13)
                for (unsigned x = 0; x < DEMO_X; x += 13) {
                    WORD z = *(const WORD *)((const BYTE *)zd.lpSurface + y * zd.lPitch + 2 * x);
                    if (z == 65535) continue;
                    ++hits;
                    if ((z & 127) != 127 || z >= TRIS * 128) ++invalid;
                }
            DO(IDirectDrawSurface7_Unlock(zs, NULL));
            DO(!invalid && hits > 500 ? DD_OK : E_FAIL);
            report(93, hits);
        } else
            samples[f] = hash;
        report(88, f);
    }
    if (depth) Sleep(400);
out:
    if (FAILED(hr)) {
        report(95, hr);
        report(83, step);
    }
    if (desktop) IDirectDrawSurface7_Release(desktop);
    if (clipper) IDirectDrawClipper_Release(clipper);
    if (w) {
        DestroyWindow(w);
        UnregisterClassA("RSProbe", GetModuleHandleA(NULL));
    }
    if (dev && image) IDirect3DDevice7_SetTexture(dev, 0, NULL);
    if (image) IDirectDrawSurface7_Release(image);
    if (dev) IDirect3DDevice7_Release(dev);
    if (zs) IDirectDrawSurface7_Release(zs);
    if (s) IDirectDrawSurface7_Release(s);
    if (d3) IDirect3D7_Release(d3);
    if (dd) IDirectDraw7_Release(dd);
    return hr;
#undef DO
}

void start(void)
{
    if (!rs_trial_machine()) ExitProcess(2);
    report(12, 5);
    // Ask for a hardware DirectDraw object explicitly. Normal DirectX
    // creation below permits software buffers and requires a real HAL
    // only when constructing the device used for the 486 triangles.
    IDirectDraw7 *hw = NULL;
    HRESULT hr = DirectDrawCreateEx((LPGUID)DDCREATE_HARDWAREONLY, (void **)&hw, &IID_IDirectDraw7, NULL);
    report(65, hr);
    if (hw) IDirectDraw7_Release(hw);
    rs_directx();
    if (RS_XPDM_CARDS) {
        report(84, demo(RS_XPDM_FRAMES, FALSE));
        report(84, demo(RS_XPDM_FRAMES, TRUE));
    }
    report(89, 1);
    ExitProcess(0);
}
