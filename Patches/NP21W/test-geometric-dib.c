/* Reproduce the geometric rectangle comparison on Windows 2000 at
 * 32 bits per pixel. No RS-specific driver calls or runtime libraries.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

enum { SIDE = 80, PIXELS = SIDE*SIDE };
typedef struct { HDC dc; const DWORD *bits; } Image;
static char message[384];

static void fail(const char *name)
{
    MessageBoxA(NULL, name, "Rectangle test failed", MB_OK | MB_ICONERROR);
    ExitProcess(1);
}
#define CHECK(op) do { if (!(op)) fail(#op); } while (0)

static Image dib(HDC screen)
{
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = SIDE;
    info.bmiHeader.biHeight = -SIDE;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = CreateCompatibleDC(screen);
    CHECK(dc && bitmap && bits && SelectObject(dc, bitmap));
    return (Image){dc,bits};
}

// A closed path can still depend on the cap and on its first
// corner. The NPDISP 0.4 rectangle record contains neither.
static void draw(HDC dc, HPEN pen, HBRUSH brush, int dir, int corner)
{
    int saved = SaveDC(dc);
    CHECK(saved && PatBlt(dc, 0, 0, SIDE, SIDE, WHITENESS));
    CHECK(SetArcDirection(dc, dir) && SelectObject(dc, pen));
    CHECK(SelectObject(dc, brush ? brush : GetStockObject(NULL_BRUSH)));
    if (corner < 0) {
        CHECK(Rectangle(dc, 20, 20, 61, 61));
    } else {
        CHECK(BeginPath(dc));
        for (int i=0; i<4; ++i) {
            int j = (corner + (dir == AD_CLOCKWISE ? i : 4-i)) % 4;
            int x = (j==0 || j==3) ? 20 : 60;
            int y = j<2 ? 20 : 60;
            CHECK(i ? LineTo(dc,x,y) : MoveToEx(dc,x,y,NULL));
        }
        CHECK(CloseFigure(dc) && EndPath(dc));
        CHECK(brush ? StrokeAndFillPath(dc) : StrokePath(dc));
    }
    CHECK(RestoreDC(dc, saved));
}

void start(void)
{
    HWND window = CreateWindowExA(WS_EX_TOPMOST, "STATIC", "", WS_VISIBLE | WS_POPUP,
                                  80, 64, SIDE, SIDE, NULL, NULL, NULL, NULL);
    CHECK(window);
    UpdateWindow(window);
    HDC screen = GetDC(window);
    CHECK(screen && GetDeviceCaps(screen, BITSPIXEL) == 32);
    Image reference = dib(screen), readback = dib(screen);
    LOGBRUSH solid = {BS_SOLID, RGB(48,103,227), 0};
    HBRUSH brush = CreateSolidBrush(RGB(24,193,60));
    CHECK(brush);
    static const DWORD joins[] = {PS_JOIN_MITER,PS_JOIN_BEVEL,PS_JOIN_ROUND};
    static const DWORD caps[] = {PS_ENDCAP_FLAT,PS_ENDCAP_ROUND,PS_ENDCAP_SQUARE};
    static BYTE baseline[PIXELS];
    DWORD sums[3] = {2166136261u,2166136261u,2166136261u};
    DWORD consistent[3] = {0};
    unsigned errors[3] = {0}, cases[3] = {0};
    for (int k=0; k<3; ++k) for (unsigned w=1; w<=32; ++w) {
        BOOL same = TRUE;
        for (int direction=0; direction<2; ++direction) for (int cap=0; cap<3; ++cap) {
            int dir = direction ? AD_CLOCKWISE : AD_COUNTERCLOCKWISE;
            DWORD style = PS_GEOMETRIC | PS_SOLID | joins[k] | caps[cap];
            HPEN pen = ExtCreatePen(style, w, &solid, 0, NULL);
            CHECK(pen);
            for (int corner=-1; corner<4; ++corner) for (int unfilled=0; unfilled<2; ++unfilled) {
                BOOL display = corner < 0 && !unfilled;
                BOOL first = display && !direction && !cap;
                draw(reference.dc, pen, unfilled ? NULL : brush, dir, corner);
                if (display) {
                    draw(screen, pen, brush, dir, corner);
                    CHECK(BitBlt(readback.dc, 0, 0, SIDE, SIDE, screen, 0, 0, SRCCOPY));
                }
                CHECK(GdiFlush());
                unsigned prior = errors[k];
                for (unsigned i=0; i<PIXELS; ++i) {
                    DWORD color = reference.bits[i] & 0xffffff;
                    CHECK(color == 0xffffff || color == 0x3067e3 || color == 0x18c13c);
                    BYTE index = color == 0xffffff ? 0 : color == 0x3067e3 ? 1 : 2;
                    if (first) {
                        baseline[i] = index;
                        sums[k] = (sums[k] ^ index) * 16777619u;
                    }
                    BYTE expected = unfilled && baseline[i] == 2 ? 0 : baseline[i];
                    if (index != expected) same = FALSE;
                    if (display && (readback.bits[i] & 0xffffff) != color) ++errors[k];
                }
                cases[k] += errors[k] != prior;
            }
            CHECK(DeleteObject(pen));
        }
        if (same) consistent[k] |= 1u << (w-1);
    }
    BOOL ok = !errors[0] && !errors[1] && !errors[2] && sums[0] == 0x535ebc45 &&
              sums[1] == 0xdae02f95 && sums[2] == 0x67cf0eb4 &&
              consistent[0] == 0xffffffffu && consistent[1] == 0xffffffffu &&
              consistent[2] == 0x555555d1;
    wsprintfA(message, "DIB hash / invariant widths / screen differences\r\n"
              "Miter %08lx  %08lx  %u/192  %u pixels\r\n"
              "Bevel %08lx  %08lx  %u/192  %u pixels\r\n"
              "Round %08lx  %08lx  %u/192  %u pixels",
              sums[0], consistent[0], cases[0], errors[0],
              sums[1], consistent[1], cases[1], errors[1],
              sums[2], consistent[2], cases[2], errors[2]);
    MessageBoxA(NULL, message, "Geometric rectangles", MB_OK | MB_SETFOREGROUND |
                (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
