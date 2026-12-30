/* Test NCC table changes after drawing with the same texture address.
 * The table uses the public 112-byte ABI, independent of the decoder.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifdef RS_GLIDE3
API(void, grTexNCCTable, unsigned);
#define SELECT_NCC(unit, slot) grTexNCCTable(slot)
#define LOAD_NCC(unit, slot, data) grTexDownloadTable(slot, data)
#define PART_NCC(slot, data, first, last) grTexDownloadTablePartial(slot, data, first, last)
#else
API(void, grTexNCCTable, unsigned, unsigned);
#define SELECT_NCC(unit, slot) grTexNCCTable(unit, slot)
#define LOAD_NCC(unit, slot, data) grTexDownloadTable(unit, slot, data)
#define PART_NCC(slot, data, first, last) grTexDownloadTablePartial(0, slot, data, first, last)
#endif

static unsigned ncc_word(int r, int g, int b)
{
    return ((r & 511u) << 18) | ((g & 511u) << 9) | (b & 511u);
}

static BOOL ncc_tiles(void)
{
    BYTE initial[512];
    grGlideGetState(initial);
    DWORD data[28] = {0}, *packed = data + 16;
    BYTE texel = 0xa6; // Y[10] + I[1] + Q[2]
    Texture2 map = {LOD_1, LOD_1, SQUARE, YIQ422, &texel};
    if (grTexTextureMemRequired(3, &map) != 8) return FALSE;
    packed[2] = 64u << 16;
    packed[5] = ncc_word(191, -64, -64);
    LOAD_NCC(0, 0, data);
    packed[5] = ncc_word(-64, 191, -64);
    LOAD_NCC(0, 1, data);
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    grAlphaTestReferenceValue(127);
    grAlphaTestFunction(4);
    SELECT_NCC(0, 0);
    tile(40, 0);
    SELECT_NCC(0, 1);
    tile(41, 0);
    grGlideGetState(saved);
    packed[5] = 0; // Updating Q alone must leave I[1] unchanged.
    packed[10] = ncc_word(0, -256, 255);
    PART_NCC(1, data, 10, 10);
    packed[10] = 0;
    PART_NCC(1, data, 10, 12); // Invalid last register.
    SELECT_NCC(0, 2);
    tile(42, 0);
    SELECT_NCC(0, 0);
    tile(43, 0);
    grGlideSetState(saved); // Restore the selector, not the old contents.
    tile(44, 0);

    WORD alpha = 0x7fa6;
    map = (Texture2){LOD_1, LOD_1, SQUARE, AYIQ8422, &alpha};
    SELECT_NCC(0, 0);
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    tile(45, 0);
    alpha = 0x80a6;
    grTexDownloadMipMap(0, 4096, 3, &map);
    tile(46, 0);

    // Unit 0 remains red in Glide 2. Glide 3 broadcasts the choice
    // of table 1, so both units sample green.
#ifdef RS_GLIDE3
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
#else
    grHints(0, 8 | 16);
#endif
    packed[5] = ncc_word(-64, 191, -64);
    LOAD_NCC(1, 1, data);
    SELECT_NCC(1, 1);
    map = (Texture2){LOD_1, LOD_1, SQUARE, YIQ422, &texel};
    grTexDownloadMipMap(1, 4096, 3, &map);
    grTexSource(1, 4096, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 4, 8, 1, 0, FALSE, FALSE);
    tile(47, 0);
    grGlideSetState(initial);
    return TRUE;
}
#undef SELECT_NCC
#undef LOAD_NCC
#undef PART_NCC
