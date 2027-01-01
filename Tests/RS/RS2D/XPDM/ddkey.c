/* DirectDraw 7 source keys on a private desktop. Uses the system runtime,
 * video surfaces and a real primary blit. /565 selects 640x480 RGB565
 * for the lifetime of this probe. The default stays on the desktop.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#include <windows.h>
#include <ddraw.h>

enum { W = 256, H = 152, SW = 136, SH = 76, A = 0xd925af, B = 0x23d89a, BG = 0x203447 };
static IDirectDraw7 *dd;
static IDirectDrawSurface7 *primary, *src, *dst;
static HWND window;
static BOOL packed;

// A STATIC control repaints its white background after the mode switch.
// Leave the single primary blit visible and keep dispatching messages.
static LRESULT CALLBACK procedure(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_SETCURSOR && packed) { SetCursor(NULL); return TRUE; }
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE)) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

static void pump(DWORD duration)
{
    DWORD start = GetTickCount();
    MSG msg;
    for (;;) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); return; }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        DWORD elapsed = GetTickCount() - start;
        if (elapsed >= duration) return;
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, duration - elapsed, QS_ALLINPUT) == WAIT_FAILED) return;
    }
}

static DWORD encode(DWORD rgb)
{
    if (!packed) return rgb;
    return ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
}

static void fail(unsigned step, HRESULT hr)
{
    char line[48];
    HDC dc = GetDC(window);
    int n = wsprintfA(line, "DDKEY %u  %08lX", step, (DWORD)hr);
    SetTextColor(dc, RGB(255,255,255));
    SetBkColor(dc, RGB(150,0,0));
    TextOutA(dc, 0, 0, line, n);
    GdiFlush();
    ReleaseDC(window, dc);
    pump(120000);
    ExitProcess(step);
}
#define TRY(n, call) do { HRESULT result = (call); if (FAILED(result)) fail(n,result); } while (0)

static DWORD pixel(unsigned x, unsigned y)
{
    unsigned cell = (x/5 + y/3) % 5;
    if (cell < 2) return cell ? B : A;
    return 0x520000u | (x << 8) | y;
}

static void create(IDirectDrawSurface7 **out, DWORD w, DWORD h, unsigned step)
{
    static DDSURFACEDESC2 info;
    info.dwSize = sizeof info;
    info.dwFlags = DDSD_CAPS;
    info.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    if (w) {
        info.dwFlags |= DDSD_WIDTH | DDSD_HEIGHT;
        info.dwWidth = w;
        info.dwHeight = h;
        info.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    }
    TRY(step, IDirectDraw7_CreateSurface(dd, &info, out, NULL));
}

static void visit(IDirectDrawSurface7 *surface, unsigned step, BOOL check)
{
    static DDSURFACEDESC2 info;
    info.dwSize = sizeof info;
    TRY(step, IDirectDrawSurface7_Lock(surface, NULL, &info, DDLOCK_WAIT, NULL));
    unsigned w = surface == src ? SW : W, h = surface == src ? SH : H;
    BOOL valid = info.dwWidth == w && info.dwHeight == h && info.lpSurface &&
                 info.lPitch >= (LONG)(w * (packed ? 2 : 4)) &&
                 info.ddpfPixelFormat.dwRGBBitCount == (packed ? 16u : 32u) &&
                 (info.ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY);
    if (packed && (info.ddpfPixelFormat.dwRBitMask != 0xf800 ||
                   info.ddpfPixelFormat.dwGBitMask != 0x07e0 ||
                   info.ddpfPixelFormat.dwBBitMask != 0x001f)) valid = FALSE;
    if (valid) {
        for (unsigned y = 0; y < h; ++y) {
            BYTE *row = (BYTE *)info.lpSurface + y*info.lPitch;
            for (unsigned x = 0; x < w; ++x) {
                if (!check) {
                    // Deliberately vary X. Matching depends on RGB alone.
                    DWORD p = surface == src ? pixel(x,y) | (((x*19+y*11)&255u)<<24) : BG;
                    if (packed) ((WORD *)row)[x] = (WORD)encode(p);
                    else ((DWORD *)row)[x] = p;
                    continue;
                }
                unsigned i = x%128, j = y%76, panel = x/128 + 2*(y/76);
                DWORD want = encode(BG);
                if (i >= 4 && i < 124 && j >= 4 && j < 72) {
                    DWORD colour = encode(pixel(i+1,j-1));
                    if (panel == 3 || colour != encode(panel == 2 ? B : A)) want = colour;
                }
                DWORD actual = packed ? ((WORD *)row)[x] : ((DWORD *)row)[x] & 0xffffffu;
                if (actual != want) valid = FALSE;
            }
        }
    }
    TRY(step+1, IDirectDrawSurface7_Unlock(surface, NULL));
    if (!valid) fail(step+2, E_FAIL);
}

void start(void)
{
    for (const char *arg = GetCommandLineA(); *arg; ++arg)
        if (*arg == ' ' && !lstrcmpiA(arg+1, "/565")) packed = TRUE;
    WNDCLASSA cls = {.lpfnWndProc = procedure, .hInstance = GetModuleHandleA(NULL),
                     .lpszClassName = "RSKey", .hCursor = LoadCursorA(NULL, IDC_ARROW)};
    if (!RegisterClassA(&cls)) ExitProcess(1);
    window = CreateWindowExA(WS_EX_TOPMOST, cls.lpszClassName, "", WS_VISIBLE | WS_POPUP,
                             16,16,W,H,NULL,NULL,cls.hInstance,NULL);
    if (!window) ExitProcess(1);
    UpdateWindow(window);
    TRY(2, DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL));
    DWORD level = packed ? DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN : DDSCL_NORMAL;
    TRY(3, IDirectDraw7_SetCooperativeLevel(dd, window, level));
    if (packed) {
        TRY(27, IDirectDraw7_SetDisplayMode(dd, 640, 480, 16, 0, 0));
        pump(0);
        SetCursor(NULL);
    }
    static DDCAPS caps;
    caps.dwSize = sizeof caps;
    TRY(4, IDirectDraw7_GetCaps(dd, &caps, NULL));
    if (!(caps.dwCaps & DDCAPS_COLORKEY) || !(caps.dwCKeyCaps & DDCKEYCAPS_SRCBLT))
        fail(5, caps.dwCKeyCaps);
    create(&primary,0,0,6);
    create(&src,SW,SH,7);
    create(&dst,W,H,8);
    visit(src,10,FALSE);
    visit(dst,13,FALSE);
    DDCOLORKEY key = {encode(A), encode(A)}, query;
    TRY(16, IDirectDrawSurface7_SetColorKey(src, DDCKEY_SRCBLT, &key));
    RECT crop = {5,3,125,71};
    RECT tl = {4,4,124,72}, bl = {4,80,124,148}, br = {132,80,252,148};
    TRY(17, IDirectDrawSurface7_Blt(dst,&tl,src,&crop,DDBLT_WAIT|DDBLT_KEYSRC,NULL));
    TRY(18, IDirectDrawSurface7_BltFast(dst,132,4,src,&crop,DDBLTFAST_WAIT|DDBLTFAST_SRCCOLORKEY));
    static DDBLTFX fx;
    fx.dwSize = sizeof fx;
    fx.ddckSrcColorkey.dwColorSpaceLowValue = fx.ddckSrcColorkey.dwColorSpaceHighValue = encode(B);
    TRY(19, IDirectDrawSurface7_Blt(dst,&bl,src,&crop,DDBLT_WAIT|DDBLT_KEYSRCOVERRIDE,&fx));
    TRY(20, IDirectDrawSurface7_GetColorKey(src, DDCKEY_SRCBLT, &query));
    if (query.dwColorSpaceLowValue != encode(A)) fail(21, query.dwColorSpaceLowValue);
    TRY(22, IDirectDrawSurface7_Blt(dst,&br,src,&crop,DDBLT_WAIT,NULL));
    visit(dst,23,TRUE);
    if (packed) {
        static DDBLTFX fill;
        fill.dwSize = sizeof fill;
        TRY(29, IDirectDrawSurface7_Blt(primary,NULL,NULL,NULL,DDBLT_WAIT|DDBLT_COLORFILL,&fill));
    }
    RECT area = {16,16,16+W,16+H};
    TRY(26, IDirectDrawSurface7_Blt(primary,&area,dst,NULL,DDBLT_WAIT,NULL));
    pump(120000);
    IDirectDrawSurface7_Release(dst);
    IDirectDrawSurface7_Release(src);
    IDirectDrawSurface7_Release(primary);
    if (packed) TRY(28, IDirectDraw7_RestoreDisplayMode(dd));
    IDirectDraw7_Release(dd);
    DestroyWindow(window);
    ExitProcess(0);
}
