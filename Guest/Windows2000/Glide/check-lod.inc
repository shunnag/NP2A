// Read every RGB565 pixel, including the two-TMU shader in the last
// tile. Screen coordinates select the threshold independently of UV.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static WORD lod_pixel(unsigned slot, unsigned x, unsigned y)
{
    static const BYTE table[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
    unsigned d = table[y & 3][x & 3];
    if (slot == 44) return d >= 12 ? 0x07e0 : 0xf800;
    if (slot == 45) return d >= 8 ? 0x001f : 0x07e0;
    if (slot == 47) return d >= 4 ? 0x07e0 : 0xf800;
    return slot == 40 || slot == 46 ? 0xf800 : 0x07e0;
}

static BOOL lod_tiles(void)
{
    step = "TMU mip filter";
    WORD texels[64+16+4+1];
#ifndef RS_GLIDE3
    // The last four levels of the utility map are red, green, blue,
    // white. Exercise their packed offsets on both physical TMUs.
    WORD *chain = guTexCreateColorMipMap();
    if (!chain) return FALSE;
    for (unsigned i = 0; i < 85; ++i) texels[i] = chain[87381 - 85 + i];
    free(chain);
#else
    for (unsigned i = 0; i < 85; ++i)
        texels[i] = i < 64 ? 0xf800 : i < 80 ? 0x07e0 : i < 84 ? 0x001f : 0xffff;
#endif
    Texture2 map = {LOD_1, LOD_8, SQUARE, RGB565, texels};
    BYTE restore[sizeof saved];
    grGlideGetState(restore);
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    grTexFilterMode(0, 0, 0);
    grColorCombine(3, 8, 0, 1, FALSE);
    grTexMipMapMode(0, 1, FALSE);
#ifdef RS_GLIDE3
    // A dither request remains nearest until explicitly allowed.
    grDisable(2);
    grTexMipMapMode(0, 2, FALSE);
    grEnable(2);
#endif
    grTexLodBiasValue(0, .75f);
    // An 8-wide texture over 32 pixels spans exactly one texel
    // per pixel at 1024 Glide units (4 repeats). Truncate LOD .75.
    draw(40, ~0u, 0, 1, 1024, 0, FALSE);
    grTexLodBiasValue(0, 2.f);
    draw(41, ~0u, 0, 1, 512, 0, FALSE);
    grTexLodBiasValue(0, -.75f);
    draw(42, ~0u, 0, 1, 4096, 0, FALSE);
    grTexLodBiasValue(0, 1.75f);
    saved[state_bytes] = 0x4a;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x4a) return FALSE;
#ifdef RS_GLIDE3
    grDisable(2);
#endif
    grTexLodBiasValue(0, 0);
    grTexMipMapMode(0, 0, FALSE);
    grGlideSetState(saved);
    draw(43, ~0u, 0, 1, 1024, 0, FALSE);
    grTexLodBiasValue(0, .25f);
    grTexMipMapMode(0, 2, FALSE);
    draw(44, ~0u, 0, 1, 1024, 0, FALSE);
    grTexLodBiasValue(0, 1.5f);
    draw(45, ~0u, 0, 1, 1024, 0, FALSE);
    grTexMipMapMode(0, 0, FALSE);
    grTexLodBiasValue(0, 7.75f);
    draw(46, ~0u, 0, 1, 4096, 0, FALSE);
#ifdef RS_GLIDE3
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
#else
    grHints(0, 8 | 16);
#endif
    grTexDownloadMipMap(1, 4096, 3, &map);
    grTexSource(1, 4096, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 1, 3, 1, FALSE, FALSE);
    grTexMipMapMode(0, 1, FALSE);
    grTexLodBiasValue(0, 3.f); // white from the 1x1 tail times TMU1
    grTexMipMapMode(1, 2, FALSE);
    grTexLodBiasValue(1, .75f);
    draw(47, ~0u, 0, 1, 1024, 0, FALSE);
    grGlideSetState(restore);
    return TRUE;
}
