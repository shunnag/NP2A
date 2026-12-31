/* Exercise both extension lookups and the three RGB sources. Use
 * neighbours indistinguishable after conversion to the 565 buffer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef void (WINAPI *Range3)(DWORD, DWORD, unsigned);
typedef void (WINAPI *RangeMode3)(unsigned);

static BOOL range_tiles(void)
{
    Range3 box = (Range3)grGetProcAddress("grChromaRangeExt");
    RangeMode3 enable = (RangeMode3)grGetProcAddress("grChromaRangeModeExt");
    if (!box || !enable) return FALSE;
    // Red and green go down and blue goes up. Include the endpoints,
    // even when the input and reference alpha values differ.
    box(0x11608020, 0x99202080, 0);
    enable(1);
    grColorCombine(1, 0, 0, 2, FALSE);
    grConstantColorValue(0xff208080);
    tile(40, 0xffff0000);
    grConstantColorValue(0xff1f8080);
    tile(41, 0xff00ff00);
    grConstantColorValue(0x00208080);
    saved[state_bytes] = 0x5b;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x5b) return FALSE;
    enable(0);
    tile(42, 0xffffffff);
    box(0, 0, 0);
    grGlideSetState(saved);
    tile(42, 0xffff0000);

    // Green crosses the lower rounding boundary a quarter of the
    // way across the varying-W tile. Compare before replacing by yellow.
    box(0xc801ff, 0xff02aa, 0);
    grConstantColorValue(0xffffff00);
    grColorCombine(1, 0, 1, 0, FALSE);
    tile(43, 0xffff00ff);

    // A matching magenta texel must leave depth untouched. Keep the
    // single key enabled independently when turning the range off.
    grColorCombine(1, 0, 0, 1, FALSE);
    box(0x8020ff, 0xff00a0, 0);
    grChromakeyMode(1);
    grDepthMask(TRUE);
    grDepthBufferMode(1);
    draw(44, 0xffff0000, 50, 1, 64, 64, FALSE);
    enable(0);
    draw(44, 0xffffff00, 2000, 1, 64, 64, FALSE);
    grDepthBufferMode(0);
    grDepthMask(FALSE);
    grChromakeyValue(0xffff00ff);
    tile(45, 0xffff0000);
    grChromakeyMode(0);

    // Red values 248 and green 16/17 pack identically. Only 17
    // lies outside the range. Test the actual pixel-pipeline lock.
    step = "Range LFB";
    box(0xff0070, 0xe010ff, 0);
    enable(1);
    static DWORD stripe[SIDE][SIDE];
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < SIDE; ++x)
        stripe[y][x] = x < SIDE/2 ? 0xfff8107f : 0xfff8117f;
    if (!grLfbWriteRegion(BACK, LEFT + 6*SIDE, TOP + 5*SIDE, 5, SIDE, SIDE, TRUE,
                          sizeof stripe[0], stripe)) return FALSE;

    // Test the result of both TMUs (yellow times cyan) before the
    // framebuffer selects the vertex. Compare two adjacent upper bounds.
    step = "Range TMUs";
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    WORD a[] = {0xffe0, 0xffff, 0xffff, 0xffff};
    WORD b[] = {0xffff, 0x83ff, 0xffff, 0xffff};
    Texture2 map = {LOD_2, LOD_2, SQUARE, ARGB1555, a};
    grTexFilterMode(0, 0, 0);
    grTexFilterMode(1, 0, 0);
    grTexDownloadMipMap(0, 0, 3, &map);
    grTexSource(0, 0, 3, &map);
    map.pixels = b;
    grTexDownloadMipMap(1, 0, 3, &map);
    grTexSource(1, 0, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 1, 3, 1, FALSE, FALSE);
    grDepthMask(TRUE);
    grDepthBufferMode(1);
    box(0x00ff00, 0x400040, 0);
    draw(47, 0xffff0000, 50, 1, 64, 64, FALSE);
    box(0x00fe00, 0x400040, 0);
    draw(47, 0xff00ff00, 2000, 1, 64, 64, FALSE);
    grDepthBufferMode(0);
    grDepthMask(FALSE);
    enable(0);
    grTexCombine(1, 0, 0, 0, 0, FALSE, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grGlideSetVertexLayout(layout_bytes);
    grColorCombine(1, 0, 0, 0, FALSE);
    return TRUE;
}

static WORD range_pixel(unsigned slot, unsigned x)
{
    const WORD colors[] = {0, 0x07e0, 0xffff, 0, 0xffe0, 0, 0, 0x07e0};
    if (slot == 43 && x % SIDE < SIDE/4) return 0xffe0;
    if (slot == 46 && x % SIDE >= SIDE/2) return 0xf88f;
    return colors[slot - 40];
}
