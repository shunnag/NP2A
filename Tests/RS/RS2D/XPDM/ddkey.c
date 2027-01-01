/* DirectDraw 7 RGB keys on a private desktop. Uses the system runtime,
 * video surfaces and a real primary blit. /565 selects 640x480 RGB565
 * for the lifetime of this probe. The default stays on the desktop.
 * /mirror or /mirror565 checks the two DirectDraw reflection flags.
 * /scale and /scalemirror check sizing with or without reflection.
 * Append 565 for 16-bit mode. Prefix the mode with dest for a
 * destination key, e.g. /dest or /destscalemirror565.
 * /nodest requires the older caps and runs the source-key test.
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
static BOOL packed, mirror, noMirror, scale, destKey, noDest, both;

// Crops and output sizes include odd ratios, integer ties and a
// stretch in one direction with a reduction in the other.
static const struct sample { unsigned sw, sh, w, h; } sizes[4] = {
    {54, 34, 119, 67}, {131, 73, 120, 68}, {60, 72, 120, 68}, {120, 68, 80, 43}
};

static unsigned selected(unsigned pos, unsigned from, unsigned to, BOOL x)
{
    if (mirror) return pos * from / to;
    if (from >= to) return (from / to) / 2 + ((2*pos*from + to) / (2*to));
    unsigned centre = (2*pos + 1)*from;
    return centre / (2*to) - (x && centre % (2*to) == 0);
}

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

static DWORD background(unsigned x, unsigned y)
{
    if (!destKey) return BG;
    unsigned cell = (x/7 + y/4) % 3;
    return cell == 0 ? A : cell == 1 ? B : BG;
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
                    DWORD p = surface == src ? pixel(x,y) : background(x,y);
                    if (surface == src || destKey) p |= ((x*19+y*11)&255u)<<24;
                    if (packed) ((WORD *)row)[x] = (WORD)encode(p);
                    else ((DWORD *)row)[x] = p;
                    continue;
                }
                unsigned i = x%128, j = y%76, panel = x/128 + 2*(y/76);
                DWORD want = encode(background(x,y));
                unsigned dw = scale ? sizes[panel].w : 120, dh = scale ? sizes[panel].h : 68;
                if (i >= 4 && i < 4+dw && j >= 4 && j < 4+dh) {
                    unsigned u = mirror && panel != 1 ? dw-1-(i-4) : i-4;
                    unsigned v = mirror && panel != 0 ? dh-1-(j-4) : j-4;
                    unsigned sx = 5 + (scale ? selected(u,sizes[panel].sw,dw,TRUE) : u);
                    unsigned sy = 3 + (scale ? selected(v,sizes[panel].sh,dh,FALSE) : v);
                    DWORD colour = encode(pixel(sx,sy));
                    DWORD key = encode(panel == 2 ? B : A);
                    BOOL write = destKey ? want == key : colour != key;
                    if (both && colour == encode(panel == 0 ? B : A)) write = FALSE;
                    if (panel == 3 || write) want = colour;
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
    for (const char *arg = GetCommandLineA(); *arg; ++arg) {
        if (*arg != ' ' || arg[1] != '/') continue;
        const char *mode = arg + 2;
        char prefix[5];
        lstrcpynA(prefix, mode, sizeof prefix);
        if (!lstrcmpiA(prefix, "dest")) { destKey = TRUE; mode += 4; }
        if (!lstrcmpiA(prefix, "both")) { both = destKey = TRUE; mode += 4; }
        if (!lstrcmpiA(mode, "nodest")) noDest = TRUE;
        if (!lstrcmpiA(mode, "565")) packed = TRUE;
        if (!lstrcmpiA(mode, "scale")) scale = TRUE;
        if (!lstrcmpiA(mode, "scale565")) scale = packed = TRUE;
        if (!lstrcmpiA(mode, "scalemirror")) scale = mirror = TRUE;
        if (!lstrcmpiA(mode, "scalemirror565")) scale = mirror = packed = TRUE;
        if (!lstrcmpiA(mode, "mirror")) mirror = TRUE;
        if (!lstrcmpiA(mode, "mirror565")) mirror = packed = TRUE;
        if (!lstrcmpiA(mode, "nomirror")) noMirror = TRUE;
        if (!lstrcmpiA(mode, "nomirror565")) noMirror = packed = TRUE;
    }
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
    if ((destKey && !(caps.dwCKeyCaps & DDCKEYCAPS_DESTBLT)) ||
        (noDest && (caps.dwCKeyCaps & DDCKEYCAPS_DESTBLT))) fail(32, caps.dwCKeyCaps);
    DWORD axes = DDFXCAPS_BLTMIRRORLEFTRIGHT | DDFXCAPS_BLTMIRRORUPDOWN;
    if ((mirror && (caps.dwFXCaps & axes) != axes) || (noMirror && (caps.dwFXCaps & axes)))
        fail(30, caps.dwFXCaps);
    DWORD resize = DDFXCAPS_BLTSHRINKX | DDFXCAPS_BLTSHRINKY | DDFXCAPS_BLTSTRETCHX | DDFXCAPS_BLTSTRETCHY;
    if ((scale && (!(caps.dwCaps & DDCAPS_BLTSTRETCH) || (caps.dwFXCaps & resize) != resize)) ||
        (noMirror && ((caps.dwCaps & DDCAPS_BLTSTRETCH) || (caps.dwFXCaps & resize))))
        fail(31, caps.dwFXCaps);
    create(&primary,0,0,6);
    create(&src,SW,SH,7);
    create(&dst,W,H,8);
    visit(src,10,FALSE);
    visit(dst,13,FALSE);
    DDCOLORKEY key = {encode(A), encode(A)}, query;
    IDirectDrawSurface7 *keyed = destKey ? dst : src;
    DWORD which = destKey ? DDCKEY_DESTBLT : DDCKEY_SRCBLT;
    TRY(16, IDirectDrawSurface7_SetColorKey(keyed, which, &key));
    if (both) {
        DDCOLORKEY other = {encode(B), encode(B)};
        TRY(33, IDirectDrawSurface7_SetColorKey(src, DDCKEY_SRCBLT, &other));
    }
    static DDBLTFX fx;
    fx.dwSize = sizeof fx;
    for (unsigned n = 0; n < 4; ++n) {
        const struct sample *s = &sizes[n];
        LONG x = 4 + 128*(n&1), y = 4 + 76*(n>>1);
        RECT crop = {5, 3, 5+(LONG)(scale ? s->sw : 120), 3+(LONG)(scale ? s->sh : 68)};
        RECT area = {x, y, x+(LONG)(scale ? s->w : 120), y+(LONG)(scale ? s->h : 68)};
        if (n == 1 && !mirror && !scale && !both) {
            DWORD fast = destKey ? DDBLTFAST_DESTCOLORKEY : DDBLTFAST_SRCCOLORKEY;
            TRY(18, IDirectDrawSurface7_BltFast(dst,x,y,src,&crop,DDBLTFAST_WAIT|fast));
            continue;
        }
        DWORD flags = DDBLT_WAIT;
        if (mirror) {
            flags |= DDBLT_DDFX;
            fx.dwDDFX = (n != 1 ? DDBLTFX_MIRRORLEFTRIGHT : 0) | (n ? DDBLTFX_MIRRORUPDOWN : 0);
        }
        if (n < 2) flags |= destKey ? DDBLT_KEYDEST : DDBLT_KEYSRC;
        if (n == 2) {
            flags |= destKey ? DDBLT_KEYDESTOVERRIDE : DDBLT_KEYSRCOVERRIDE;
            DDCOLORKEY *once = destKey ? &fx.ddckDestColorkey : &fx.ddckSrcColorkey;
            once->dwColorSpaceLowValue = once->dwColorSpaceHighValue = encode(B);
        }
        if (both && n < 3) {
            if (!n) flags |= DDBLT_KEYSRC;
            else {
                flags |= DDBLT_KEYSRCOVERRIDE;
                fx.ddckSrcColorkey.dwColorSpaceLowValue = fx.ddckSrcColorkey.dwColorSpaceHighValue = encode(A);
            }
        }
        BOOL effects = mirror || n == 2 || (both && n == 1);
        TRY(n == 3 ? 22 : 17+n, IDirectDrawSurface7_Blt(dst,&area,src,&crop,flags,effects ? &fx : NULL));
        if (n == 2) {
            TRY(20, IDirectDrawSurface7_GetColorKey(keyed, which, &query));
            if (query.dwColorSpaceLowValue != encode(A) || query.dwColorSpaceHighValue != encode(A))
                fail(21, query.dwColorSpaceLowValue);
            if (both) {
                TRY(34, IDirectDrawSurface7_GetColorKey(src, DDCKEY_SRCBLT, &query));
                if (query.dwColorSpaceLowValue != encode(B) || query.dwColorSpaceHighValue != encode(B))
                    fail(35, query.dwColorSpaceLowValue);
            }
        }
    }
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
