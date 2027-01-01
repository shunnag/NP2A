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

    // An ordinary raw pointer can be written twice at the same address.
    // A region size or a comparison at unlock cannot count these writes.
    step = "ARGB raw lock";
    Mapping2 m = {.size = sizeof m};
    if (!grLfbLock(WRITE_BUFFER, BACK, 5, 0, FALSE, &m)) return FALSE;
    volatile DWORD *p = m.pixels;
    p[0] = row[2];
    p[0] = row[2];
    if (!grLfbUnlock(WRITE_BUFFER, BACK) || !unavailable32() || !reset_perf() ||
        !perf_is(0,0,0,0,0)) return FALSE;
    grGlideSetState(initial);
    return TRUE;
}
#endif
