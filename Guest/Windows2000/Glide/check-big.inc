/* Large Glide 3 textures in a real context. Check texel centres,
 * 12 levels, split uploads and all four high TEXUMA addresses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
API(unsigned, grTexCalcMemRequired, int, int, int, int);

static WORD big_pixel(unsigned slot)
{
    static const WORD expected[32] = {
        0xf800, 0x07e0, 31, 0x07ff,
        0xf800, 0x07e0, 31, 0xffe0, 0x07ff, 0xf81f, 0xffff, 31, 0x07e0, 0xffe0, 31, 0xf800,
        0x07ff, 0x07e0,
        0x07e0, 0xffe0, 0xffe0, 0xf800, 31, 0x07ff,
        0xffe0, 31, 0x7800, 0x03e0, 0x000f, 0xf800, 0x07e0, 31
    };
    return expected[slot-40];
}

static void big_lod(unsigned slot, unsigned level)
{
    // S spans 256 units even when the texture has 2048 columns.
    draw(slot, ~0u, 0, 1, (float)((SIDE / 8) << level), 0, FALSE);
}

static BOOL big_surface(void)
{
    typedef BOOL (WINAPI *Extent)(const Texture2 *, unsigned *, unsigned *, unsigned *);
    Extent extent = (Extent)grGetProcAddress("grSurfaceCalcTextureWHDExt");
    Texture2 square = {0, 11, 0, ARGB8888, NULL};
    Texture2 short_chain = {6, 10, 3, RGB565, NULL};
    Texture2 blocks = {0, 4, 3, ARGB_CMP_FXT1, NULL};
    Texture2 bad = {8, 4, 0, A8, NULL};
    unsigned w = 0, h = 0, d = 0;
    return extent && extent(&square, &w, &h, &d) && w == 3072 && h == 2048 && d == 32 &&
           extent(&short_chain, NULL, &h, &d) && h == 192 && d == 16 &&
           extent(&blocks, &w, &h, &d) && w == 16 && h == 20 && d == 4 &&
           !extent(&bad, &w, &h, &d) && w == 16 && h == 20 && d == 4;
}

static BOOL big_size(void)
{
    int n;
    Texture2 t = {0, 11, 0, RGB565, NULL};
    return big_surface() && grGet(0x0a, 4, &n) == 4 && n == 2048 &&
           grTexTextureMemRequired(3, &t) == 11184816 &&
           grTexCalcMemRequired(0, 11, 0, ARGB8888) == 22369632 &&
           !grTexCalcMemRequired(0, 12, 0, RGB565);
}

static BOOL big_tiles(void)
{
    if (!big_size() || !uma_size(16u << 20)) return FALSE;
    enum { MB = 1u << 20 };
    static const unsigned base[] = {24*MB, 21*MB, 23*MB, 18*MB};
    static const WORD colors[12] = {
        0xf800, 0x07e0, 31, 0xffe0, 0x07ff, 0xf81f, 0xffff, 31, 0x07e0, 0xffe0, 31, 0xf800
    };
    static WORD row[2048];
    BYTE initial[sizeof saved];
    grGlideGetState(initial);
    grEnable(6);
    if (!uma_size(32*MB)) return FALSE;
    grColorCombine(3, 8, 0, 1, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grTexFilterMode(0, 0, 0);
    grTexClampMode(0, 1, 1);
    grTexMipMapMode(0, 1, FALSE);
    grTexLodBiasValue(0, .25f);
    grTexMultibase(0, TRUE);

    // A contiguous chain at 24 MiB would run off the end. Write
    // from TMU1 and read through the four registers on TMU0.
    Texture2 chain = {0, 11, 0, RGB565, NULL};
    for (int i = 0; i < 12; ++i) {
        int r = i < 3 ? i : 3;
        Texture2 part = {r == 3 ? 0 : 11-r, 11-r, 0, RGB565, NULL};
        if (i == r) grTexMultibaseAddress(0, 7-r, base[r], 3, &part);
        for (int x = 0; x < (2048 >> i); ++x) row[x] = colors[i];
        grTexDownloadMipMapLevelPartial(1, base[r], 11-i, 11-r, 0, RGB565, 3, row, 0, 0);
    }
    row[1024] = 0x07e0;
    grTexDownloadMipMapLevelPartial(1, base[0], 11, 11, 0, RGB565, 3, row, 1024, 1024);
    row[2047] = 31;
    grTexDownloadMipMapLevelPartial(1, base[0], 11, 11, 0, RGB565, 3, row, 2047, 2047);
    grTexSource(0, base[0], 3, &chain);
    draw(40, ~0u, 0, 1, .0625f, .0625f, FALSE);
    draw(41, ~0u, 0, 1, 128.0625f, 128.0625f, FALSE);
    draw(42, ~0u, 0, 1, 255.9375f, 255.9375f, FALSE);
    row[2047] = 0x07ff;
    grTexDownloadMipMapLevelPartial(1, base[0], 11, 11, 0, RGB565, 3, row, 2047, 2047);
    draw(43, ~0u, 0, 1, 255.9375f, 255.9375f, FALSE);
    for (unsigned i = 0; i < 12; ++i) big_lod(44+i, i);
    saved[state_bytes] = 0x87;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x87) return FALSE;
    for (int x = 0; x < 1024; ++x) row[x] = 0x07ff;
    grTexDownloadMipMapLevelPartial(1, 16*MB, 10, 10, 0, RGB565, 3, row, 0, 0);
    grTexMultibaseAddress(0, 6, 16*MB, 3, &chain);
    grTexMultibaseAddress(0, 6, 30*MB+8, 3, &chain);
    big_lod(56, 1);
    grDisable(6);
    grGlideSetState(saved);
    if (!uma_size(32*MB)) return FALSE;
    big_lod(57, 1);

    // LOG2 11 belongs to ODD. A request for a missing finer
    // level must advance to the next resident coarser one.
    grTexMultibase(0, FALSE);
    Texture2 narrow = {7, 11, 3, RGB565, NULL};
    for (unsigned mask = 1; mask <= 2; ++mask) {
        for (int i = 0; i < 5; ++i) {
            for (int x = 0; x < (2048 >> i); ++x) row[x] = colors[i];
            grTexDownloadMipMapLevelPartial(0, 8*MB, 11-i, 11, 3, RGB565, mask, row, 0, 0);
        }
        grTexSource(0, 8*MB, mask, &narrow);
        unsigned first = mask == 1 ? 58 : 61;
        big_lod(first, 0);
        big_lod(first+1, mask == 1 ? 2 : 1);
        big_lod(first+2, 4);
        // Request the same missing levels on the TMU shader path.
        grTexDetailControl(0, -32, 0, 0);
        grTexCombine(0, 9, 4, 9, 4, FALSE, FALSE);
        big_lod(63+mask, mask == 1 ? 2 : 1);
        grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    }
    grTexCombine(0, 9, 4, 9, 4, FALSE, FALSE);
    for (unsigned i = 0; i < 3; ++i) {
        // Exactly one texel per pixel at each new top. With scale 7,
        // bias = top + 1 supplies 128/255 and bias = top supplies 0.
        int exp = 11-i;
        Texture2 top = {exp, exp, 0, RGB565, NULL};
        grTexSource(0, base[i], 3, &top);
        grTexDetailControl(0, i+1, 7, 1.f);
        big_lod(66+i, i);
        grTexDetailControl(0, i, 7, 1.f);
        big_lod(69+i, i);
    }
    grGlideSetState(initial);
    return uma_size(16*MB);
}
