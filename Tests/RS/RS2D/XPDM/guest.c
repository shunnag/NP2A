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
// Render and read back through Direct3D and DirectDraw only. Each
// column tests one relationship, then fifteen repeated equal depths.
// The last two passes check clearing to the endpoints of the Z range.
static BOOL compare_z(unsigned func, unsigned src, unsigned dst)
{
    switch (func) {
    case D3DCMP_NEVER:
        return FALSE;
    case D3DCMP_LESS:
        return src < dst;
    case D3DCMP_EQUAL:
        return src == dst;
    case D3DCMP_LESSEQUAL:
        return src <= dst;
    case D3DCMP_GREATER:
        return src > dst;
    case D3DCMP_NOTEQUAL:
        return src != dst;
    case D3DCMP_GREATEREQUAL:
        return src >= dst;
    default:
        return func == D3DCMP_ALWAYS;
    }
}

static HRESULT depth_probe(Tiles *t)
{
#define TRY(expr)                                                                                            \
    do {                                                                                                     \
        HRESULT hr = (expr);                                                                                 \
        if (FAILED(hr)) return hr;                                                                           \
    } while (0)
    if ((t->caps.dpcTriCaps.dwZCmpCaps & 255) != 255) return E_FAIL;
    TRY(IDirect3DDevice7_SetTexture(t->dev, 0, NULL));
    TRY(IDirect3DDevice7_SetTextureStageState(t->dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    TRY(IDirect3DDevice7_SetTextureStageState(t->dev, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE));
    for (unsigned j = 0; j < 48; j++)
        for (unsigned k = 0; k < 3; k++) {
            TileVertex *v = &shape[j * 3 + k];
            *v =
                vert(200 * (j % 3) + (k == 1 ? 184 : 0), k == 2 ? 160 : 0, j < 3 ? 0xffff0000u : 0xff00ff00u);
            v->z = (1 + j % 3) * .25f;
        }
    for (unsigned i = 0; i < 10; ++i) {
        report(97, i);
        DWORD func = i < 8 ? i + 1 : i == 8 ? D3DCMP_GREATER : D3DCMP_LESSEQUAL;
        TRY(IDirect3DDevice7_SetRenderState(t->dev, D3DRENDERSTATE_ZFUNC, func));
        TRY(IDirect3DDevice7_Clear(t->dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff0000ffu,
                                   i < 8    ? .5f
                                   : i == 8 ? 0.f
                                            : 1.f,
                                   0));
        TRY(IDirect3DDevice7_BeginScene(t->dev));
        HRESULT draw = IDirect3DDevice7_DrawPrimitive(t->dev, D3DPT_TRIANGLELIST,
                                                      D3DFVF_XYZRHW | D3DFVF_DIFFUSE, shape, 3 * 48, 0);
        TRY(IDirect3DDevice7_EndScene(t->dev));
        TRY(draw);
        for (unsigned z = 0; z < 2; ++z) {
            IDirectDrawSurface7 *s = z ? t->zs : t->target;
            DDSURFACEDESC2 d = {0};
            d.dwSize = sizeof d;
            TRY(IDirectDrawSurface7_Lock(s, NULL, &d, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
            unsigned bad = 0;
            for (unsigned j = 0; j < 3; ++j) {
                unsigned src = 16383 + j * 16384;
                unsigned dst = i < 8 ? 32767 : i == 8 ? 0 : 65535;
                BOOL first = compare_z(func, src, dst);
                DWORD rgb = !first ? 255 : compare_z(func, src, src) ? 0xff00 : 0xff0000;
                for (unsigned y = 8; y <= 9; ++y) {
                    unsigned x = 8 + 200 * j;
                    if (z) {
                        const WORD *row = (const WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
                        bad |= row[x] != (first ? src : dst);
                    } else
                        bad |= dx_pixel(&d, x, y) != rgb;
                }
            }
            TRY(IDirectDrawSurface7_Unlock(s, NULL));
            if (bad) return E_FAIL;
        }
        report(98, i);
    }
    return DD_OK;
#undef TRY
}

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
    DO(tiles_create(&tiles, depth, NULL, DEMO_X));
#if RS_XPDM_MODULATE
    DO(tiles_light(&tiles, TRUE));
#endif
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
                                RS_XPDM_MODULATE  ? "RGB565 x diffuse"
                                : RS_XPDM_TEXTURE ? "RGB565 texture"
                                                  : "486 triangles"};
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
    if (depth) {
        Sleep(400);
        DO(depth_probe(&tiles));
    }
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
