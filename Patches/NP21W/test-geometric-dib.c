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

static void draw(HDC dc, HPEN pen, HBRUSH brush)
{
    int saved = SaveDC(dc);
    CHECK(saved && PatBlt(dc, 0, 0, SIDE, SIDE, WHITENESS));
    CHECK(SelectObject(dc, pen) && SelectObject(dc, brush));
    CHECK(Rectangle(dc, 20, 20, 61, 61));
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
    DWORD sums[2] = {2166136261u,2166136261u};
    unsigned errors[2] = {0}, cases[2] = {0};
    for (unsigned k=0; k<2; ++k) {
        unsigned style = PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT | (k ? PS_JOIN_BEVEL : PS_JOIN_MITER);
        for (unsigned w=1; w<=32; ++w) {
            HPEN pen = ExtCreatePen(style, w, &solid, 0, NULL);
            CHECK(pen);
            draw(reference.dc, pen, brush);
            draw(screen, pen, brush);
            CHECK(DeleteObject(pen));
            CHECK(BitBlt(readback.dc, 0, 0, SIDE, SIDE, screen, 0, 0, SRCCOPY) && GdiFlush());
            unsigned prior = errors[k];
            for (unsigned i=0; i<PIXELS; ++i) {
                DWORD color = reference.bits[i] & 0xffffff;
                CHECK(color == 0xffffff || color == 0x3067e3 || color == 0x18c13c);
                DWORD index = color == 0xffffff ? 0 : color == 0x3067e3 ? 1 : 2;
                sums[k] = (sums[k] ^ index) * 16777619u;
                errors[k] += (readback.bits[i] & 0xffffff) != color;
            }
            cases[k] += errors[k] != prior;
        }
    }
    BOOL ok = !errors[0] && !errors[1] && sums[0] == 0x535ebc45 && sums[1] == 0xdae02f95;
    wsprintfA(message, "DIB vs screen, 409600 pixels\r\n"
              "Miter %08lx  %u/32 differ, %u pixels\r\n"
              "Bevel %08lx  %u/32 differ, %u pixels",
              sums[0], cases[0], errors[0], sums[1], cases[1], errors[1]);
    MessageBoxA(NULL, message, "Geometric rectangles", MB_OK | MB_SETFOREGROUND |
                (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
