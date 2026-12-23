/* Native Direct3D 7 sample. No driver installs or private device calls.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#define RS_XPDM_TEXTURE 1
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include "tiles.h"

int _fltused = 0;
static BOOL stopped, paused, refresh = TRUE, changed = TRUE, repaint;
static unsigned frame, palette;
static BOOL keyboard;
static POINT last_cursor;

// Leave the picture unobscured during keyboard control. Do not change
// the cursor position or the process-wide ShowCursor counter.
static void keyboard_mode(HWND w)
{
    if (GetForegroundWindow() != w || !GetCursorPos(&last_cursor)) return;
    POINT p = last_cursor;
    if (!ScreenToClient(w, &p) || p.x < 8 || p.x >= DEMO_X + 8 || p.y < 8 || p.y >= DEMO_Y + 8) return;
    keyboard = TRUE;
    SetCursor(NULL);
}

static void pause_animation(HWND w)
{
    paused = !paused;
    InvalidateRect(w, NULL, FALSE);
}

static LRESULT CALLBACK window(HWND w, UINT msg, WPARAM key, LPARAM bits)
{
    switch (msg) {
    case WM_CLOSE:
        stopped = TRUE;
        return 0;
    case WM_KEYDOWN:
        if (bits & (1L << 30)) return 0;
        if (key == '0' || key == 'C' || key == VK_SPACE) keyboard_mode(w);
        if (key == VK_ESCAPE) stopped = TRUE;
        if (key == VK_SPACE) pause_animation(w);
        if (key == 'C') {
            palette = (palette + 1) % 4;
            repaint = changed = TRUE;
        }
        if (key == '0') {
            frame = palette = 0;
            paused = repaint = changed = TRUE;
            InvalidateRect(w, NULL, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (keyboard && LOWORD(bits) == HTCLIENT) {
            POINT p;
            if (GetCursorPos(&p) && p.x == last_cursor.x && p.y == last_cursor.y) {
                SetCursor(NULL);
                return TRUE;
            }
        }
        keyboard = FALSE;
        break;
    case WM_LBUTTONDOWN:
        keyboard = FALSE;
        SetCursor(LoadCursorA(NULL, IDC_ARROW));
        pause_animation(w);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(w, &paint);
        RECT border = {6, 6, DEMO_X + 10, DEMO_Y + 10};
        DrawEdge(dc, &border, EDGE_SUNKEN, BF_RECT);
        HGDIOBJ font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        const char *title[] = {"Direct3D 7 HAL", "RGB565  /  Z16", paused ? "Space   Play" : "Space   Pause",
                               "C   Color",      "0   Reset",      "Esc   Exit"};
        const int stop[] = {5, 149, 292, 415, 491, 571, DEMO_X + 13};
        for (unsigned i = 0; i < 6; i++) {
            RECT tab = {stop[i], DEMO_Y + 16, stop[i + 1] - 2, DEMO_Y + 39};
            FillRect(dc, &tab, GetSysColorBrush(COLOR_BTNFACE));
            DrawEdge(dc, &tab, BDR_SUNKENOUTER, BF_RECT);
            DrawTextA(dc, title[i], -1, &tab, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        SelectObject(dc, font);
        EndPaint(w, &paint);
        refresh = TRUE;
        return 0;
    }
    case WM_MOVE:
        refresh = TRUE;
        break;
    case WM_DESTROY:
        stopped = TRUE;
        break;
    }
    return DefWindowProcA(w, msg, key, bits);
}

static HRESULT play(HWND w, Tiles *tiles)
{
    HRESULT hr = tiles_attach(tiles, w);
    if (FAILED(hr)) return hr;
    DWORD next = GetTickCount();
    while (!stopped) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return DD_OK;
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        if (stopped) break;
        if (IsIconic(w) || (paused && !refresh && !changed)) {
            WaitMessage();
            continue;
        }
        DWORD now = GetTickCount();
        if (!paused && (LONG)(next - now) > 0 && !refresh && !changed) {
            MsgWaitForMultipleObjects(0, NULL, FALSE, next - now, QS_ALLINPUT);
            continue;
        }
        if (repaint) {
            hr = paint(tiles->image, palette);
            if (FAILED(hr)) return hr;
            repaint = FALSE;
        }
        if (changed || (!paused && (LONG)(now - next) >= 0)) {
            hr = tiles_draw(tiles, frame);
            if (FAILED(hr)) return hr;
            if (!paused) frame = (frame + 1) % 128;
            next = now + 33;
            changed = FALSE;
        }
        POINT p = {8, 8};
        if (!ClientToScreen(w, &p)) return E_FAIL;
        refresh = FALSE;
        hr = tiles_present(tiles, p);
        if (FAILED(hr)) return hr;
    }
    return DD_OK;
}

void start(void)
{
    WNDCLASSA cls = {0};
    cls.lpfnWndProc = window;
    cls.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    cls.hInstance = GetModuleHandleA(NULL);
    cls.lpszClassName = "RSDirect3D";
    cls.hCursor = LoadCursorA(NULL, IDC_ARROW);
    cls.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, DEMO_X + 16, DEMO_Y + 42};
    Tiles tiles = {0};
    HRESULT hr = tiles_create(&tiles, TRUE);
    HWND w = NULL;
    if (SUCCEEDED(hr)) {
        if (RegisterClassA(&cls) && AdjustWindowRect(&r, style, FALSE)) {
            w = CreateWindowExA(0, cls.lpszClassName, "NP2A-RS   -   Direct3D 7    /    Tiles",
                                style | WS_VISIBLE, 180, 96, r.right - r.left, r.bottom - r.top, NULL, NULL,
                                cls.hInstance, NULL);
        }
        hr = w ? play(w, &tiles) : E_FAIL;
    }
    tiles_destroy(&tiles);
    if (w && IsWindow(w)) DestroyWindow(w);
    if (FAILED(hr)) {
        char message[192];
        wsprintfA(message,
                  "Direct3D 7 returned 0x%08lX.\nUse the RS2D + RS3D display disk with NPDISP, PCI and "
                  "Voodoo2 enabled.",
                  (ULONG)hr);
        MessageBoxA(NULL, message, "NP2A-RS   -   Tiles", MB_OK | MB_ICONERROR);
    }
    ExitProcess(FAILED(hr) ? 1 : 0);
}
