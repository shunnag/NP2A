/* Verify texture colour replacement independently of framebuffer keying.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef void (WINAPI *TexBox3)(unsigned, DWORD, DWORD, unsigned);
typedef void (WINAPI *TexEnable3)(unsigned, unsigned);

static BOOL tex_chroma_tiles(void)
{
    TexBox3 box = (TexBox3)grGetProcAddress("grTexChromaRangeExt");
    TexEnable3 enable = (TexEnable3)grGetProcAddress("grTexChromaModeExt");
    if (!box || !enable) return FALSE;
    BYTE original[sizeof saved];
    grGlideGetState(original);

    WORD a[] = {0xf800, 0x07e0, 0xffff, 0xffff};
    DWORD argb[] = {0xffff0000, 0xff00ff00, 0xffffffff, 0xffffffff};
    Texture2 map = {LOD_2, LOD_2, SQUARE, RGB565, a};
    if (frames & 1) {
        map.format = ARGB8888;
        map.pixels = argb;
        if (grTexTextureMemRequired(3, &map) != sizeof argb) return FALSE;
    }
    grTexFilterMode(0, 0, 0);
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    grColorCombine(3, 8, 0, 1, FALSE);
    grAlphaCombine(3, 8, 0, 1, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    box(0, 0x11ff0010, 0x99e02000, 0);
    tile(40, 0);
    tile(41, 0);
    draw(42, 0, 0, 1, 192, 64, FALSE);
    enable(0, 1);
    tile(41, 0); // Replace red with black even over a non-black background.
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(0);
    tile(42, 0); // Replacement alpha is zero: keep the previous green.
    grAlphaTestFunction(7);
    grTexFilterMode(0, 1, 1);
    draw(43, 0, 0, 1, 128, 64, FALSE); // Half transparent black, half green.
    grTexFilterMode(0, 0, 0);
    saved[state_bytes] = 0x5b;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x5b) return FALSE;
    box(0, 0xfe0010, 0xe02000, 0);
    tile(44, 0); // Upper red bound lowered by one.
    enable(0, 0);
    grGlideSetState(saved);
    tile(45, 0); // Previous range and enable, without another download.
    a[0] = 31;
    argb[0] = 0xff0000ff;
    grTexDownloadMipMapLevelPartial(0, 4096, LOD_2, LOD_2, SQUARE, map.format, 3, map.pixels, 0, 0);
    tile(46, 0);
    enable(0, 0);
    tile(47, 0); // Both keyed and native copies were invalidated.

    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    WORD b[] = {0xffff, 0x83ff, 0xffff, 0xffff};
    a[0] = 0xffe0;
    map.format = ARGB1555;
    map.pixels = a;
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    map.pixels = b;
    grTexFilterMode(1, 0, 0);
    grTexDownloadMipMap(1, 4096, 3, &map);
    grTexSource(1, 4096, 3, &map);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);
    grTexCombine(0, 3, 1, 3, 1, FALSE, FALSE);
    box(1, 0x10ffea, 0x00e0ff, 0);
    box(0, 0xffff00, 0xffff00, 0);
    enable(1, 1);
    tile(48, 0); // TMU 1 matches cyan.
    enable(1, 0);
    tile(49, 0); // Yellow times cyan.
    enable(0, 1);
    tile(50, 0); // TMU 0 matches yellow.
    grTexCombine(0, 3, 8, 3, 8, FALSE, FALSE);
    tile(51, 0); // Pass the unmodified second unit through.
    grTexCombine(1, 0, 0, 0, 0, FALSE, FALSE);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);

    WORD white = 0x8fff;
    map = (Texture2){LOD_1, LOD_1, SQUARE, ARGB4444, &white};
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    box(0, 0x80ffffff, 0xeeffffff, 0);
    tile(52, 0);
    BYTE texel = 37;
    map = (Texture2){LOD_1, LOD_1, SQUARE, PAL8, &texel};
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    palette[37] = 0xffff0000;
    grTexDownloadTable(2, palette);
    box(0, 0xff0000, 0xff0000, 0);
    tile(53, 0);
    palette[37] = 0xff00ff00;
    grTexDownloadTablePartial(2, palette, 37, 37);
    tile(54, 0);
    tile(55, 0);
    grChromakeyValue(0);
    grChromakeyMode(1);
    box(0, 0x00ff00, 0x00ff00, 0);
    tile(55, 0); // Discard the substituted black before framebuffer writes.
    grGlideSetState(original);
    return TRUE;
}
