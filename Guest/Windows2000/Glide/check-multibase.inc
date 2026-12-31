/* Four independent texture regions, rendered through both public ABIs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
API(void, grTexMultibase, unsigned, BOOL);
API(void, grTexMultibaseAddress, unsigned, unsigned, unsigned, unsigned, const Texture2 *);

static WORD multibase_pixel(unsigned slot)
{
    static const WORD expected[24] = {
        0xf800, 0x07e0, 0x001f, 0xffe0, 0x07ff, 0xf81f, 0xffff, 0x001f,
        0x07e0, 0x07e0, 0xffe0, 0xffe0, 0x07e0, 0x07ff, 0xffe0, 0x07ff,
        0xf800, 0xffff, 0xf800, 0x07ff, 0xf81f, 0x07ff, 0x001f, 0xffff
    };
    return expected[slot - 40];
}

static int multi_lod(int level)
{
#ifdef RS_GLIDE3
    return 8 - level;
#else
    return level;
#endif
}

static unsigned multi_range(unsigned region)
{
#ifdef RS_GLIDE3
    return 3 - region;
#else
    return region;
#endif
}

static void multi_draw(unsigned slot, unsigned lod)
{
    // One texel per pixel at level 0. Double the horizontal footprint
    // per step, keeping the first row selected for partial uploads.
    draw(slot, ~0u, 0, 1, (float)(SIDE << lod), 0, FALSE);
}

static BOOL multibase_tiles(void)
{
    step = "TMU multiple base addresses";
    static WORD data[87381];
    static const WORD color[9] = {0xf800,0x07e0,31,0xffe0,0x07ff,0xf81f,0xffff,31,0x07e0};
    // Place levels 256 and 64 exactly against the ends of two 2 MiB
    // banks. No contiguous chain starting at the first address fits.
    static const unsigned base[] = {0x3e0000, 0, 0x1fe000, 0x202000};
    BYTE restore[sizeof saved];
    grGlideGetState(restore);
#ifdef RS_GLIDE3
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
#else
    grHints(0, 8 | 16);
#endif
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    for (unsigned j = 0; j < 2; ++j) {
        grTexCombine(j, 1, 0, 1, 0, FALSE, FALSE);
        grTexFilterMode(j, 0, 0);
        grTexClampMode(j, 1, 1);
        grTexMipMapMode(j, 1, FALSE);
        grTexLodBiasValue(j, .25f);
        grTexMultibase(j, TRUE);
    }
    Texture2 chain = {multi_lod(8), multi_lod(0), SQUARE, RGB565, data};
    for (unsigned r = 0; r < 4; ++r) {
        Texture2 part = {multi_lod(r == 3 ? 8 : r), multi_lod(r), SQUARE, RGB565, data};
        unsigned at = 0;
        for (unsigned l = r; l <= (r == 3 ? 8 : r); ++l)
            for (unsigned i = 0; i < (65536u >> (2*l)); ++i) data[at++] = color[l];
        grTexMultibaseAddress(0, multi_range(r), base[r], 3, &part);
        grTexDownloadMipMap(0, base[r], 3, &part);
    }
    grTexSource(0, base[0], 3, &chain);
    for (unsigned i = 0; i < 9; ++i) multi_draw(40+i, i);
    saved[state_bytes] = 0x63;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x63) return FALSE;
    multi_draw(49, 1);
    Texture2 green = {multi_lod(1), multi_lod(1), SQUARE, RGB565, data};
    for (unsigned i = 0; i < 16384; ++i) data[i] = 0xffe0;
    grTexDownloadMipMap(0, 0x300000, 3, &green);
    grTexMultibaseAddress(0, multi_range(1), 0x300000, 3, &chain);
    multi_draw(50, 1);
    // Invalid ranges and incomplete end-of-bank placements must leave
    // the previous binding alone.
    grTexMultibaseAddress(0, 4, 0, 3, &green);
    grTexMultibaseAddress(0, multi_range(1), 0x1ffff8, 3, &green);
    grTexMultibaseAddress(0, multi_range(1), 0xfffffff8, 3, &green);
    multi_draw(51, 1);
    grGlideSetState(saved);
    multi_draw(52, 1);
    for (unsigned i = 0; i < 128; ++i) data[i] = 0x07ff;
    grTexDownloadMipMapLevelPartial(0, 0, multi_lod(1), multi_lod(1), SQUARE, RGB565, 3, data, 0, 0);
    multi_draw(53, 1);
    grTexMultibaseAddress(0, multi_range(1), 0x300000, 3, &green);
    multi_draw(54, 1);
    grGlideSetState(saved);
    multi_draw(55, 1);
    multi_draw(56, 0);

    Texture2 big = {multi_lod(0), multi_lod(0), SQUARE, RGB565, data};
    for (unsigned i = 0; i < 65536; ++i) data[i] = 0xffff;
    grTexDownloadMipMap(0, 0x100000, 3, &big);
    grTexMultibaseAddress(0, multi_range(0), 0x100000, 3, &big);
    multi_draw(57, 0);
    grTexSource(0, base[0], 3, &chain);
    // This address fits the 256 fragment but not an entire linear
    // chain. Leave the TMU disabled while the state changes hands.
    grTexMultibase(0, FALSE);
    grGlideGetState(saved);
    grTexSource(0, 0x100000, 3, &big);
    grGlideSetState(saved);
    grTexMultibase(0, TRUE);
    multi_draw(58, 0);
    multi_draw(59, 1);

    grTexMultibase(0, FALSE);
    for (unsigned i = 0; i < 87381; ++i) data[i] = 0xf81f;
    grTexDownloadMipMap(0, 0x100000, 3, &chain);
    grTexSource(0, 0x100000, 3, &chain);
    multi_draw(60, 1);
    grTexMultibase(0, TRUE);
    multi_draw(61, 1);
    // The even chain needs no 128 register. The second TMU uses the
    // same base address as the first with independent contents.
    grTexSource(0, base[0], 1, &chain);
    // The requested 128 level is absent. Use 64 (blue), not 256 (red).
    multi_draw(62, 1);
    for (unsigned i = 0; i < 16384; ++i) data[i] = 0xffff;
    grTexDownloadMipMap(1, 0, 2, &green);
    grTexMultibaseAddress(1, multi_range(1), 0, 2, &green);
    grTexSource(1, 0, 2, &green);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    multi_draw(63, 1);
    grGlideSetState(restore);
    return TRUE;
}
