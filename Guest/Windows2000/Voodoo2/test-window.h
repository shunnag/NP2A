// Shared D3D8/9 full-screen test window.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// A stock STATIC paints its own background on a mode switch. The NT5
// software cursor can also be saved into the surface on a page flip.
// Let only the device paint the test window, and hide the cursor only
// while this window owns it. Never move it or change the display count.
static LRESULT CALLBACK proc(HWND w, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
        SetCursor(NULL);
        return TRUE;
    }
    if (message == WM_CLOSE) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, message, wp, lp);
}

static BOOL pump(BOOL wait)
{
    MSG msg;
    do {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT || (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE))
                return FALSE;
            DispatchMessageA(&msg);
        }
        if (wait && !WaitMessage()) return FALSE;
    } while (wait);
    if (GetForegroundWindow() == window) SetCursor(NULL);
    return TRUE;
}
