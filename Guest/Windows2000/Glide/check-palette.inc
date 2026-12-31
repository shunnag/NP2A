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

// The two units add their colours. A broadcast in place of a
// pointcast would give two copies of the most recent colour.
static BOOL pointcast_tiles(void)
{
    typedef void (WINAPI *Load)(unsigned, unsigned, const void *);
    typedef void (WINAPI *Part)(unsigned, unsigned, const void *, int, int);
    typedef void (WINAPI *Select)(unsigned, unsigned);
    Load load = (Load)grGetProcAddress("grTexDownloadTableExt");
    Part part = (Part)grGetProcAddress("grTexDownloadTablePartialExt");
    Select select_ncc = (Select)grGetProcAddress("grTexNCCTableExt");
    int units;
    if (!load || !part || !select_ncc || grGet(0x13, 4, &units) != 4 || units != 2) {
        missing_extension = "Per-TMU tables";
        return FALSE;
    }
    BYTE initial[512];
    grGlideGetState(initial);
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    BYTE texel = 37;
    Texture2 map = {LOD_1, LOD_1, SQUARE, PAL8, &texel};
    for (unsigned i = 0; i < 2; ++i) {
        grTexDownloadMipMap(i, 4096, 3, &map);
        grTexSource(i, 4096, 3, &map);
    }
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 4, 8, 1, 0, FALSE, FALSE);
    grColorCombine(3, 8, 0, 1, FALSE);
    palette[37] = 0xffff0000;
    load(0, 3, palette);
    palette[37] = 0x0000ff00;
    load(1, 2, palette);
    tile(40, 0); // red + green
    palette[37] = 0xff0000ff;
    part(0, 3, palette, 37, 37);
    part(1, 2, palette, 38, 38);
    load(2, 2, palette);
    tile(41, 0); // blue + green
    palette[37] = 0x00ff0000;
    grTexDownloadTable(2, palette);
    palette[37] = 0x000000ff;
    part(1, 2, palette, 37, 37);
    tile(42, 0); // red + blue
    palette[37] = 0x0000ff00;
    grTexDownloadTablePartial(2, palette, 37, 37);
    tile(43, 0); // both green

    DWORD data[28] = {0}, *packed = data + 16;
    texel = 0xa6;
    map.format = YIQ422;
    for (unsigned i = 0; i < 2; ++i) {
        grTexDownloadMipMap(i, 4096, 3, &map);
        grTexSource(i, 4096, 3, &map);
    }
    packed[2] = 64u << 16;
    packed[5] = ncc_word(191, -64, -64);
    grTexDownloadTable(0, data);
    grTexNCCTable(0);
    packed[5] = ncc_word(-64, 191, -64);
    load(0, 1, data);
    load(1, 1, data);
    select_ncc(1, 1);
    tile(44, 0); // red + green
    packed[5] = ncc_word(-64, -64, 191);
    part(1, 1, data, 5, 5);
    select_ncc(2, 1);
    tile(45, 0); // red + blue
    select_ncc(0, 1);
    tile(46, 0); // green + blue
    grTexNCCTable(0);
    tile(47, 0); // both red
    grGlideSetState(initial);
    return TRUE;
}
