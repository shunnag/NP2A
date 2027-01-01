// Raw ZA16, paired LFB writes and subsequent depth testing.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static WORD aux_reference(unsigned slot, unsigned x)
{
    static const WORD rgb[] = {0xf800,0x001f,0x07ff,0x0823,0xffe0,0,0x07e0,0};
    return slot == 45 && (x & 1) ? 0xf81f : rgb[slot - 40];
}

static BOOL aux_tiles(void)
{
    enum { Y0 = TOP + 5 * SIDE };
    static DWORD paired[SIDE][SIDE + 1];
    static BYTE packed[SIDE][2 * SIDE + 1];
    Mapping2 m = {.size = sizeof m};
    step = "AUX format";
    if (grLfbLock(WRITE_BUFFER, BACK, 15, 0, FALSE, &m) ||
        grLfbLock(WRITE_BUFFER, AUX_BUFFER, 0, 0, FALSE, &m)) return FALSE;

    // The 3dfx test programs write depth in the high word, colour in
    // the low word. Exercise all three formats and non-native bus orders.
    step = "AUX RGB+Z region";
    static const DWORD value[] = {0x1357f800,0x7c006543,0x6824ff07};
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned y = 0; y < SIDE; ++y)
            for (unsigned x = 0; x < SIDE; ++x)
                paired[y][x] = value[i] + (i == 1 ? SIDE - 1 - y : 0);
        grLfbWriteColorFormat(i);
        grLfbWriteColorSwizzle(i == 2, i != 0);
        int pitch = sizeof paired[0];
        if (!write_column(i, 12 + i, i == 1 ? -pitch : pitch, paired[i == 1 ? SIDE - 1 : 0])) return FALSE;
    }
    grLfbWriteColorFormat(0);
    grLfbWriteColorSwizzle(FALSE, FALSE);
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 0x0823;
    if (!write_column(3, 0, sizeof column[0], column)) return FALSE;
    step = "AUX RGB+Z lock";
    if (!grLfbLock(WRITE_BUFFER, BACK, 13, 1, FALSE, &m) || !m.pixels ||
        m.format != 13 || m.origin != 1 || m.stride < width * 4 ||
        grLfbLock(READ_BUFFER, AUX_BUFFER, 15, 0, FALSE, &m) ||
        grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) {
        DWORD *p = (DWORD *)((BYTE *)m.pixels + (width * 3 / 4 - Y0 - y - 1) * m.stride);
        for (unsigned x = LEFT + 3 * SIDE; x < LEFT + 4 * SIDE; ++x) {
            // Only depth changes. Don't lose the sixth green bit in 565.
            p[x] = 0xabcd0000 | (p[x] & 65535);
            p[x + SIDE] = 0x76547fe0;
        }
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;

    step = "AUX ZA16 region";
    grLfbWriteColorFormat(3);
    grLfbWriteColorSwizzle(FALSE, TRUE);
    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < SIDE; ++x) {
            WORD v = x & 1 ? 0x0f0f + y : 0xffff;
            __builtin_memcpy(packed[SIDE - 1 - y] + 1 + 2*x, &v, 2);
        }
    }
    if (!grLfbWriteRegion(AUX_BUFFER, LEFT + 5 * SIDE, Y0, 15, SIDE, SIDE,
#ifdef RS_GLIDE3
                          FALSE,
#endif
                          -(int)sizeof packed[0], packed[SIDE - 1] + 1)) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    step = "AUX ZA16 lock";
    unsigned origin = frames & 1;
    if (!grLfbLock(WRITE_BUFFER, AUX_BUFFER, 255, origin, FALSE, &m) ||
        m.format != 15 || m.origin != origin || !m.pixels || m.stride < width * 2) return FALSE;
    for (unsigned y = Y0; y < Y0 + SIDE; ++y) {
        WORD *p = (WORD *)((BYTE *)m.pixels + (origin ? width * 3 / 4 - y - 1 : y) * m.stride);
        for (unsigned x = LEFT + 6 * SIDE; x < LEFT + 7 * SIDE; ++x) p[x] = 9000;
    }
    if (!grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    step = "AUX ZA16 read";
    grLfbWriteColorSwizzle(TRUE, FALSE);
    if (!grLfbLock(READ_BUFFER, AUX_BUFFER, 5, 1, TRUE, &m) ||
        m.format != 15 || m.origin != 1 || !m.pixels || m.stride < width * 2) return FALSE;
    WORD *row = (WORD *)((BYTE *)m.pixels + (width * 3 / 4 - Y0 - 1) * m.stride);
    BOOL ok = row[LEFT + 6*SIDE] == 9000 && row[LEFT + 5*SIDE] == 0x0f0f;
    if (!grLfbUnlock(READ_BUFFER, AUX_BUFFER) || !ok) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);
    grLfbWriteColorFormat(0);

    // Reject the first tile, accept alternate pixels and all of tile 46.
    grColorCombine(1, 0, 0, 0, FALSE);
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    draw(40, 0xff00ff00, 8192, 1, 0, 0, FALSE);
    draw(45, 0xffff00ff, 5000, 1, 0, 0, FALSE);
    draw(46, 0xff00ff00, 5000, 1, 0, 0, FALSE);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    step = "AUX depth";
    for (unsigned y = 0; y < SIDE; ++y) pixels[y][W] = 0x49c3;
    if (!grLfbReadRegion(AUX_BUFFER, LEFT, Y0, W, SIDE, sizeof pixels[0], pixels)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) {
        if (pixels[y][W] != 0x49c3) return FALSE;
        for (unsigned x = 0; x < W; ++x) {
            static const WORD depth[] = {0x1357,0x6543,0x2468,0xabcd,0x7654,0x0f0f,5000,65535};
            unsigned i = x / SIDE;
            wanted = depth[i];
            if (i == 1 || i == 5) wanted += y;
            if (i == 5 && (x & 1)) wanted = 5000;
            actual = pixels[y][x];
            if (actual != wanted) {
                failed_x = x;
                failed_y = y;
                return FALSE;
            }
        }
    }
    return TRUE;
}
