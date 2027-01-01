/* Glide 2.x utilities. Compare the public short forms against a colour
 * chart independent of the driver's combine equations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
API(void, grConstantColorValue4, float, float, float, float);
API(void, grTexCombineFunction, unsigned, unsigned);
API(void, guTexCombineFunction, unsigned, unsigned);
API(void, guColorCombineFunction, unsigned);
API(void, guAlphaSource, unsigned);
API(WORD, guEndianSwapBytes, WORD);
API(DWORD, guEndianSwapWords, DWORD);

static BOOL legacy_tiles(void)
{
    if (guEndianSwapBytes(0x83bd) != 0xbd83 || guEndianSwapWords(0xbeef1380) != 0x1380beef)
        return FALSE;
    BYTE initial[512];
    grGlideGetState(initial);
    WORD texel = 0xfc1f;
    Texture2 map = {LOD_1, LOD_1, SQUARE, ARGB1555, &texel};
    grTexDownloadMipMap(0, 4096, 3, &map);
    grTexSource(0, 4096, 3, &map);
    texel = 0xffe0;
    grTexDownloadMipMap(1, 4096, 3, &map);
    grTexSource(1, 4096, 3, &map);
    grTexCombineFunction(0, 1);
    guTexCombineFunction(1, 1);
    // Blue C0, yellow delta-zero RGB, cyan vertices and magenta texture.
    grConstantColorValue(0x000000ff);
    grConstantColorValue4(0, 255, 255, 0);
    guAlphaSource(1);
    for (unsigned i = 0; i <= 16; ++i) {
        guColorCombineFunction(i);
        tile(40 + i, i == 9 || i == 10 ? 0x0000ffff : 0xff00ffff);
    }
    guColorCombineFunction(4);
    for (unsigned i = 0; i < 7; ++i) {
        if (i & 1) grTexCombineFunction(0, i);
        else guTexCombineFunction(0, i == 6 ? 10 : i);
        tile(57 + i, 0);
    }
    guTexCombineFunction(0, 1);
    guColorCombineFunction(2);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    for (unsigned i = 0; i < 4; ++i) {
        guAlphaSource(i);
        tile(64 + i, i == 3 ? 0x0000ff00 : 0xff00ff00);
    }
    // Constant and iterated alpha must stay independent of DELTA0.
    guAlphaSource(1);
    guColorCombineFunction(3);
    grConstantColorValue4(0, 255, 0, 0);
    saved[state_bytes] = 0x4a;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x4a) return FALSE;
    tile(68, 0xff00ff00);
    grConstantColorValue4(0, 0, 0, 255);
    tile(69, 0xff00ff00);
    guColorCombineFunction(2);
    grGlideSetState(saved);
    tile(70, 0xff00ff00);
    guColorCombineFunction(2);
    grClipWindow(0, 0, LEFT + W - SIDE/2, width*3/4);
    tile(71, 0xff00ff00);
    grGlideSetState(initial);
    return TRUE;
}

static WORD legacy_reference(unsigned slot, unsigned x)
{
    static const WORD colors[] = {
        0, 0x001f, 0x07ff, 0xffe0, 0xf81f, 0x001f, 0x001f, 0xf800,
        0xffff, 0, 0x07ff, 0xffff, 0xf800, 0x07ff, 0xffff, 0xffff,
        0xffff, 0, 0xf81f, 0xffe0, 0xffff, 0xf800, 0x07e0, 0xffff,
        0, 0x07e0, 0x07e0, 0, 0xf800, 0x001f, 0xf800, 0x07e0
    };
    return slot == 71 && x >= W - SIDE/2 ? 0 : colors[slot - 40];
}
