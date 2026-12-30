/* RSWTEST. Watch the real WM_MOUSEWHEEL and the standard Windows edit control.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef RS_MONITOR
#include "trial.h"
#else
#define report(k, v) ((void)0)
#endif

static HWND root, edit;
static WNDPROC previous;
static char lines[8192];
#ifndef RS_SCROLL
static unsigned wheels;
#endif

static void update(int delta)
{
#ifndef RS_SCROLL
    char caption[160];
#endif
    DWORD caret = 0;
    int first = (int)SendMessageA(edit, EM_GETFIRSTVISIBLELINE, 0, 0);
    SendMessageA(edit, EM_GETSEL, (WPARAM)&caret, 0);
#ifdef RS_SCROLL
    (void)delta;
    // Complete the edit control's own invalidated paint. Do not force
    // a full refresh, since that would skip Windows' scrolling path.
    if (!UpdateWindow(edit) || !GdiFlush()) ExitProcess(3);
#else
    wsprintfA(caption, "RSMOUSE   |   wheel %d    delta %d    top line %d    caret %lu",
              wheels, delta, first + 1, caret);
    SetWindowTextA(root, caption);
#endif
    report(5, first);
    report(6, caret);
}

static LRESULT CALLBACK watch(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_MOUSEMOVE) report(7, l);
    if (msg == WM_KEYDOWN) report(8, w);
    if (msg == WM_LBUTTONDOWN) report(9, 1);
    if (msg == WM_LBUTTONUP) report(9, 0);
#ifdef RS_MONITOR
    if (msg == WM_RBUTTONDOWN) report(11, 1);
    if (msg == WM_RBUTTONUP) report(11, 0);
    if (msg == WM_CONTEXTMENU) return 0; /* Keep the automated trial in the edit control. */
#endif
    if (msg == WM_MOUSEWHEEL) {
        int delta = (SHORT)HIWORD(w);
        LRESULT result;
#ifndef RS_SCROLL
        wheels++;
#endif
        report(4, delta);
        report(10, l);
        result = CallWindowProcA(previous, h, msg, w, l);
        update(delta);
        return result;
    }
    return CallWindowProcA(previous, h, msg, w, l);
}

static LRESULT CALLBACK window(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg) {
    case WM_SIZE:
        if (edit) MoveWindow(edit, 0, 0, LOWORD(l), HIWORD(l), TRUE);
        break;
    case WM_SETFOCUS:
        if (edit) SetFocus(edit);
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, msg, w, l);
}

void start(void)
{
    static WNDCLASSA wc;
    MSG message;
    int i, pos = 0;
    RECT r;
#ifdef RS_MONITOR
    if (!rs_trial_machine()) ExitProcess(2);
#endif
    wc.lpfnWndProc = window;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.lpszClassName = "RSWheelCheck";
    if (!RegisterClassA(&wc)) ExitProcess(1);
    root = CreateWindowA(wc.lpszClassName, "RSMOUSE", WS_OVERLAPPEDWINDOW,
                         40, 35, 550, 360, NULL, NULL, wc.hInstance, NULL);
    if (!root) ExitProcess(1);
    GetClientRect(root, &r);
    for (i = 1; i <= 100; ++i) {
#ifdef RS_SCROLL
        // Japanese Windows 2000, CP932: 日本語の表示とスクロール
        pos += wsprintfA(lines + pos, "%03u    \x93\xfa\x96\x7b\x8c\xea\x82\xcc\x95\x5c\x8e\xa6"
                                     "\x82\xc6\x83\x58\x83\x4e\x83\x8d\x81\x5b\x83\x8b   PC-9821\r\n", i);
#else
        pos += wsprintfA(lines + pos, "%03u    Scroll here with the mouse wheel or trackpad.\r\n", i);
#endif
    }
    edit = CreateWindowA("EDIT", lines, WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                         ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                         0, 0, r.right, r.bottom, root, NULL, wc.hInstance, NULL);
    if (!edit) ExitProcess(1);
    previous = (WNDPROC)SetWindowLongA(edit, GWL_WNDPROC, (LONG)watch);
    if (!previous) ExitProcess(1);
    ShowWindow(root, SW_SHOW);
    SetForegroundWindow(root);
    SetFocus(edit);
#ifdef RS_SCROLL
    POINT origin = {0,0};
    HideCaret(edit);
    if (GetACP() != 932 || !ClientToScreen(edit, &origin) || GetFocus() != edit) ExitProcess(4);
    report(16, MAKELONG(origin.x, origin.y));
#endif
    update(0);
    report(3, GetSystemMetrics(SM_MOUSEWHEELPRESENT));
    while (GetMessageA(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    ExitProcess(0);
}
