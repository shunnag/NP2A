/* A normal DirectDraw and Direct3D 7 test application. This file does
 * not know the private RS3D device interface. Reports go to the test
 * host, with no replacement system DLL or in-process API shim.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../../Mouse/trial.h"
#include "../../Voodoo2/directx.h"
#include "d3d7/tiles.h"

int _fltused = 0;
static DWORD samples[240];
static HRESULT demo(unsigned frames, BOOL depth)
{
    Tiles tiles = {0};
    DDSURFACEDESC2 d = {0};
    HWND w = NULL;
    DWORD step = 0;
    HRESULT hr;
#define DO(expr)                                                                                             \
    do {                                                                                                     \
        step = __LINE__;                                                                                     \
        hr = (expr);                                                                                         \
        if (FAILED(hr)) goto out;                                                                            \
    } while (0)
    DO(tiles_create(&tiles, depth, NULL));
    report(90, tiles.caps.deviceGUID.Data1);
    report(91, tiles.caps.dwDevCaps);
#if RS_XPDM_TEXTURE
    report(94, tiles.passes);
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
    DO(tiles_attach(&tiles, w));
#endif
    for (unsigned f = 0; f < frames; ++f) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
#if RS_XPDM_TEXTURE
        if (f == frames / 2) DO(paint(tiles.image, 1)); // modify the same bound surface
#endif
        DO(tiles_draw(&tiles, f));
        d.dwSize = sizeof d;
        DO(IDirectDrawSurface7_Lock(tiles.target, NULL, &d, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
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
        DO(IDirectDrawSurface7_Unlock(tiles.target, NULL));
#if RS_XPDM_TEXTURE
        DO(tiles_present(&tiles, origin));
        report(96, hr);
#endif
        if (depth) {
            DO(samples[f] == hash ? DD_OK : E_FAIL);
            DDSURFACEDESC2 zd = {0};
            zd.dwSize = sizeof zd;
            DO(IDirectDrawSurface7_Lock(tiles.zs, NULL, &zd, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
            unsigned hits = 0, invalid = 0;
            for (unsigned y = 0; y < DEMO_Y; y += 13)
                for (unsigned x = 0; x < DEMO_X; x += 13) {
                    WORD z = *(const WORD *)((const BYTE *)zd.lpSurface + y * zd.lPitch + 2 * x);
                    if (z == 65535) continue;
                    ++hits;
                    if ((z & 127) != 127 || z >= TRIS * 128) ++invalid;
                }
            DO(IDirectDrawSurface7_Unlock(tiles.zs, NULL));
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
    tiles_destroy(&tiles);
    if (w) {
        DestroyWindow(w);
        UnregisterClassA("RSProbe", GetModuleHandleA(NULL));
    }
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
