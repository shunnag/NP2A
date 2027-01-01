/* Check all four FXT1 modes through public Glide 3 calls. Each draw
 * samples one known texel. The expected 565 words are in check.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL fxt1_tiles(void)
{
    static const DWORD chain[][4] = {
        {0xdb6db6db, 0xb6db6db6, 0x6db6db6d, 0x000ffc00}, // HI, red to blue
        {0xffffffff, 0xffffffff, 0xc00ffc00, 0x407c1fff}, // CHROMA, index 3
        {0x00000000, 0x00000000, 0x000f83ff, 0x61fc00f8}, // 4x4 ALPHA
        {0xaaaaaaaa, 0xaaaaaaaa, 0xffff83e0, 0x707c0007}, // 2x2 ALPHA with lerp
        {0x00000000, 0x00000000, 0x3e0003ff, 0x4003e0f8}  // 1x1 cyan
    };
    static const DWORD lower[][4] = {
        {0x00000000, 0x00000000, 0x000f83ff, 0x61fc00f8}, // transparent cyan
        {0xaaaaaaaa, 0xaaaaaaaa, 0xffff83e0, 0x707c0007}, // right, 2/3 from blue to white
        {0x66666666, 0x66666666, 0x01f07c00, 0xa003fff8}, // left, 1/3 from red to green
        {0x55555555, 0x55555555, 0x000fffe0, 0x9003ff00}  // right, truncated midpoint
    };
    static const DWORD yellow = 0x4ffc1fff;
    BYTE original[sizeof saved];
    grGlideGetState(original);
    Texture2 map = {LOD_1, LOD_8, SQUARE, ARGB_CMP_FXT1, chain};
    if (grTexTextureMemRequired(3, &map) != 80 || grTexTextureMemRequired(1, &map) != 32 ||
        grTexTextureMemRequired(2, &map) != 48) return FALSE;
    grTexFilterMode(0, 0, 0);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grTexDownloadMipMap(0, 4096, 3, &map);
    map.small = LOD_8;
    grTexSource(0, 4096, 3, &map);
    draw(40, 0, 0, 1, 16, 16, FALSE);
    draw(41, 0, 0, 1, 240, 240, FALSE);
    // Row seven contains the last DWORD of the second block.
    grTexDownloadMipMapLevelPartial(0, 4096, LOD_8, LOD_8, SQUARE, ARGB_CMP_FXT1, 3, &yellow, 7, 7);
    draw(42, 0, 0, 1, 240, 240, FALSE);
    for (unsigned i = 0; i < 4; ++i) {
        grTexDownloadMipMapLevelPartial(0, 4096, LOD_8, LOD_8, SQUARE, ARGB_CMP_FXT1, 3, lower[i], 4, 7);
        grAlphaTestFunction(i < 2 ? 4 : 7);
        grAlphaTestReferenceValue(160);
        draw(43 + i, 0, 0, 1, i == 2 ? 48 : 240, 240, FALSE);
    }
    // A single texel also occupies a complete block.
    map.small = map.large = LOD_1;
    grTexSource(0, 4096 + 64, 3, &map);
    tile(47, 0);
    grGlideSetState(original);
    return TRUE;
}
