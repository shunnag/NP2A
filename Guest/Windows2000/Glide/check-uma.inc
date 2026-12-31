/* Glide 3 TEXUMA joins texture RAM, not palettes or sampling state.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL uma_size(unsigned size)
{
    int n;
    return grGet(0x0d, 4, &n) == 4 && (unsigned)n == size &&
           grTexMaxAddress(0) == size - 8 && grTexMaxAddress(1) == size - 8 &&
           grTexMaxAddress(2) == 0;
}

static void uma_sample(unsigned unit, unsigned at)
{
    grTexCombine(0, unit ? 3 : 1, unit ? 8 : 0, unit ? 3 : 1, unit ? 8 : 0, FALSE, FALSE);
    tile(at, 0xffffffff);
}

static BOOL uma_tiles(void)
{
    typedef void (WINAPI *Load)(unsigned, unsigned, const void *);
    Load load = (Load)grGetProcAddress("grTexDownloadTableExt");
    if (!load || !uma_size(MEM_BYTES)) return FALSE;
    BYTE initial[sizeof saved];
    grGlideGetState(initial);
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    grTexFilterMode(0, 0, 0);
    grTexFilterMode(1, 0, 0);
    grColorCombine(3, 8, 0, 1, FALSE);
    grTexCombine(1, 1, 0, 1, 0, FALSE, FALSE);

    const unsigned addr = 4096, upper = MEM_BYTES + addr, top = 2 * MEM_BYTES - 8;
    WORD red[4] = {0xf800,0xf800,0xf800,0xf800}, blue[4] = {31,31,31,31};
    WORD green[2] = {0x07e0,0x07e0};
    WORD yellow[4] = {0xffe0,0xffe0,0xffe0,0xffe0}, magenta[4] = {0xf81f,0xf81f,0xf81f,0xf81f};
    Texture2 map = {LOD_2, LOD_2, SQUARE, RGB565, red};
    grTexDownloadMipMap(0, addr, 3, &map);
    map.pixels = blue;
    grTexDownloadMipMap(1, addr, 3, &map);
    grTexSource(0, addr, 3, &map);
    grTexSource(1, addr, 3, &map);
    uma_sample(0, 40);
    uma_sample(1, 41);
    grEnable(6);
    if (!uma_size(2 * MEM_BYTES)) return FALSE;
    uma_sample(1, 42); // The same address now reads red on both units.
    grTexDownloadMipMapLevelPartial(0, addr, LOD_2, LOD_2, SQUARE, RGB565, 3, green, 0, 0);
    uma_sample(1, 43);
    grTexSource(0, upper, 3, &map);
    uma_sample(0, 44); // Upper half still holds the original blue.
    map.pixels = yellow;
    grTexDownloadMipMap(1, upper, 3, &map);
    uma_sample(0, 45);
    saved[state_bytes] = 0xa4;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0xa4) return FALSE;
    grDisable(6);
    if (!uma_size(MEM_BYTES)) return FALSE;
    uma_sample(1, 46);
    map.pixels = magenta;
    grTexDownloadMipMap(1, addr, 3, &map);
    grGlideSetState(saved);
    if (!uma_size(2 * MEM_BYTES)) return FALSE;
    uma_sample(0, 47); // Saved binding, current contents from local TMU 1.

    map.pixels = blue;
    grTexDownloadMipMap(0, top, 3, &map);
    grTexSource(1, top, 3, &map);
    uma_sample(1, 48);
    map.pixels = red;
    grTexDownloadMipMap(0, top, 3, &map);
    map.pixels = blue;
    grTexDownloadMipMap(1, top+1, 3, &map);
    uma_sample(1, 49); // Reject an overrun of a single byte.

    WORD across[16];
    for (unsigned i = 0; i < 16; ++i) across[i] = i < 4 ? 0xf800 : 0x07e0;
    map = (Texture2){2, 2, SQUARE, RGB565, across}; // 4x4, one row in the first half
    grTexDownloadMipMap(1, MEM_BYTES-8, 3, &map);
    grTexSource(0, MEM_BYTES-8, 3, &map);
    grTexCombine(0, 1, 0, 1, 0, FALSE, FALSE);
    draw(50, 0xffffffff, 0, 1, 32, 32, FALSE);
    draw(51, 0xffffffff, 0, 1, 32, 224, FALSE);
    grDisable(6);
    map = (Texture2){LOD_2, LOD_2, SQUARE, RGB565, red};
    grTexDownloadMipMap(1, MEM_BYTES, 3, &map);
    grTexSource(1, 0, 3, &map);
    uma_sample(1, 52);

    grEnable(6);
    BYTE index = 37;
    map = (Texture2){LOD_1, LOD_1, SQUARE, PAL8, &index};
    grTexDownloadMipMap(1, addr, 3, &map);
    palette[37] = 0xffff0000;
    palette[38] = 0xff0000ff;
    load(0, 2, palette);
    palette[37] = 0xff00ff00;
    load(1, 2, palette);
    for (unsigned i = 0; i < 2; ++i) {
        grTexSource(i, addr, 3, &map);
        uma_sample(i, 53+i);
    }
    ++index;
    grTexDownloadMipMap(0, addr, 3, &map);
    uma_sample(1, 55);
    grGlideSetState(initial);
    return uma_size(MEM_BYTES);
}
