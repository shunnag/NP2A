// Full-screen Glide must survive both active and suspended presentation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL restore_test;
static const char *restore_step = "Hardware";

static BOOL restore_pump(DWORD ms)
{
    DWORD start = GetTickCount();
    do {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT || msg.message == WM_CLOSE ||
                (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)) return FALSE;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        Sleep(5);
    } while (GetTickCount() - start < ms);
    return TRUE;
}

#ifndef RS_GLIDE3
API(BOOL, grSstControl, unsigned);

static BOOL restore_pixel(unsigned page, unsigned x, WORD expected)
{
    WORD pixel = 0;
#ifdef CHECK_EARLY
    // Reacquire the 2.1 mapping after every device reset.
    if (!grLfbGetReadPtr(page)) return FALSE;
    guFbReadRegion(x, 76, 1, 1, &pixel, 2);
#else
    if (!grLfbReadRegion(page, x, 76, 1, 1, 2, &pixel)) return FALSE;
#endif
    if (pixel != expected) return FALSE;
    ++samples;
    return TRUE;
}

static void restore_quad(void)
{
    static Vertex2 v[4];
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = (float)(i & 1) * 80;
        v[i].y = (float)(i >> 1) * 160;
        v[i].a = 255;
        v[i].oow = 1;
    }
    grDrawTriangle(v, v+1, v+2);
    grDrawTriangle(v+2, v+1, v+3);
}
#endif

static BOOL check_restore(HWND window)
{
    restore_step = "Open";
#ifdef CHECK_EARLY
    if (!grSstOpen(7, 0, 0, 0, 0, 2)) return FALSE;
    window = GetActiveWindow();
    if (!window) return FALSE;
#elif defined(RS_GLIDE3)
    width = 640;
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    if (!open) return FALSE;
    unsigned context = open(window, 7, 0, 0, 0, 5, 2, 1);
    if (!context || !setup3(context)) return FALSE;
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    if (!clear || !func || !write) return FALSE;
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    grDepthMask(TRUE);
    grEnable(7);
    write(255);
    func(2, 0xa5, 255);
#else
    if (!grSstWinOpen(window, 7, 0, 0, 0, 2, 1)) return FALSE;
#endif
    // Select the texture and the combiner only once. A successful
    // clear or a second upload must not hide a missed state restore.
    WORD texel = 0x83ff;
#ifdef CHECK_EARLY
    Texture2 map = {8, 8, 3, ARGB1555, &texel};
    guColorCombineFunction(4);
#else
    Texture2 map = {LOD_1, LOD_1, SQUARE, ARGB1555, &texel};
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
#endif
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorMask(TRUE, TRUE);
    grDitherMode(0);
    for (unsigned pass = 0; pass < 3; ++pass) {
        static const DWORD colors[] = {0x32ff0000, 0x65ff00ff, 0x91ffff00};
        DWORD color = colors[pass];
        restore_step = "Clear";
#ifdef RS_GLIDE3
        clear(color & 0xffffff, color >> 24, 0x345678, 0xa5);
        if (!rgba_pixel(BACK, 50, 76, color)) return FALSE;
        restore_step = "Texture, depth and stencil";
        DWORD drawn = (color & 0xff000000) | 0xffff;
        rectangle3(0, 0, color);
        rectangle_z3(1, 0, color, 0x345679);
        if (!rgba_pixel(BACK, 50, 76, drawn) || !rgba_pixel(BACK, 90, 76, color)) return FALSE;
#else
        static const WORD bg[] = {0xf800, 0xf81f, 0xffe0};
        grBufferClear(color & 0xffffff, 0, 0xffff);
        if (!restore_pixel(BACK, 50, bg[pass])) return FALSE;
        restore_step = "Texture";
        restore_quad();
        if (!restore_pixel(BACK, 50, 0x07ff) || !restore_pixel(BACK, 90, bg[pass])) return FALSE;
#endif
        grBufferSwap(0);
        restore_step = "Front";
#ifdef RS_GLIDE3
        if (!rgba_pixel(FRONT, 50, 76, drawn) || !rgba_pixel(FRONT, 90, 76, color)) return FALSE;
#else
        if (!restore_pixel(FRONT, 50, 0x07ff) || !restore_pixel(FRONT, 90, bg[pass])) return FALSE;
#endif
        ++frames;
        if (pass == 2) break;
        restore_step = "Minimize";
        ShowWindow(window, SW_MINIMIZE);
        if (!restore_pump(300) || !IsIconic(window) || GetForegroundWindow() == window) return FALSE;
        // Simulate the notifications from WM_MOVE and WM_SIZE with
        // no 3D display. The second switch makes no calls until resume.
        if (!pass) {
#ifndef RS_GLIDE3
            restore_step = "Move/resize";
            if (!grSstControl(4) || !grSstControl(3)) return FALSE;
#endif
            grBufferSwap(0);
        }
        restore_step = "Resume";
        ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(window);
        if (!restore_pump(300) || IsIconic(window) || GetForegroundWindow() != window) return FALSE;
    }
#ifdef RS_GLIDE_HOLD
    // Windows puts the pointer back in the centre on activation.
    // Keep it out of the host readback, including the last frame.
    ShowCursor(FALSE);
    while (restore_pump(100)) {}
    ShowCursor(TRUE);
#endif
    restore_step = "Close";
#ifdef CHECK_EARLY
    grSstClose();
    return !grSstScreenWidth();
#elif defined(RS_GLIDE3)
    return grSstWinClose(context);
#else
    grSstWinClose();
    return TRUE;
#endif
}

static void restore_result(char *message, BOOL ok)
{
    if (ok) wsprintfA(message, "PASS  %u frames / %u pixels\r\n2 desktop switches", frames, samples);
    else wsprintfA(message, "FAIL  %s after %u frames / %u pixels", restore_step, frames, samples);
}
