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
