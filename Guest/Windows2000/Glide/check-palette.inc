/* Verify PALETTE6666 with a P8 source bound during format changes.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static void palette_tiles(void)
{
    BYTE initial[512];
    grGlideGetState(initial);
    BYTE texel = 37;
    Texture2 map = {LOD_1, LOD_1, SQUARE, PAL8, &texel};
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    grAlphaTestFunction(4);
    palette[37] = 0x7fff0000;
    grTexDownloadTable(3, palette);
    grAlphaTestReferenceValue(125);
    tile(40, 0); // 127 -> 31 -> 125 fails GREATER.
    palette[37] = 0x8000ff00;
    grTexDownloadTablePartial(3, palette, 38, 38);
    grAlphaTestReferenceValue(124);
    tile(41, 0); // The adjacent update leaves entry 37 unchanged.
    grTexDownloadTablePartial(3, palette, 37, 37);
    grAlphaTestReferenceValue(129);
    tile(42, 0); // 128 -> 32 -> 130 passes.
    palette[37] = 0x000000ff;
    grTexDownloadTable(2, palette);
    tile(43, 0); // Ordinary RGB ignores alpha.
    palette[37] = 0x03ffffff;
    grTexDownloadTablePartial(3, palette, 37, 37);
    grAlphaTestReferenceValue(0);
    tile(44, 0); // Lower two bits must be discarded.
    palette[37] = 0xff834323;
    grTexDownloadTablePartial(3, palette, 37, 37);
    tile(45, 0); // 130, 65, 32
    grTexDownloadTablePartial(2, palette, 38, 38);
    tile(46, 0); // Same 24 bits interpreted as RGB8: FE 04 08.

    // Bind the second unit before switching back to RGBA6.
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    grTexDownloadMipMap(1, 4096, 3, &map);
    grTexSource(1, 4096, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    grTexDownloadTablePartial(3, palette, 38, 38);
    tile(47, 0);
    grGlideSetState(initial);
}
