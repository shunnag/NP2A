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
static BOOL can_light, modulated;
static BOOL keyboard, fullscreen, toggle, switching;
static POINT last_cursor;
static DWORD next_width;
static const char window_title[] = "NP2A-RS   -   Direct3D 7    /    Tiles";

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
    case WM_ACTIVATEAPP:
        if (!key && fullscreen && !switching) {
            next_width = 0;
            toggle = TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (bits & (1L << 30)) return 0;
        if (key == '0' || key == 'C' || key == 'M' || key == VK_SPACE) keyboard_mode(w);
        if (key == VK_ESCAPE) stopped = TRUE;
        if (!switching && (key == 'F' || (key >= '1' && key <= '3'))) {
            const DWORD widths[] = {DEMO_X, 800, 1024};
            next_width = key == 'F' ? (fullscreen ? 0 : DEMO_X) : widths[key - '1'];
            toggle = TRUE;
        }
        if (key == VK_SPACE) pause_animation(w);
        if (key == 'M' && can_light) {
            modulated = !modulated;
            changed = TRUE;
            InvalidateRect(w, NULL, FALSE);
        }
        if (key == 'C') {
            palette = (palette + 1) % 4;
            repaint = changed = TRUE;
        }
        if (key == '0') {
            frame = palette = 0;
            modulated = FALSE;
            paused = repaint = changed = TRUE;
            InvalidateRect(w, NULL, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (fullscreen) {
            SetCursor(NULL);
            return TRUE;
        }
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
        if (!fullscreen) SetCursor(LoadCursorA(NULL, IDC_ARROW));
        pause_animation(w);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(w, &paint);
        if (fullscreen || switching) {
            EndPaint(w, &paint);
            return 0;
        }
        RECT border = {6, 6, DEMO_X + 10, DEMO_Y + 10};
        DrawEdge(dc, &border, EDGE_SUNKEN, BF_RECT);
        HGDIOBJ font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        const char *title[] = {"Direct3D 7 HAL",
                               can_light ? (modulated ? "M  Light on" : "M  Light off") : "RGB565 / Z16",
                               paused ? "Space  Play" : "Space  Pause",
                               "F / 1-3  Full",
                               "C  Color",
                               "0  Reset",
                               "Esc  Exit"};
        const int stop[] = {5, 122, 230, 336, 442, 510, 579, DEMO_X + 13};
        for (unsigned i = 0; i < 7; i++) {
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

// Change cooperative level outside DirectDraw's window callbacks.
static HRESULT change_view(HWND w, Tiles *tiles)
{
    static RECT normal;
    static LONG style;
    if (!fullscreen) {
        if (!GetWindowRect(w, &normal)) return E_FAIL;
        style = GetWindowLongA(w, GWL_STYLE);
    }
    switching = TRUE;
    toggle = keyboard = FALSE;
    tiles_destroy(tiles);
    fullscreen = next_width != 0;
    HRESULT hr = DD_OK;
    SetWindowTextA(w, window_title);
    if (fullscreen) {
        SetWindowLongA(w, GWL_STYLE, (LONG)(WS_POPUP | WS_VISIBLE));
        SetCursor(NULL);
        SetWindowPos(w, HWND_TOP, 0, 0, (int)next_width, (int)next_width * 3 / 4, SWP_FRAMECHANGED);
        hr = tiles_create(tiles, TRUE, w, next_width);
        if (FAILED(hr)) {
            // A single card cannot render a 1024x768 colour + depth pair.
            // Release even a partially constructed chain before restoring 2D.
            tiles_destroy(tiles);
            fullscreen = FALSE;
            SetWindowTextA(w, next_width == 1024 ? "Tiles   -   1024 x 768 unavailable (requires SLI)"
                                                 : "Tiles   -   Full screen unavailable");
        }
    }
    if (!fullscreen) {
        SetWindowLongA(w, GWL_STYLE, style);
        SetCursor(LoadCursorA(NULL, IDC_ARROW));
        SetWindowPos(w, NULL, normal.left, normal.top, normal.right - normal.left, normal.bottom - normal.top,
                     SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
        hr = tiles_create(tiles, TRUE, NULL, DEMO_X);
        if (SUCCEEDED(hr)) hr = tiles_attach(tiles, w);
    }
    switching = FALSE;
    if (!fullscreen && SUCCEEDED(hr)) keyboard_mode(w);
    changed = repaint = refresh = TRUE;
    InvalidateRect(w, NULL, TRUE);
    return hr;
}

static HRESULT play(HWND w, Tiles *tiles)
{
    HRESULT hr = tiles_attach(tiles, w);
    if (FAILED(hr)) return hr;
    can_light = (tiles->caps.dwTextureOpCaps & D3DTEXOPCAPS_MODULATE) != 0;
    InvalidateRect(w, NULL, FALSE);
    DWORD next = GetTickCount();
    while (!stopped) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) return DD_OK;
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
        if (stopped) break;
        if (toggle) {
            hr = change_view(w, tiles);
            if (FAILED(hr)) return hr;
            continue;
        }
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
            if (tiles->modulated != modulated) {
                hr = tiles_light(tiles, modulated);
                if (FAILED(hr)) return hr;
            }
            hr = tiles_draw(tiles, frame);
            if (FAILED(hr)) return hr;
            if (!paused) frame = (frame + 1) % 128;
            next = now + 33;
            changed = FALSE;
        }
        POINT p = {8, 8};
        if (!fullscreen && !ClientToScreen(w, &p)) return E_FAIL;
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
    HRESULT hr = tiles_create(&tiles, TRUE, NULL, DEMO_X);
    HWND w = NULL;
    if (SUCCEEDED(hr)) {
        if (RegisterClassA(&cls) && AdjustWindowRect(&r, style, FALSE)) {
            w = CreateWindowExA(0, cls.lpszClassName, window_title, style | WS_VISIBLE, 180, 96,
                                r.right - r.left, r.bottom - r.top, NULL, NULL, cls.hInstance, NULL);
        }
        hr = w ? play(w, &tiles) : E_FAIL;
    }
    switching = TRUE;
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
