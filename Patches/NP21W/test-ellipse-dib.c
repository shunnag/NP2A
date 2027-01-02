/* Compare an unhooked 32-bit DIB with the visible desktop in Windows 2000.
 * The default reproduces the original 768-ellipse run. Build with
 * ELLIPSE_TRANSFORMS for winding and reflected axes, or ELLIPSE_MIXES
 * for solid and hollow ellipses in all sixteen ROP2 modes.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

enum { width = 237, height = 143 };
typedef struct { HDC dc; HBITMAP bitmap; HGDIOBJ old; const DWORD *bits; } Image;

__declspec(noreturn) static void fail(unsigned code)
{
    char msg[64];
    wsprintfA(msg, "GDI operation failed (0x%03x)", code);
    MessageBoxA(NULL, msg, "Ellipse comparison", MB_OK | MB_ICONERROR);
    ExitProcess(2);
}

static Image dib(HDC display)
{
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(display, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = CreateCompatibleDC(display);
    if (!bmp || !bits || !dc) fail(1);
    HGDIOBJ old = SelectObject(dc, bmp);
    if (!old) fail(2);
    return (Image){dc, bmp, old, bits};
}

static void release(Image image)
{
    if (!SelectObject(image.dc, image.old) || !DeleteObject(image.bitmap) || !DeleteDC(image.dc))
        fail(3);
}

#if defined(ELLIPSE_TRANSFORMS) && defined(ELLIPSE_MIXES)
#error Select one ellipse test at a time
#endif

#ifdef ELLIPSE_MIXES
enum { variants = 6, repeats = 2*variants, overview = 16*repeats,
       stages = overview+1, calls = overview*8*(1+2+2+3) + 16*8 };
_Static_assert(overview/repeats < 32, "one failure bit per mode plus the overview");

static void shape(HDC dc, int x, int y, int w, int h)
{
    if (!Ellipse(dc,x,y,x+w,y+h)) fail(0xf41);
}

static void paint(HDC dc, unsigned stage)
{
    static const int sizes[8][2] = {
        {22,6}, {21,21}, {22,22}, {3,24}, {24,3}, {15,18}, {23,10}, {9,23}
    };
    int saved = SaveDC(dc);
    unsigned v = stage%variants, filled = (stage/variants)&1;
    unsigned colour = v==4 ? 0 : v==5 ? 0xffffff : 0xf76d23;
    HBRUSH ground = CreateSolidBrush(0x8124ab);
    HBRUSH brush = CreateSolidBrush(colour);
    HPEN pen = CreatePen(PS_SOLID,1,colour);
    HGDIOBJ hollow = GetStockObject(NULL_BRUSH), none = GetStockObject(NULL_PEN);
    if (!saved || !ground || !brush || !pen || !hollow || !none ||
        !SelectObject(dc,ground) || !PatBlt(dc,0,0,width,height,PATCOPY)) fail(0xf42);
    if (stage == overview) {
        // Each pair shows the same mix on the contour and on the solid.
        for (int i=0; i<16; ++i) {
            if (!SetROP2(dc,i+1)) fail(0xf43);
            for (int j=0; j<8; ++j) {
                if (!SelectObject(dc,j&1 ? brush : hollow) || !SelectObject(dc,j&1 ? none : pen))
                    fail(0xf44);
                shape(dc,5+j*28,4+i*8,22,6);
            }
        }
    } else {
        if (!SelectObject(dc,filled ? brush : hollow) || !SelectObject(dc,filled ? none : pen) ||
            !SetROP2(dc,1+stage/repeats)) fail(0xf45);
        if (v==1 && !IntersectClipRect(dc,14,10,212,121)) fail(0xf46);
        if (v==2 && (ExcludeClipRect(dc,29,12,103,92)!=3 ||
                     ExcludeClipRect(dc,141,40,207,111)!=3)) fail(0xf47);
        if (v==3 && !SetArcDirection(dc,AD_CLOCKWISE)) fail(0xf48);
        if (v>=4) {
            static const XFORM mirror[2] = {
                {-1,0,0,1,width-1,0}, {1,0,0,-1,0,height-1}
            };
            if (!SetGraphicsMode(dc,GM_ADVANCED) || !SetWorldTransform(dc,&mirror[v-4])) fail(0xf49);
        }
        for (int i=0; i<8; ++i) {
            int x=5+i*28, w=sizes[i][0], h=sizes[i][1];
            if (v>=4) { --w; --h; } // GM_ADVANCED includes both edges.
            // Single, translated overlap, exact retrace twice, then three times.
            shape(dc,x,4,w,h);
            shape(dc,x,38,w,h);
            shape(dc,x+2,41,w,h);
            for (int n=0; n<2; ++n) shape(dc,x,72,w,h);
            for (int n=0; n<3; ++n) shape(dc,x,106,w,h);
        }
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(ground) ||
        !DeleteObject(pen) || !DeleteObject(brush)) fail(0xf4a);
}
#else
#ifdef ELLIPSE_TRANSFORMS
enum { groups = 16, repeats = 24 };
#else
enum { groups = 8, repeats = 6 };
#endif
enum { stages = groups*repeats*2, shapes = 12, large = 4,
       calls = groups*repeats*(shapes+large) };

static void paint(HDC dc, unsigned stage)
{
    unsigned style = (stage/repeats)%groups, split = stage%6, mode = (stage%repeats)/6;
    static const int widths[16] = {1, 0, 1, 3, 8, 1, 1, 2, 2, 3, 8, 3, 3, 1, 1, 1};
    unsigned colour = (0xc38531 + split*0x531197) & 0xffffff;
    int hollow = style == 6 || (style >= 8 && style <= 11) || style == 13;
    HBRUSH brush = hollow ? GetStockObject(NULL_BRUSH) : CreateSolidBrush(style == 5 ? colour : 0x235ad6);
    LOGBRUSH solid = {BS_SOLID, colour, 0};
    HPEN pen = style == 11 || style == 12
             ? ExtCreatePen(PS_GEOMETRIC|PS_SOLID, widths[style], &solid, 0, NULL)
             : CreatePen(style == 2 ? PS_NULL : PS_SOLID, widths[style], colour);
    int saved = SaveDC(dc);
    if (!pen || !brush || !saved || !SelectObject(dc,brush) || !SelectObject(dc,pen) ||
        !PatBlt(dc,0,0,width,height,BLACKNESS)) fail(0xd01);
    if ((style == 13 || style == 14) && !SetROP2(dc,R2_XORPEN)) fail(0xd0b);
    if (split == 2 && !IntersectClipRect(dc,27,13,194,124)) fail(0xd02);
    if (split == 3 && (!ExcludeClipRect(dc,19,9,53,105) || !ExcludeClipRect(dc,94,66,221,99))) fail(0xd03);
    if (mode == 1 && !SetArcDirection(dc,AD_CLOCKWISE)) fail(0xd0c);
    if (mode >= 2) {
        static const XFORM mirror[2] = {
            {-1,0,0,1,width-1,0}, {1,0,0,-1,0,height-1}
        };
        if (!SetGraphicsMode(dc,GM_ADVANCED) || !SetWorldTransform(dc,&mirror[mode-2])) fail(0xd0d);
    }
    // Leave a guard band between shapes so an erroneous edge cannot
    // be covered by the next fill. Repeat sizes at different origins.
    static const int sizes[shapes][2] = {
        {32,32}, {31,31}, {42,28}, {27,36}, {35,33}, {14,9},
        {37,11}, {23,23}, {3,34}, {39,3}, {44,27}, {33,36}
    };
    // The larger cells cover repeated, translated circles and flat
    // ellipses at a scale where a single wrong span is easy to miss.
    static const int wide[large][4] = {
        {11, 9, 80,80}, {127,18,64,64}, {8,109,99,19}, {129,103,89,26}
    };
    int big = stage >= groups*repeats;
    for (int i=0; i<(big ? large : shapes); ++i) {
        int x = big ? wide[i][0] : 7+(i%4)*58;
        int y = big ? wide[i][1] : 6+(i/4)*46;
        int w = big ? wide[i][2] : sizes[i][0];
        int h = big ? wide[i][3] : sizes[i][1];
        if (split == 1) { x += 3; y += 3; }
        if (split == 5) { x -= 18; y -= 11; }
        if (split == 4) { x += 19; y += 20; }
        if (mode >= 2) { --w; --h; } // GM_ADVANCED includes both edges.
        if (!Ellipse(dc,x,y,x+w,y+h)) fail(0xd04);
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(pen) ||
        (!hollow && !DeleteObject(brush))) fail(0xd05);
}
#endif

void start(void)
{
    HWND window = CreateWindowExA(WS_EX_TOPMOST, "STATIC", "", WS_VISIBLE | WS_POPUP,
                                  16, 16, width, height, NULL, NULL, NULL, NULL);
    if (!window) fail(4);
    UpdateWindow(window);
    HDC display = GetDC(window);
    if (!display || GetDeviceCaps(display, BITSPIXEL)*GetDeviceCaps(display, PLANES) != 32) fail(5);
    Image expected = dib(display), actual = dib(display);
    DWORD reference = 2166136261u, screen = reference;
    unsigned wrong = 0, failed = 0;
    for (unsigned stage=0; stage<stages; ++stage) {
        paint(expected.dc, stage);
        paint(display, stage);
        if (!BitBlt(actual.dc, 0, 0, width, height, display, 0, 0, SRCCOPY) || !GdiFlush())
            fail(6);
        unsigned ink = 0;
        for (unsigned i=0; i<width*height; ++i) {
            DWORD e = expected.bits[i] & 0xffffff;
            DWORD a = actual.bits[i] & 0xffffff;
            if (e) ++ink;
            if (e != a) {
                failed |= 1u << (stage/repeats);
                ++wrong;
            }
            reference = (reference ^ e)*16777619u;
            screen = (screen ^ a)*16777619u;
        }
        if (!ink) fail(7);
    }
    release(actual);
    release(expected);
    if (!ReleaseDC(window,display) || !DestroyWindow(window)) fail(8);
    char msg[256];
    wsprintfA(msg, "%u ellipses / %u pixels\r\nDIB %08lx / screen %08lx\r\n"
                  "%u different pixels / group mask %08x",
              calls, width*height*stages, reference, screen, wrong, failed);
    MessageBoxA(NULL, msg, "Ellipse comparison", MB_OK | MB_SETFOREGROUND |
                (wrong ? MB_ICONERROR : MB_ICONINFORMATION));
    ExitProcess(wrong ? 1 : 0);
}
