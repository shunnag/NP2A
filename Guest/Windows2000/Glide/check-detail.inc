/* Glide texture factors evaluated from a precisely known footprint.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
API(void, grTexDetailControl, unsigned, int, BYTE, float);

static WORD detail_pixel(unsigned slot, unsigned x)
{
    if (slot >= 64) {
        if (slot == 65 || slot == 67) {
            static const WORD mix[] = {0xf800, 0xba00, 0x45e0, 0x07e0};
            return mix[x < 3 ? x : 3];
        }
        if (slot == 69) return x ? 0x07e0 : 0x8400;
        if (slot == 70) return x < 2 ? 0xf800 : 0x07e0;
        return 31;
    }
    // 8x8 over 32 pixels, repeated four times: absolute LOD 5.
    // The second row uses LOD offsets 0, .25, .5, 1, 1.5,
    // 2.75 and one full-chain pass each for the even and odd levels.
    static const BYTE rgb[24][3] = {
        {255,0,0}, {127,128,0}, {0,255,0}, {192,63,0},
        {192,63,0}, {64,191,0}, {0,127,0}, {0,0,0},
        {255,0,0}, {191,64,0}, {127,128,0}, {0,255,0},
        {0,127,128}, {192,192,255}, {0,64,0}, {191,0,0},
        {0,191,0}, {191,0,0}, {0,0,64}, {0,64,0},
        {0,0,64}, {191,0,0}, {127,0,0}, {0,127,0}
    };
    const BYTE *c = rgb[slot-40];
    return (WORD)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
}

static BOOL detail_tiles(void)
{
    step = "TMU detail and LOD fraction";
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
    WORD texels[85];
    Texture2 map = {LOD_1, LOD_8, SQUARE, RGB565, texels};
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 85; ++i) texels[i] = j ? 0x07e0 : 0xf800;
        grTexDownloadMipMap(j, 4096, 3, &map);
        grTexSource(j, 4096, 3, &map);
        grTexFilterMode(j, 0, 0);
        grTexMipMapMode(j, 0, FALSE);
        grTexLodBiasValue(j, 0);
    }
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 7, 4, 7, 4, FALSE, FALSE);
    for (unsigned i = 0; i < 4; ++i) {
        grTexDetailControl(0, i < 3 ? 5 + i : 7, 7, i == 3 ? .25f : 1.f);
        draw(40+i, ~0u, 0, 1, 1024, 0, FALSE);
    }
    grTexMipMapMode(0, 1, FALSE);
    grTexLodBiasValue(0, 2.f);
    saved[state_bytes] = 0x52;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x52) return FALSE;
    grTexDetailControl(0, -32, 0, 0);
    grGlideSetState(saved);
    draw(44, ~0u, 0, 1, 1024, 0, FALSE);
    grTexDetailControl(0, 6, 6, 1.f);
    grTexCombine(0, 7, 12, 7, 12, FALSE, FALSE);
    draw(45, ~0u, 0, 1, 1024, 0, FALSE);
    grTexDetailControl(1, 6, 7, 1.f);
    grTexCombine(1, 9, 4, 9, 4, FALSE, FALSE);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    draw(46, ~0u, 0, 1, 1024, 0, FALSE);
    grTexDetailControl(0, 6, 7, 1.f);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 7, 4, 9, 4, FALSE, FALSE);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    draw(47, ~0u, 0, 1, 1024, 0, FALSE);
    grAlphaTestFunction(7);

    for (unsigned i = 0; i < 85; ++i)
        texels[i] = i < 64 ? 0xf800 : i < 80 ? 0x07e0 : i < 84 ? 0x001f : 0xffff;
    for (unsigned j = 0; j < 2; ++j) {
        grTexDownloadMipMap(j, 8192, 2-j, &map);
        grTexSource(j, 8192, 2-j, &map);
        grTexMipMapMode(j, 1, TRUE);
    }
    grTexCombine(0, 7, 13, 7, 13, FALSE, FALSE);
    for (unsigned i = 0; i < 6; ++i) {
        static const float bias[] = {0, .25f, .5f, 1.f, 1.5f, 2.75f};
        grTexLodBiasValue(0, bias[i]);
        grTexLodBiasValue(1, bias[i]);
        draw(48+i, ~0u, 0, 1, 1024, 0, FALSE);
    }
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    grTexLodBiasValue(0, .25f);
    grTexCombine(0, 9, 5, 9, 5, FALSE, FALSE);
    draw(54, ~0u, 0, 1, 1024, 0, FALSE);
    grTexCombine(0, 9, 13, 9, 13, FALSE, FALSE);
    draw(55, ~0u, 0, 1, 1024, 0, FALSE);

    // Change only the source between draws. The absolute top LOD
    // and the resident parity travel with the texture, not its filter.
    Texture2 small = {LOD_1, (LOD_2 + LOD_8) / 2, SQUARE, RGB565, texels + 64};
    grTexDownloadMipMap(0, 12288, 1, &map);
    grTexDownloadMipMap(0, 16384, 3, &small);
    grTexDownloadMipMap(0, 20480, 1, &small);
    grTexDownloadMipMap(0, 24576, 2, &small);
    grTexSource(0, 12288, 1, &map);
    draw(56, ~0u, 0, 1, 1024, 0, FALSE);
    grTexSource(0, 8192, 2, &map);
    draw(57, ~0u, 0, 1, 1024, 0, FALSE);
    grTexSource(0, 16384, 3, &small);
    draw(58, ~0u, 0, 1, 2048, 0, FALSE);
    grTexSource(0, 20480, 1, &small);
    draw(59, ~0u, 0, 1, 2048, 0, FALSE);
    grTexSource(0, 24576, 2, &small);
    draw(60, ~0u, 0, 1, 2048, 0, FALSE);
    grTexSource(0, 4096, 3, &map);
    draw(61, ~0u, 0, 1, 1024, 0, FALSE);
    grTexMipMapMode(0, 0, FALSE);
    grTexCombine(0, 9, 4, 9, 4, FALSE, FALSE);
    draw(62, ~0u, 0, 1, 1024, 0, FALSE);
    grTexSource(0, 16384, 3, &small);
    draw(63, ~0u, 0, 1, 1024, 0, FALSE);

    // Rebind without touching the combiner or filter. The red and
    // green columns of the 2x2 level must be interpolated at the
    // original width, even when the requested 4x4 level is absent.
    for (unsigned i = 0; i < 85; ++i)
        texels[i] = i < 64 ? 0xffe0 : i < 80 ? 31 : i & 1 ? 0x07e0 : 0xf800;
    for (unsigned mask = 1; mask <= 3; ++mask)
        grTexDownloadMipMap(0, 32768 + mask*1024, mask, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grTexFilterMode(0, 1, 1);
    grTexClampMode(0, 1, 1);
    grTexMipMapMode(0, 1, FALSE);
    grTexLodBiasValue(0, .25f);
    static const unsigned masks[8] = {3,2,1,2,1,2,2,3};
    for (unsigned i = 0; i < 8; ++i) {
        unsigned mask = masks[i];
        grTexSource(0, 32768 + mask*1024, mask, &map);
        if (i == 6) grTexFilterMode(0, 0, 0);
        draw(64+i, ~0u, 0, 1, i == 4 ? 1024 : i == 5 ? 8192 : 2048, 0, FALSE);
    }
    grGlideSetState(restore);
    return TRUE;
}
