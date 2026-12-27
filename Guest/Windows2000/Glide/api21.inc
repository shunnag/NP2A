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

// Short forms for the fixed-function combiners. On the last TMU the
// incoming signal is zero. Detail and fractional LOD need TMU hardware.
void WINAPI grTexCombineFunction(unsigned unit, unsigned function)
{
    static const BYTE modes[][2] = {
        {0,0}, {1,0}, {3,8}, {4,8}, {3,1}, {6,8},
        {7,12}, {7,4}, {7,13}, {7,5}, {0,0}
    };
    if (function >= sizeof modes / sizeof modes[0]) return;
    unsigned op = modes[function][0], factor = modes[function][1];
    grTexCombine(unit, op, factor, op, factor, function == 10, function == 10);
}

void WINAPI guTexCombineFunction(unsigned unit, unsigned function)
{
    grTexCombineFunction(unit, function);
}

void WINAPI guAlphaSource(unsigned source)
{
    switch (source) {
    case 0: grAlphaCombine(1, 0, 1, 2, FALSE); break; // constant
    case 1: grAlphaCombine(1, 0, 0, 2, FALSE); break; // iterated
    case 2: grAlphaCombine(3, 8, 1, 1, FALSE); break; // texture
    case 3: grAlphaCombine(3, 1, 0, 1, FALSE); break; // texture * iterated
    }
}

void WINAPI guColorCombineFunction(unsigned function)
{
    static const BYTE modes[][4] = {
        {0,0,0,0}, {1,0,1,0}, {1,0,0,0}, {1,0,0,0},
        {3,8,0,1}, {3,1,1,1}, {3,1,0,1}, {3,1,0,1},
        {5,1,0,1}, {3,3,1,1}, {4,3,0,1}, {4,8,0,1},
        {6,8,0,1}, {7,4,1,0}, {4,3,0,1}, {5,1,0,1}, {0,0,0,0}
    };
    if (function >= sizeof modes / sizeof modes[0]) return;
    const BYTE *args = modes[function];
    grColorCombine(args[0], args[1], args[2], args[3], function == 16);
}
