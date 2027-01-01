/* Verify that the full chain, not just the shader, retains the
 * destination alpha and each independent colour channel.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef unsigned (WINAPI *OpenExt3)(HWND, unsigned, unsigned, unsigned, unsigned, unsigned, int, int);
typedef void (WINAPI *MaskExt3)(BOOL, BOOL, BOOL, BOOL);

static BOOL rgba_pixel(unsigned page, unsigned x, unsigned y, DWORD expected)
{
    DWORD v = 0;
    if (!grLfbReadRegion(page, x, y, 1, 1, sizeof v, &v)) return FALSE;
    if (v != expected) {
        failed_x = x; failed_y = y;
        wanted = expected; actual = v;
        return FALSE;
    }
    ++samples;
    return TRUE;
}

static DWORD rgba_expected(unsigned i, DWORD old, DWORD value)
{
    DWORD mask = (i & 1 ? 0xff0000 : 0) | (i & 2 ? 0xff00 : 0) |
                 (i & 4 ? 0xff : 0) | (i & 8 ? 0xff000000 : 0);
    return (old & ~mask) | (value & mask);
}

static BOOL rgba_scene(MaskExt3 mask)
{
    static DWORD readback[2*SIDE][W+1];
    unsigned height = width*3/4;
    int bits[4];
    step = "RGBA size";
    if (grGet(2, 16, bits) != 16) return FALSE;
    for (unsigned i = 0; i < 4; ++i) if (bits[i] != 8) return FALSE;
    step = "RGBA clear";
    grBufferClear(0xd8113355, 0x77, 0);
    if (!rgba_pixel(BACK, 0, 0, 0x77113355)) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    step = "RGBA masks";
    for (unsigned i = 0; i < 16; ++i) {
        unsigned x = LEFT + (i%8)*SIDE, y = TOP + (i/8)*SIDE;
        mask(i&1, i&2, i&4, i&8);
        grClipWindow(x, y, x + SIDE/2, y + SIDE);
        grBufferClear(0xf02a5b9d, 0xc8, 0);
        grClipWindow(x + SIDE/2, y, x + SIDE, y + SIDE);
        if (i == 9) {
            grGlideGetState(saved);
            grColorMask(FALSE, FALSE);
            grGlideSetState(saved);
        }
        tile(i, 0xa1397ed2);
    }
    grClipWindow(0, 0, width, height);
    grColorMask(TRUE, TRUE);
    step = "RGBA read";
    for (unsigned y = 0; y < 2*SIDE; ++y) readback[y][W] = 0x27177041;
    if (grLfbReadRegion(BACK, LEFT, TOP, W, 2*SIDE, W*4-1, readback) ||
        !grLfbReadRegion(BACK, LEFT, TOP, W, 2*SIDE, sizeof readback[0], readback)) return FALSE;
    for (unsigned y = 0; y < 2*SIDE; ++y) {
        if (readback[y][W] != 0x27177041) return FALSE;
        for (unsigned x = 0; x < W; ++x) {
            unsigned i = (y / SIDE)*8 + x / SIDE;
            DWORD src = x%SIDE < SIDE/2 ? 0xc82a5b9d : 0xa1397ed2;
            DWORD expect = rgba_expected(i, 0x77113355, src);
            if (readback[y][x] != expect) {
                failed_x = x; failed_y = y;
                wanted = expect; actual = readback[y][x];
                return FALSE;
            }
            ++samples;
        }
    }
    grBufferSwap(0);
    ++frames;
    step = "RGBA front";
    grBufferClear(0x2468ad, 0x31, 0);
    if (!rgba_pixel(FRONT, 3, 5, 0x77113355) || !rgba_pixel(BACK, 3, 5, 0x312468ad)) return FALSE;
    grRenderBuffer(FRONT);
    grColorMask(FALSE, TRUE);
    grBufferClear(0xffffff, 0x52, 0);
    grColorMask(TRUE, TRUE);
    grRenderBuffer(BACK);
    if (!rgba_pixel(FRONT, 3, 5, 0x52113355) || !rgba_pixel(BACK, 3, 5, 0x312468ad)) return FALSE;
    step = "RGBA region";
    DWORD patch[2][3] = {{0x12345678, 0x09feaa22, 0}, {0xac521607, 0x59f22f8f, 0}};
    if (!grLfbWriteRegion(BACK, 3, 5, 5, 2, 2, FALSE, sizeof patch[0], patch) ||
        !rgba_pixel(BACK, 4, 6, patch[1][1]) ||
        !rgba_pixel(BACK, 5, 6, 0x312468ad)) return FALSE;
    step = "RGBA 555/1555";
    grLfbConstantAlpha(0x39);
    WORD green[2] = {0x0200, 0x8200};
    if (!grLfbWriteRegion(BACK, 8, 6, 1, 1, 1, FALSE, 2, green) ||
        !grLfbWriteRegion(BACK, 9, 6, 2, 1, 2, FALSE, -2, green+1) ||
        !rgba_pixel(BACK, 8, 6, 0x39008400) ||
        !rgba_pixel(BACK, 9, 6, 0xff008400) ||
        !rgba_pixel(BACK, 9, 7, 0x00008400)) return FALSE;
    step = "RGBA lock";
    Mapping2 view = {.size = sizeof view};
    if (!grLfbLock(READ_BUFFER, BACK, 0xff, 1, FALSE, &view) ||
        view.format != 5 || view.stride < 4*width ||
        ((DWORD *)((BYTE *)view.pixels + (height-6)*view.stride))[3] != patch[0][0] ||
        !grLfbUnlock(READ_BUFFER, BACK)) return FALSE;
    ++samples;
    if (!grLfbLock(WRITE_BUFFER, BACK, 0xff, 0, FALSE, &view) ||
        view.format != 5 || view.stride < 4*width) return FALSE;
    ((DWORD *)view.pixels)[7] = 0xba7d2365;
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || !rgba_pixel(BACK, 7, 0, 0xba7d2365)) return FALSE;
    step = "RGBA narrow view";
    if (!grLfbLock(WRITE_BUFFER, BACK, 0, 0, FALSE, &view) ||
        view.format != 0 || view.stride < 2*width) return FALSE;
    ((WORD *)view.pixels)[6] = 0x07e0;
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || !rgba_pixel(BACK, 6, 0, 0x3900ff00) ||
        !rgba_pixel(BACK, 7, 0, 0xba7d2365)) return FALSE;
    grBufferSwap(0);
    ++frames;
    if (!rgba_pixel(FRONT, 7, 0, 0xba7d2365)) return FALSE;

    // Show all sixteen write masks. Swap the source and destination
    // colours halfway down so an ignored RGB mask is visible in a PNG.
    step = "RGBA display";
    for (unsigned i = 0; i < 16; ++i) {
        unsigned x = width/4 * (i%4), y = height/4 * (i/4);
        grClipWindow(x, y, x + width/4, y + height/4);
        grColorMask(TRUE, TRUE);
        grBufferClear(i < 8 ? 0x17334e : 0xf7b96a, 0x34, 0);
        mask(i&1, i&2, i&4, i&8);
        grBufferClear(i < 8 ? 0xf7b96a : 0x17334e, 0xcd, 0);
    }
    grColorMask(TRUE, TRUE);
    grClipWindow(0, 0, width, height);
    // A 32-bit GDI wait cursor can remain above the front page.
    // Keep it out of the display capture, including the middle rows.
#ifdef RS_GLIDE_HOLD
    if (width == 1024) SetCursor(NULL);
#endif
    grBufferSwap(0);
    ++frames;
    for (unsigned i = 0; i < 16; ++i) {
        unsigned x = width/4 * (i%4) + width/8, y = height/4 * (i/4) + height/8;
        DWORD expected = rgba_expected(i, i < 8 ? 0x3417334e : 0x34f7b96a,
                                          i < 8 ? 0xcdf7b96a : 0xcd17334e);
        if (!rgba_pixel(FRONT, x, y, expected)) return FALSE;
    }
    return TRUE;
}

static BOOL rgba_screens(HWND window)
{
    static const unsigned modes[] = {7, 8, 12};
    static const unsigned widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    MaskExt3 mask = (MaskExt3)grGetProcAddress("grColorMaskExt");
    if (!open || !mask) { missing_extension = "32-bit colour pages"; return FALSE; }
    step = "D24 extension availability";
    BOOL stencil = grGetProcAddress("grStencilFuncExt") != NULL;
    if ((grGetProcAddress("grLfbConstantStencilExt") != NULL) != stencil ||
        (grGetProcAddress("grTBufferWriteMaskExt") != NULL) != stencil) return FALSE;
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "RGBA open";
        BOOL depth = stats32_test || no_stats32 || stipple32_test || no_stipple32;
        unsigned context = open(window, modes[i], 0, 0, 0, 5, i == 1 ? 3 : 2, depth);
        if (!context || !setup3(context) || open(window, modes[i], 0, 0, 0, 0xff, 2, 0) ||
            !grSelectContext(context)) return FALSE;
        if (stipple32_test && !check_stipple()) return FALSE;
        if (no_stipple32) {
            step = "Unsupported ARGB stipple";
            if (grGetProcAddress("grStippleMode") || grGetProcAddress("grStipplePattern")) return FALSE;
        }
        if (stats32_test && !counters32()) return FALSE;
        if (no_stats32) {
            step = "Unsupported ARGB counters";
            if (grReset(0x1d) || !unavailable32()) return FALSE;
        }
        if (history_test && !check_scanout(i)) return FALSE;
        if (no_history32) {
            step = "Unsupported RGBA swap history";
            int count = -1, recent[8];
            for (unsigned j = 0; j < 8; ++j) recent[j] = -1;
            if (grGet(0x12, 4, &count) || count != -1 || grGet(0x22, 32, recent)) return FALSE;
            for (unsigned j = 0; j < 8; ++j) if (recent[j] != -1) return FALSE;
        }
        if (!rgba_scene(mask)) return FALSE;
        if (i == 2) hold_screen();
        if (!grSstWinClose(context) || grSstWinClose(context) || grSelectContext(context)) return FALSE;
    }
    return TRUE;
}

// A1R5G5B5 lives in the color page. The alpha test and blend still
// see all eight source bits, while Z has its own 16-bit surface.
static BOOL page_word3(unsigned page, unsigned x, unsigned y, WORD expected)
{
    WORD value = 0;
    if (!grLfbReadRegion(page, x, y, 1, 1, sizeof value, &value)) return FALSE;
    if (value != expected) {
        failed_x = x; failed_y = y; wanted = expected; actual = value;
        return FALSE;
    }
    ++samples;
    return TRUE;
}

static const DWORD rgb15[] = {0xf84c20, 0x38d090, 0x3880f8, 0xf8b840};
static const WORD words15[] = {0x7d24, 0x1f52, 0x1e1f, 0x7ee8};

static BOOL present15(unsigned height)
{
#ifdef RS_GLIDE_HOLD
    if (width == 1024) SetCursor(NULL);
#endif
    grBufferSwap(0);
    ++frames;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned x = width/4 * (i%4) + width/8, y = height/2 * (i/4) + height/4;
        if (!page_word3(FRONT, x, y, words15[i%4] | (i < 4 ? 0 : 0x8000))) return FALSE;
    }
    return TRUE;
}

static BOOL scene15(void)
{
    unsigned height = width * 3/4;
    int bits[4];
    step = "1555 channels";
    if (grGet(2, 16, bits) != 16 || bits[0] != 5 || bits[1] != 5 || bits[2] != 5 || bits[3] != 1 ||
        grGet(1, 4, bits) != 4 || bits[0] != 16) return FALSE;
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    grDitherMode(0);
    grColorMask(TRUE, FALSE);
    grBufferClear(0xff00ff00, 127, 0x4321);
    step = "1555 clear";
    if (!page_word3(BACK, 1, 1, 0x03e0) || !page_word3(AUX_BUFFER, 1, 1, 0x4321)) return FALSE;
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    for (unsigned i = 0; i < 16; ++i) {
        unsigned x = LEFT + (i%8)*SIDE, y = TOP + (i/8)*SIDE;
        grClipWindow(x, y, x + SIDE, y + SIDE);
        grBufferClear(0x00ff00, i & 1 ? 128 : 127, 0x4321);
        grAlphaBlendFunction(3, 7, i & 4 ? 0 : 4, i & 8 ? 4 : 0);
        if (i == 13) {
            grGlideGetState(saved);
            grAlphaBlendFunction(4, 0, 4, 0);
            grGlideSetState(saved);
        }
        tile(i, i & 2 ? 0x80ff0000 : 0x7fff0000);
    }
    grClipWindow(0, 0, width, height);
    step = "1555 blend";
    if (!grLfbReadRegion(BACK, LEFT, TOP, W, 2*SIDE, sizeof pixels[0], pixels)) return FALSE;
    for (unsigned y = 0; y < 2*SIDE; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned i = x/SIDE + 8*(y/SIDE);
        unsigned bit = ((i & 2) && !(i & 4)) || ((i & 1) && (i & 8));
        unsigned expected = (i & 1 ? 0x7c00 : 0x03e0) | (bit << 15);
        if (pixels[y][x] != expected) {
            failed_x = x; failed_y = y; wanted = expected; actual = pixels[y][x];
            return FALSE;
        }
        ++samples;
    }
    step = "1555 mask";
    grColorMask(FALSE, TRUE);
    grBufferClear(0x00ff00ff, 255, 0x3456);
    if (!page_word3(BACK, LEFT+SIDE, TOP, 0x7c00) || !page_word3(AUX_BUFFER, LEFT, TOP, 0x3456)) return FALSE;
    grColorMask(TRUE, TRUE);
    grAlphaBlendFunction(4, 0, 4, 0);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    grBufferSwap(0);
    ++frames;
    step = "1555 front";
    grBufferClear(0x000000ff, 255, 0);
    if (!page_word3(FRONT, LEFT+SIDE, TOP, 0x7c00) || !page_word3(BACK, 2, 2, 0x801f)) return FALSE;
    step = "1555 regions";
    WORD white = 0xffff;
    grLfbConstantAlpha(127);
    if (!grLfbWriteRegion(BACK, 3, 5, 0, 1, 1, FALSE, 2, &white) ||
        !page_word3(BACK, 3, 5, 0x7fff)) return FALSE;
    DWORD pair = 0x2a3b83e0;
    if (!grLfbWriteRegion(BACK, 4, 5, 14, 1, 1, FALSE, 4, &pair) ||
        !page_word3(BACK, 4, 5, 0x83e0) || !page_word3(AUX_BUFFER, 4, 5, 0x2a3b)) return FALSE;
    step = "1555 locks";
    Mapping2 view = {.size = sizeof view};
    if (!grLfbLock(READ_BUFFER, BACK, 0xff, 1, FALSE, &view) ||
        view.format != 2 || view.stride < 2*width ||
        ((WORD *)((BYTE *)view.pixels + (height-6)*view.stride))[4] != 0x83e0 ||
        !grLfbUnlock(READ_BUFFER, BACK)) return FALSE;
    ++samples;
    if (!grLfbLock(WRITE_BUFFER, BACK, 0xff, 0, FALSE, &view) ||
        view.format != 2 || view.stride < 2*width) return FALSE;
    ((WORD *)view.pixels)[3] = 0x1234;
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || !page_word3(BACK, 3, 0, 0x1234)) return FALSE;
    step = "1555 pipeline";
    DWORD colors[2] = {0x80ff0000, 0x7fff0000};
    grAlphaBlendFunction(3, 7, 4, 0);
    if (!grLfbWriteRegion(BACK, 3, 5, 5, 2, 1, TRUE, 8, colors) ||
        !page_word3(BACK, 3, 5, 0xffff) || !page_word3(BACK, 4, 5, 0x7c00) ||
        !page_word3(AUX_BUFFER, 4, 5, 0x2a3b)) return FALSE;
    grAlphaBlendFunction(4, 0, 4, 0);
    grBufferSwap(0);
    ++frames;
    step = "1555 display";
    for (unsigned i = 0; i < 8; ++i) {
        unsigned x = width/4 * (i%4), y = height/2 * (i/4);
        grClipWindow(x, y, x + width/4, y + height/2);
        grBufferClear(rgb15[i%4], i < 4 ? 0 : 255, 0);
    }
    grClipWindow(0, 0, width, height);
    return present15(height);
}

static BOOL screens15(HWND window)
{
    static const unsigned modes[] = {7, 8, 12}, widths[] = {640, 800, 1024};
    OpenExt3 open = (OpenExt3)grGetProcAddress("grSstWinOpenExt");
    if (!open) { missing_extension = "ARGB1555"; return FALSE; }
    for (unsigned i = 0; i < 3; ++i) {
        width = widths[i];
        step = "1555 open";
        unsigned context = open(window, modes[i], 0, 0, 0, 4, i == 1 ? 3 : 2, 1);
        if (!context || !setup3(context) || !scene15()) return FALSE;
        if (i == 2) hold_screen();
        if (!grSstWinClose(context)) return FALSE;
    }
    return TRUE;
}
