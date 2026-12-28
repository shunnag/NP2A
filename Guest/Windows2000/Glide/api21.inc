/* Win32 Glide 2.1-style entry points. This ABI predates GLIDE2X.DLL.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static const char class21[] = "NP2A.RS.Glide21";

static void close_window21(HWND window)
{
    HINSTANCE instance = GetModuleHandleA(NULL);
    if (IsWindow(window)) DestroyWindow(window);
    UnregisterClassA(class21, instance);
}

BOOL WINAPI grSstOpen(unsigned mode, unsigned rate, unsigned order, unsigned origin,
                      unsigned smooth, int colors)
{
    unsigned w, h;
    if (g.state.selected || order > 3 || origin > 1 || smooth > 1 ||
        (colors != 2 && colors != 3) || !resolution(mode, &w, &h)) return FALSE;
    close_device();
    HWND window = GetActiveWindow();
    BOOL own = !window;
    if (own) {
        // Some callers have no HWND at all. A class without a background
        // brush leaves the displayed page alone when processing WM_PAINT.
        WNDCLASSA wc = {.lpfnWndProc = DefWindowProcA, .hInstance = GetModuleHandleA(NULL),
                        .lpszClassName = class21};
        if (!RegisterClassA(&wc)) return FALSE;
        window = CreateWindowExA(0, class21, "NP2A-RS Glide", WS_POPUP | WS_VISIBLE,
                                 0, 0, w, h, NULL, NULL, wc.hInstance, NULL);
        if (window) UpdateWindow(window);
    }
    if (!window || !grSstWinOpen(window, mode, rate, order, origin, colors, colors == 2)) {
        if (own) close_window21(window);
        return FALSE;
    }
    if (own) g.lfb21.owned = window;
    g.lfb21.read = FRONT;
    g.lfb21.write = BACK;
    g.lfb21.origin = origin;
    // Smoothing is a video-output option. Older adapters can ignore it.
    video_smoothing(smooth);
    g.state.lfb = order;
    return TRUE;
}

void WINAPI grSstClose(void) { close_device(); }

void WINAPI grSstPassthruMode(unsigned mode)
{
    // There is one physical scanout. Yield it to Windows for VGA and
    // reacquire the device on return. Never restore a window that was
    // already minimized by the application.
    HWND window = g.pp.hDeviceWindow;
    if (!window || !IsWindow(window) || mode > 1) return;
    if (!mode && !IsIconic(window)) {
        grLfbEnd();
        end_scene();
        g.lfb21.minimized = TRUE;
        ShowWindow(window, SW_MINIMIZE);
    } else if (mode && g.lfb21.minimized) {
        g.lfb21.minimized = FALSE;
        ShowWindow(window, SW_RESTORE);
        g.lost = TRUE;
        available();
    }
}

#include "lfb21.inc"
