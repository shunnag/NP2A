/* Verify the H5 output stages through Z EQUAL draws. The runtime
 * does not expose a lockable 24-bit depth/stencil surface.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "../../../Sources/NP2Core/rs/voodoo2/glide8.h"

typedef void (WINAPI *FillExt3)(DWORD, BYTE, unsigned, BYTE);
typedef void (WINAPI *FuncExt3)(unsigned, BYTE, BYTE);
typedef void (WINAPI *WriteExt3)(BYTE);
typedef void (WINAPI *OpExt3)(unsigned, unsigned, unsigned);
typedef void (WINAPI *BlendExt3)(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned);

static BOOL pixel_tile(unsigned i, DWORD expected)
{
    return rgba_pixel(BACK, LEFT + (i%8)*SIDE + 8, TOP + (i/8)*SIDE + 8, expected);
}

static void rectangle_z3(unsigned col, unsigned row, DWORD color, float z)
{
    static Vertex2 v[4];
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = (float)((col + (i & 1)) * (width / 8));
        v[i].y = (float)((row + (i >> 1)) * (width / 4));
        v[i].ooz = z;
        v[i].oow = 1;
        v[i].r = (float)((color >> 16) & 255);
        v[i].g = (float)((color >> 8) & 255);
        v[i].b = (float)(color & 255);
        v[i].a = (float)(color >> 24);
    }
    draw3(v, 0, color);
}

static void rectangle3(unsigned col, unsigned row, DWORD color)
{
    rectangle_z3(col, row, color, 0x345678);
}

static DWORD pixel_color(unsigned col, unsigned row)
{
    static const DWORD ramp[8] = {0x64d7f0, 0x89f6c1, 0xdff68f, 0xffd777,
                                  0xff9469, 0xeb7fab, 0xbb91ff, 0x719bff};
    return ((0x80u + row * 32 + col) << 24) | (ramp[col] - row * 0x1a1a1a);
}

static BOOL check_chart(DWORD (*color)(unsigned, unsigned))
{
    unsigned height = width * 3 / 4;
#ifdef RS_GLIDE_HOLD
    if (width == 1024) SetCursor(NULL);
#endif
    grBufferSwap(0);
    ++frames;
    static DWORD rows[32][1025];
    for (unsigned top = 0; top < height; top += 32) {
        unsigned n = height - top < 32 ? height - top : 32;
        for (unsigned j = 0; j < n; ++j) rows[j][width] = 0xbeea1015;
        if (!grLfbReadRegion(FRONT, 0, top, width, n, sizeof rows[0], rows)) return FALSE;
        for (unsigned j = 0; j < n; ++j) {
            if (rows[j][width] != 0xbeea1015) return FALSE;
            for (unsigned x = 0; x < width; ++x) {
                DWORD expected = color(x / (width/8), (top+j) / (width/4));
                if (rows[j][x] != expected) {
                    failed_x = x; failed_y = top+j;
                    wanted = expected; actual = rows[j][x];
                    return FALSE;
                }
                ++samples;
            }
        }
    }
    return TRUE;
}

// Columns: KEEP, ZERO, REPLACE, saturating +/-1, INVERT, wrapping +/-1.
// Rows: stencil failed, depth failed, or both passed. Check the masked
// value by drawing again with EQUAL. An unconditional pass turns white.
static BOOL stencil_chart(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op)
{
    static const BYTE seed[8] = {0x68, 0xf6, 0xa4, 0xff, 0x00, 0x56, 0xff, 0x00};
    static const BYTE result[8] = {0x68, 0x00, 0x27, 0xff, 0x00, 0x6a, 0x00, 0xff};
    unsigned height = width * 3 / 4;
    grEnable(7);
    grDepthBufferMode(1);
    grDepthMask(TRUE);
    write(255);
    for (unsigned col = 0; col < 8; ++col) {
        grClipWindow(col * (width/8), 0, (col+1) * (width/8), height);
        clear(0x100d0b, 0xff, 0x345678, seed[col]);
    }
    grClipWindow(0, 0, width, height);
    grDepthMask(FALSE);
    grColorMask(FALSE, FALSE);
    for (unsigned row = 0; row < 3; ++row) {
        func(row ? 7 : 0, 0x27, 255);
        grDepthBufferFunction(row == 1 ? 0 : 2);
        for (unsigned col = 0; col < 8; ++col) {
            write(col == 5 ? 0x3c : 255);
            op(row == 0 ? col : 0, row == 1 ? col : 0, row == 2 ? col : 0);
            rectangle3(col, row, 0xffffff00);
        }
    }
    grColorMask(TRUE, TRUE);
    op(0, 0, 0);
    write(0);
    grDepthBufferFunction(2);
    for (unsigned col = 0; col < 8; ++col) {
        for (unsigned reject = 0; reject < 2; ++reject) {
            func(2, result[col] ^ reject, 255);
            for (unsigned row = 0; row < 3; ++row)
                rectangle3(col, row, reject ? 0xffffffff : pixel_color(col, row));
        }
    }
    step = "Stencil operations";
    return check_chart(pixel_color);
}

// PREFOG_COLOR on the destination uses the unmodified input even
// under opaque fog. The ordinary COLOR factor must follow the tint.
// Source and destination SAME_COLOR take their own RGB, not alpha.
static DWORD fog_product(unsigned col, unsigned row)
{
    DWORD value = row == 1 ? 0x71000000 : 0x92000000;
    for (unsigned bit = 0; bit < 24; bit += 8) {
        int before = (0xdb6b8f >> bit) & 255, old = (0xdc9d68 >> bit) & 255;
        int tint = (0x37affc >> bit) & 255;
        int src = !row ? before : row == 1 ? (before + tint) >> 1 : tint;
        int n;
        switch (col) {
        case 0: n = old * before; break;
        case 1: n = old * src; break;
        case 2: n = src * src; break;
        case 3: n = src * (255 - src); break;
        case 4: n = old * old; break;
        case 5: n = old * (255 - old); break;
        case 6: n = src * 255 - old * before; break;
        default: n = src * (255 - 0x71) + old * before; break;
        }
        value |= (DWORD)(n <= 0 ? 0 : n >= 65025 ? 255 : (n + 127) / 255) << bit;
    }
    return value;
}

static BOOL prefog_chart(BlendExt3 blend)
{
    static const BYTE source[8] = {0, 0, 8, 9, 0, 0, 4, 15};
    static const BYTE dest[8] = {15, 2, 0, 0, 8, 9, 15, 15};
    step = "Pre-fog and same colour";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    grBufferClear(0xdc9d68, 0x71, 0);
    grFogColorValue(0xff37affc);
    for (unsigned row = 0; row < 3; ++row) {
        grColorMask(TRUE, row != 1);
        grFogMode(row ? 3 : 0);
        for (unsigned col = 0; col < 8; ++col) {
            blend(source[col], dest[col], col == 6, 4, 0, 0);
            rectangle_z3(col, row, 0x92db6b8f, row == 1 ? 0x7f0000 : 0xff0000);
        }
    }
    return check_chart(fog_product);
}

static BOOL pixel_scene(FillExt3 clear, FuncExt3 func, WriteExt3 write, OpExt3 op, BlendExt3 blend)
{
    const DWORD red = 0x8de21243, blue = 0x942277cd, old = 0x3417334e;
    int info[2];
    step = "Z24 limits";
    if (grGet(1, 4, info) != 4 || info[0] != 32 ||
        grGet(0x28, 8, info) != 8 || info[0] != 0xffffff || info[1] ||
        grGet(0x27, 8, info) != 8 || info[0] || info[1] != 0xffffff) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grColorMask(TRUE, TRUE);
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    grDepthMask(TRUE);
    grEnable(7);
    write(255);
    clear(old, 0x34, 0x123456, 0xa5);
    step = "Z24 clear";
    if (!pixel_tile(0, old)) return FALSE;
    grDepthMask(FALSE);
    grColorMask(FALSE, FALSE);
    write(15);
    clear(0, 0, 0x123455, 0x3c);
    grColorMask(TRUE, TRUE);
    grDepthMask(TRUE);
    write(255);
    func(2, 0xac, 255);
    op(0, 0, 5);
    step = "Stencil clear";
    draw(0, red, 0x123456, 1, 0, 0, FALSE);
    draw(1, red, 0x123457, 1, 0, 0, FALSE);
    if (!pixel_tile(0, red) || !pixel_tile(1, old)) return FALSE;
    step = "Stencil invert";
    func(2, 0x53, 255);
    op(0, 0, 0);
    draw(0, blue, 0x123456, 1, 0, 0, FALSE);
    draw(1, blue, 0x123456, 1, 0, 0, FALSE);
    if (!pixel_tile(0, blue) || !pixel_tile(1, old)) return FALSE;
    grDisable(7);
    step = "Z24 positive bias";
    grDepthBiasLevel(0x10001);
    draw(1, red, 0x113455, 1, 0, 0, FALSE);
    if (!pixel_tile(1, red)) return FALSE;
    step = "Z24 negative bias";
    grDepthBiasLevel(-0x10001);
    draw(2, blue, 0x133457, 1, 0, 0, FALSE);
    if (!pixel_tile(2, blue)) return FALSE;
    step = "Z24 compare reference";
    grDepthBufferMode(3);
    grDepthBiasLevel(0x123456);
    grGlideGetState(saved);
    grDepthBiasLevel(0);
    grGlideSetState(saved);
    draw(3, red, 0x654321, 1, 0, 0, FALSE);
    if (!pixel_tile(3, red)) return FALSE;
    grDepthBufferMode(1);
    grDepthBiasLevel(0);
    step = "Z24 stored value";
    draw(3, blue, 0x654321, 1, 0, 0, FALSE);
    if (!pixel_tile(3, blue)) return FALSE;
    step = "W24 precision";
    grDepthBufferMode(2);
    grDepthBufferFunction(7);
    draw(4, red, 0, .5f, 0, 0, FALSE);
    draw(5, red, 0, .5f + 0x1p-15f, 0, 0, FALSE);
    grDepthBufferMode(1);
    grDepthBufferFunction(2);
    draw(4, blue, 0x100000, 1, 0, 0, FALSE);
    draw(5, blue, 0x0fffc0, 1, 0, 0, FALSE);
    if (!pixel_tile(4, blue) || !pixel_tile(5, blue)) return FALSE;
    grDepthBufferMode(0);
    grDepthMask(FALSE);
    grBufferSwap(0);
    ++frames;
    step = "Destination alpha";
    grBufferClear(0x112335, 0x88, 0);
    grAlphaBlendFunction(3, 0, 4, 0);
    tile(0, 0x66ffffff);
    if (!pixel_tile(0, 0x66888888)) return FALSE;
    step = "Separate alpha";
    grAlphaBlendFunction(7, 0, 0, 4);
    tile(1, 0x44ffffff);
    if (!pixel_tile(1, 0x88777777)) return FALSE;
    step = "Reverse subtract";
    blend(4, 4, 1, 4, 4, 2);
    grGlideGetState(saved);
    grAlphaBlendFunction(4, 0, 4, 0);
    grGlideSetState(saved);
    tile(2, 0x44775566);
    if (!pixel_tile(2, 0x44663231)) return FALSE;
    grAlphaBlendFunction(4, 0, 4, 0);
    // In 32-bit mode Z supplies its upper byte to both fog and
    // local alpha. The low 16 bits must not saturate either input.
    step = "Z24 fog and alpha";
    grAlphaCombine(1, 0, 2, 0, FALSE);
    grFogColorValue(0xff000000);
    grFogMode(3);
    draw(6, 0x61ffffff, 0x81fe33, 1, 0, 0, FALSE);
    if (!pixel_tile(6, 0x817d7d7d)) return FALSE;
    grFogMode(0);
    draw(7, 0x62705030, 0x00ffff, 1, 0, 0, FALSE);
    if (!pixel_tile(7, 0x00705030)) return FALSE;
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grBufferSwap(0);
    ++frames;
    return rgba_pixel(FRONT, LEFT + 2*SIDE + 8, TOP + 8, 0x44663231) &&
           stencil_chart(clear, func, write, op);
}

static BOOL pixel_screens(HWND window)
{
    static const unsigned modes[] = {7, 8, 12};
    static const unsigned widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
    BlendExt3 blend = (BlendExt3)grGetProcAddress("grAlphaBlendFunctionExt");
    if (!open || !clear || !func || !write || !op || !blend) {
        missing_extension = "32-bit stencil and alpha";
        return FALSE;
    }
    if (prefog_test) {
        HDC dc = GetDC(NULL);
        int reply = dc ? ExtEscape(dc, RS8_GLIDE_PREFOG_QUERY, 0, NULL, 0, NULL) : 0;
        if (dc) ReleaseDC(NULL, dc);
        if (reply != RS8_GLIDE_PREFOG_REPLY) {
            missing_extension = "Pre-fog destination colour";
            return FALSE;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "RGBA with D24S8";
        unsigned context = open(window, modes[i], 0, 0, 0, 5, i == 1 ? 3 : 2, !prefog_test || i != 0);
        if (!context || !setup3(context)) return FALSE;
        if (prefog_test ? !prefog_chart(blend) : !pixel_scene(clear, func, write, op, blend)) return FALSE;
        if (i == 2) hold_screen();
        if (!grSstWinClose(context)) return FALSE;
    }
    return TRUE;
}
