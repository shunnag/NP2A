/* Count actual 32x32 tiles, including the shared diagonal. Exercise
 * the public ABI without importing any display protocol declarations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL stats_test;
static char stats_error[164];
#ifndef RS_GLIDE3
API(void, grSstResetPerfStats, void);
API(void, grSstPerfStats, DWORD *);
#endif

static BOOL reset_perf(void)
{
#ifdef RS_GLIDE3
    int old = -1;
    return !grGet(0x1d, 4, &old) && !grGet(0x1b, 3, &old) && old == -1 && grReset(0x1d);
#else
    grSstResetPerfStats();
    return TRUE;
#endif
}

static BOOL perf_is(unsigned input, unsigned chroma, unsigned depth, unsigned alpha, unsigned output)
{
    DWORD result[7] = {0x12345678, ~0u, ~0u, ~0u, ~0u, ~0u, 0x89abcdef};
#ifdef RS_GLIDE3
    const unsigned ids[] = {0x1b, 0x19, 0x1a, 0x18, 0x1c};
    for (unsigned i = 0; i < 5; ++i) {
        int value = -1;
        if (grGet(ids[i], sizeof value, &value) != sizeof value) return FALSE;
        result[i+1] = (DWORD)value;
    }
#else
    grSstPerfStats(NULL);
    grSstPerfStats(result+1);
    if (result[1] == ~0u) {
        lstrcpyA(stats_error, "Glide pixel counters unavailable");
        return FALSE;
    }
#endif
    if (result[0] != 0x12345678 || result[6] != 0x89abcdef) return FALSE;
    DWORD expected[] = {input, chroma, depth, alpha, output};
    for (unsigned i = 0; i < 5; ++i) if (result[i+1] != expected[i]) {
        wsprintfA(stats_error, "%s / %u wide / field %u\r\nExpected %u, got %u\r\nIn %u key %u Z %u alpha %u out %u",
                  step, width, i, expected[i], result[i+1], result[1], result[2], result[3], result[4], result[5]);
        return FALSE;
    }
    return TRUE;
}

static BOOL check_pixel_stats(void)
{
    enum { N = SIDE*SIDE };
    step = "Pixel reset";
    if (!reset_perf()) {
        lstrcpyA(stats_error, "Glide pixel counter reset unavailable");
        return FALSE;
    }
    if (!perf_is(0, 0, 0, 0, 0)) return FALSE;
    step = "Pixel clear";
    grDepthBufferMode(1);
    grDepthMask(TRUE);
    grClipWindow(LEFT, TOP, LEFT + 2*SIDE, TOP + SIDE);
    grBufferClear(0, 0, 65535);
    if (!perf_is(0, 0, 0, 0, 2*N)) return FALSE;
    step = "Pixel tests";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    grDepthBufferFunction(1);
    draw(0, 0xff00ff00, 1000, 1, 0, 0, FALSE);
    draw(0, 0xff0000ff, 2000, 1, 0, 0, FALSE);
    grAlphaTestReferenceValue(128);
    grAlphaTestFunction(4);
    tile(1, 0x2000ff00);
    grChromakeyValue(0xffff00ff);
    grChromakeyMode(1);
    tile(1, 0xffff00ff);
    if (!perf_is(4*N, N, N, N, 3*N)) return FALSE;
    step = "Pixel constant key";
    grConstantColorValue(0x00ff00ff);
    grColorCombine(1, 0, 0, 2, FALSE);
    tile(1, 0xffffff00);
    if (!perf_is(5*N, 2*N, N, N, 3*N)) return FALSE;

    step = "Pixel LFB";
    WORD row[3] = {0xf800, 0x07e0, 0x001f};
    if (!grLfbWriteRegion(BACK, 7, 4, 0, 3, 1,
#ifdef RS_GLIDE3
                          FALSE,
#endif
                          6, row)) return FALSE;
    Mapping2 m = {.size = sizeof m};
    if (!grLfbLock(WRITE_BUFFER, BACK, 0, 0, FALSE, &m)) return FALSE;
    volatile WORD *pixels = m.pixels;
    volatile WORD *previous = (volatile WORD *)((BYTE *)m.pixels + 4*m.stride);
    BOOL intact = previous[7] == row[0] && previous[8] == row[1] && previous[9] == row[2];
    pixels[0] = pixels[1] = pixels[2] = 0x1234;
    pixels[1] = 0x1234;
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || !intact) return FALSE;
    // Re-lock the back buffer twice in the same format, replace the
    // scratch texture with a wider one, then return to RGB565.
    step = "Pixel repeated locks";
    for (unsigned i = 0; i < 4; ++i) {
        if (!grLfbLock(WRITE_BUFFER, BACK, i == 2 ? 5 : 0, 0, FALSE, &m)) return FALSE;
        if (i == 2) {
            volatile DWORD *wide = m.pixels;
            intact = wide[0] == 0xffff0000;
            wide[0] = 0xff0000ff;
        } else {
            pixels = m.pixels;
            intact = pixels[0] == (i == 0 ? 0x1234 : i == 1 ? 0xf800 : 0x001f);
            pixels[0] = 0xf800;
        }
        if (!grLfbUnlock(WRITE_BUFFER, BACK) || !intact) return FALSE;
    }
    if (!perf_is(5*N, 2*N, N, N, 3*N+11)) return FALSE;
    step = "Pixel discard before reset";
    tile(1, 0xffffff00);
    return reset_perf() && perf_is(0, 0, 0, 0, 0);
}

#ifdef RS_GLIDE3
static BOOL unavailable32(void)
{
    for (unsigned id = 0x18; id <= 0x1c; ++id) {
        int value = -1;
        if (grGet(id, 4, &value) || value != -1) return FALSE;
    }
    return TRUE;
}

// Each initial word is red in one of four byte layouts. Copy it twice
// to its neighbour, then write it back in place. A shadow diff cannot
// distinguish either repeated store from an untouched pixel.
static BOOL raw_colours32(void)
{
    enum { N = SIDE*SIDE };
    static const unsigned formats[] = {5, 4, 0, 1, 2};
    static const unsigned layouts[] = {0, 5, 10, 15};
    static const DWORD rgb[] = {0xc1ff0000, 0x55271639, 0x1bc0a527};
    unsigned writes = 0;
    grLfbConstantAlpha(0x80);
    grStipplePattern(0);
    grStippleMode(1);
    for (unsigned f=0; f<5; ++f) {
        unsigned fmt = formats[f];
        unsigned bytes = fmt < 4 ? 2 : 4;
        for (unsigned j=0; j<8; ++j) {
            step = "ARGB raw seed";
            grLfbWriteColorFormat(0);
            grLfbWriteColorSwizzle(FALSE,FALSE);
            if (!grLfbWriteRegion(BACK, 4, 4, 5, 3, 1, FALSE, 12, rgb)) return FALSE;
            unsigned layout = layouts[j/2], origin = j & 1, red;
            if (bytes == 2) {
                red = layout & 1 ? 31 : fmt ? 0x7c00 : 0xf800;
                if (fmt && (layout & 2)) red = (red << 1) | (fmt == 2);
                else if (fmt == 2) red |= 0x8000;
                if (layout & 4) red = __builtin_bswap16((WORD)red);
            } else {
                red = layout & 1 ? 255 : 0xff0000;
                if (fmt == 5) red |= 0xc1000000;
                if (layout & 2) red = (red << 8) | (red >> 24);
                if (layout & 8) red = (red << 16) | (red >> 16);
                if (layout & 4) red = __builtin_bswap32(red);
            }
            grLfbWriteColorFormat(layout & 3);
            grLfbWriteColorSwizzle(!!(layout & 4), !!(layout & 8));
            Mapping2 m = {.size = sizeof m};
            if (!grLfbLock(WRITE_BUFFER, BACK, fmt, origin, FALSE, &m) ||
                m.format != fmt || m.stride < bytes*width || m.origin != origin || !unavailable32()) return FALSE;
            BYTE *ptr = (BYTE *)m.pixels + m.stride * (origin ? width*3/4-5 : 4) + bytes*4;
            if (bytes == 2) {
                volatile WORD *p = (volatile WORD *)ptr;
                unsigned x = !!(layout & 4) ^ !!(layout & 8);
                actual = p[x];
                p[x^1] = (WORD)red;
                p[x^1] = (WORD)red;
                p[x] = (WORD)red;
            } else {
                volatile DWORD *p = (volatile DWORD *)ptr;
                actual = p[0];
                p[1] = red;
                p[1] = red;
                p[0] = red;
            }
            if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
            if (actual != red) {
                wanted = red; failed_x = fmt; failed_y = layout;
                return FALSE;
            }
            step = "ARGB raw writes";
            DWORD color = fmt == 5 ? rgb[0] : fmt == 2 ? 0xffff0000 : 0x80ff0000;
            if (!rgba_pixel(BACK,4,4,color) || !rgba_pixel(BACK,5,4,color) ||
                !rgba_pixel(BACK,6,4,rgb[2])) return FALSE;
            if (no_raw32) return unavailable32();
            writes += 6;
        }
        if (!perf_is(6*N,N+1,N+1,N+1,4*N+4+writes)) return FALSE;
    }
    return TRUE;
}

// Read real ARGB and S8Z24 values back through the public API. Each
// lock edits two pixels, one twice. Pixel 2 is the untouched neighbour.
static BOOL raw_depth32(void)
{
    enum { N = SIDE*SIDE, X = LEFT+4, Y = TOP+4 };
    static const unsigned formats[] = {8, 15, 12, 13, 14};
    static const unsigned layouts[] = {0, 5, 10, 15};
    static const DWORD rgb[] = {0xc1fb0307, 0x55271639, 0x1bc0a527};
    unsigned writes = 4*N + 4 + 5*8*6; // The colour probe ran first.
    for (unsigned f = 0; f < 5; ++f) {
        unsigned fmt = formats[f], page = f < 2 ? AUX_BUFFER : BACK;
        unsigned bytes = fmt == 15 ? 2 : 4;
        for (unsigned j = 0; j < 8; ++j) {
            step = "Raw AUX seed";
            grLfbWriteColorFormat(0);
            grLfbWriteColorSwizzle(FALSE,FALSE);
            DWORD z[] = {0x12457800, f < 2 ? 0x23458c00 : 0xd16f8c00, 0x65432100};
            if (!grLfbWriteRegion(BACK, X, Y, 5, 3, 1, FALSE, 12, rgb) ||
                !grLfbWriteRegion(AUX_BUFFER, X, Y, 8, 3, 1, FALSE, 12, z)) return FALSE;
            unsigned layout = layouts[j/2], origin = j & 1, seed = 0, value = 0;
            if (fmt == 8) {
                seed = 0x12457863;
                value = 0xd16f7ea2;
            } else if (fmt == 15) {
                seed = 0x1245;
                value = 0xd16f;
            } else {
                unsigned red = layout & 1 ? 31 : fmt == 12 ? 0xf800 : 0x7c00;
                if (fmt != 12 && (layout & 2)) red = (red << 1) | (fmt == 14);
                else if (fmt == 14) red |= 0x8000;
                seed = 0x12450000 | red;
                value = 0xd16f0000 | red;
                if (fmt == 13) value |= layout & 2 ? 1 : 0x8000;
            }
            if (bytes == 4 && (layout & 8)) {
                seed = (seed >> 16) | (seed << 16);
                value = (value >> 16) | (value << 16);
            }
            if (layout & 4) {
                seed = bytes == 4 ? __builtin_bswap32(seed) : __builtin_bswap16((WORD)seed);
                value = bytes == 4 ? __builtin_bswap32(value) : __builtin_bswap16((WORD)value);
            }
            grLfbWriteColorFormat(layout & 3);
            grLfbWriteColorSwizzle(!!(layout & 4), !!(layout & 8));
            Mapping2 m = {.size = sizeof m};
            if (!grLfbLock(WRITE_BUFFER, page, fmt, origin, FALSE, &m) ||
                m.format != fmt || m.origin != origin || m.stride < width*bytes || !unavailable32()) return FALSE;
            BYTE *ptr = (BYTE *)m.pixels + m.stride*(origin ? width*3/4-1-Y : Y) + bytes*X;
            if (bytes == 2) {
                volatile WORD *p = (volatile WORD *)ptr;
                unsigned x = !!(layout & 4) ^ !!(layout & 8);
                actual = p[x];
                p[x] = (WORD)value;
                p[x^1] = (WORD)value;
                p[x^1] = (WORD)value;
            } else {
                volatile DWORD *p = (volatile DWORD *)ptr;
                actual = p[0];
                p[0] = value;
                p[1] = value;
                p[1] = value;
            }
            if (!grLfbUnlock(WRITE_BUFFER, page)) return FALSE;
            if (actual != seed) {
                wanted = seed; failed_x = fmt; failed_y = layout;
                return FALSE;
            }
            step = "Raw AUX stores";
            DWORD c = f < 2 ? rgb[1] : fmt == 14 ? 0xffff0000 : 0x80ff0000;
            DWORD a = fmt == 8 ? 0x63d16f7e : 0x63d16fd1;
            DWORD b = f < 2 ? a : 0x63d16f8c;
            DWORD expected[] = {rgb[0], c, rgb[2], a, b, 0x63654321}, read[6];
            if (!grLfbReadRegion(BACK, X, Y, 3, 1, 12, read) ||
                !grLfbReadRegion(AUX_BUFFER, X, Y, 3, 1, 12, read+3)) return FALSE;
            for (unsigned k = 0; k < 6; ++k) {
                if (read[k] != expected[k]) {
                    actual = read[k]; wanted = expected[k]; failed_x = fmt; failed_y = k;
                    return FALSE;
                }
                ++samples;
            }
            writes += 9;
            if (no_rawz32 && !unavailable32()) return FALSE;
        }
        if (!no_rawz32 && !perf_is(6*N,N+1,N+1,N+1,writes)) return FALSE;
    }
    return TRUE;
}

static BOOL counters32(void)
{
    enum { N = SIDE*SIDE };
    FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
    FuncExt3 func = (FuncExt3)grGetProcAddress("grStencilFuncExt");
    WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
    OpExt3 op = (OpExt3)grGetProcAddress("grStencilOpExt");
    if (!clear || !func || !write || !op) {
        missing_extension = "ARGB8888 counters with D24S8";
        return FALSE;
    }
    BYTE initial[512];
    grGlideGetState(initial);
    step = "ARGB reset";
    if (!reset_perf() || !perf_is(0,0,0,0,0)) return FALSE;
    grEnable(7);
    grDepthBufferMode(1);
    grDepthMask(TRUE);
    write(255);
    op(0,0,0);
    grClipWindow(LEFT, TOP, LEFT + 2*SIDE, TOP + SIDE);
    clear(0, 0, 0xffffff, 0x63);
    if (!perf_is(0,0,0,0,2*N)) return FALSE;

    // Two adjacent triangles for each outcome. The sixth draw passes
    // with a depth write and all four colour channels masked off.
    step = "ARGB fragments";
    grColorCombine(1, 0, 0, 0, FALSE);
    grAlphaCombine(1, 0, 0, 0, FALSE);
    func(2, 0x63, 255);
    grDepthBufferFunction(7);
    tile(0, 0xff00ff00);
    grDepthBufferFunction(0);
    tile(0, 0xff0000ff);
    func(2, 0x36, 255);
    tile(0, 0xff00ffff);
    func(2, 0x63, 255);
    grDepthBufferFunction(7);
    grAlphaTestReferenceValue(128);
    grAlphaTestFunction(4);
    tile(1, 0x2000ff00);
    grChromakeyValue(0xffff00ff);
    grChromakeyMode(1);
    tile(1, 0xffff00ff);
    grColorMask(FALSE, FALSE);
    tile(0, 0xffffff00);
    if (!perf_is(6*N,N,N,N,4*N) || !rgba_pixel(BACK, LEFT, TOP, 0xff00ff00)) return FALSE;

    step = "ARGB LFB tests";
    grColorMask(TRUE, TRUE);
    DWORD row[] = {0xffff00ff, 0x20336699, 0xff123456};
    if (!grLfbWriteRegion(BACK, LEFT, TOP, 5, 3, 1, TRUE, 12, row) ||
        !rgba_pixel(BACK, LEFT+2, TOP, row[2])) return FALSE;
    grDepthBufferFunction(0);
    if (!grLfbWriteRegion(BACK, LEFT, TOP, 5, 1, 1, TRUE, 4, row+2)) return FALSE;
    func(2, 0x36, 255);
    if (!grLfbWriteRegion(BACK, LEFT, TOP, 5, 1, 1, TRUE, 4, row+2)) return FALSE;
    if (!perf_is(6*N,N+1,N+1,N+1,4*N+1)) return FALSE;
    step = "ARGB raw region";
    if (!grLfbWriteRegion(BACK, 4, 4, 5, 3, 1, FALSE, 12, row) ||
        !perf_is(6*N,N+1,N+1,N+1,4*N+4)) return FALSE;

    if ((raw32_test || no_raw32 || rawz32_test || no_rawz32) && !raw_colours32()) return FALSE;
    if (rawz32_test || no_rawz32) {
        if (!raw_depth32()) return FALSE;
    } else {
        // Legacy probes work with either an observed or a staged AUX
        // lock. An active lock must never publish a partial interval.
        step = "ARGB raw depth lock";
        Mapping2 m = {.size = sizeof m};
        grLfbWriteColorSwizzle(FALSE, FALSE);
        if (!grLfbLock(WRITE_BUFFER, AUX_BUFFER, 8, 0, FALSE, &m) || !unavailable32()) return FALSE;
        volatile DWORD *p = m.pixels;
        p[0] = 0x12345600;
        p[0] = 0x12345600;
        if (!grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    }
    if (!reset_perf() || !perf_is(0,0,0,0,0)) return FALSE;
    grGlideSetState(initial);
    return TRUE;
}
#endif
