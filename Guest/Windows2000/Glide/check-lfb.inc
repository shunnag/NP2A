// Write-only colour formats, channel order and 32-bit bus layout.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static WORD lfb_reference(unsigned slot, unsigned x, unsigned y)
{
    static const WORD row[] = {0x0823,0xf800,0x001f,0x07ff,0xffe0,0x001f,0x07e0,0xf81f};
    if (slot == 40 && x >= 1 && x <= 3) {
        if (y % SIDE == 1) return x < 3 ? 0xf800 : 0x001f;
        if (y % SIDE == 2) return x < 3 ? 0x001f : 0xffff;
    }
    if (slot == 44 && y % SIDE >= SIDE / 2) return 0xf81f;
    if (slot == 45 && (x & 1)) return 0xf800;
    return row[slot - 40];
}

static BOOL write_column(unsigned index, unsigned format, int pitch, const void *data)
{
    return grLfbWriteRegion(BACK, LEFT + index * SIDE, TOP + 5 * SIDE, format, SIDE, SIDE,
#ifdef RS_GLIDE3
                            FALSE,
#endif
                            pitch, data);
}

static BOOL locked_column(unsigned index, unsigned format, unsigned origin, DWORD value)
{
    Mapping2 m = {.size = sizeof m};
    unsigned mode = WRITE_BUFFER | 16;
    if (!grLfbLock(mode, BACK, format, origin, FALSE, &m) || !m.pixels ||
        m.format != format || m.origin != origin || m.stride < width * (format < 4 ? 2 : 4))
        return FALSE;
    for (unsigned y = TOP + 5 * SIDE; y < TOP + 6 * SIDE; ++y) {
        BYTE *row = (BYTE *)m.pixels + (origin ? width * 3 / 4 - y - 1 : y) * m.stride;
        for (unsigned x = LEFT + index * SIDE; x < LEFT + (index + 1) * SIDE; ++x) {
            if (format < 4) ((WORD *)row)[x] = (WORD)value;
            else ((DWORD *)row)[x] = value;
        }
    }
    return grLfbUnlock(mode, BACK);
}

static BOOL write_rle(const void *data)
{
    return grLfbWriteRegion(BACK, LEFT + 1, TOP + 5*SIDE + 1, 0x80, 3, 2,
#ifdef RS_GLIDE3
                            FALSE,
#endif
                            0, data);
}

static BOOL rle_tiles(void)
{
    step = "LFB RLE16";
    const DWORD packets[] = {0x0002f800,0x0003001f,0x0001ffff};
    const DWORD invalid[] = {0x000107e0,0x00060000};
    BYTE bytes[sizeof packets + 2];
    bytes[0] = bytes[sizeof packets + 1] = 0xa5;
#ifdef RS_GLIDE3
    __builtin_memcpy(bytes + 1, packets, sizeof packets);
#else
    const WORD image[] = {0xf800,0xf800,0x001f,0x001f,0x001f,0xffff};
    if (guEncodeRLE16(NULL, image, 3, 2) != (int)sizeof packets ||
        guEncodeRLE16(bytes + 1, image, 3, 2) != (int)sizeof packets) return FALSE;
    for (unsigned i = 0; i < sizeof packets; ++i)
        if (bytes[i + 1] != ((const BYTE *)packets)[i]) return FALSE;
#endif
    // Blue crosses a scan line. A later oversized run must not leave
    // the first green pixel on screen. Check both rows at presentation.
    return bytes[0] == 0xa5 && bytes[sizeof packets + 1] == 0xa5 &&
           write_rle(bytes + 1) && !write_rle(invalid);
}

static BOOL lfb_tiles(void)
{
    step = "LFB formats";
    Mapping2 m = {.size = sizeof m};
    if (grLfbLock(WRITE_BUFFER, BACK, 3, 0, FALSE, &m) ||
        grLfbLock(WRITE_BUFFER, BACK, 6, 0, FALSE, &m) ||
        grLfbLock(WRITE_BUFFER, BACK, 0x80, 0, FALSE, &m) ||
        grLfbLock(WRITE_BUFFER, BACK, 5, 2, TRUE, &m)) return FALSE;
    // The low green bit of 0823 must survive the later 1555 lock.
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 0x0823;
    if (!write_column(0, 0, sizeof column[0], column)) return FALSE;
    grLfbWriteColorFormat(2); // RGBA 5551
    if (!locked_column(1, 2, 1, 0xf801)) return FALSE;
    grLfbWriteColorFormat(1); // xBGR
    if (!locked_column(2, 4, 0, 0x00ff0000)) return FALSE;
    grLfbWriteColorFormat(3);
    grLfbWriteColorSwizzle(TRUE, FALSE);
    grGlideGetState(saved);
    grLfbWriteColorFormat(0);
    grLfbWriteColorSwizzle(FALSE, FALSE);
    grGlideSetState(saved);
    if (!locked_column(3, 5, 1, 0xc500ffff)) return FALSE; // byte-reversed BGRA
    step = "LFB negative pitch";
    static BYTE rows[SIDE][4 * SIDE + 3];
    grLfbWriteColorFormat(2);
    grLfbWriteColorSwizzle(FALSE, TRUE);
    for (unsigned y = 0; y < SIDE; ++y) {
        DWORD color = y < SIDE / 2 ? 0xff00ff00 : 0x0000ffff;
        for (unsigned x = 0; x < SIDE; ++x) __builtin_memcpy(rows[y] + 1 + 4*x, &color, 4);
    }
    if (write_column(4, 4, 4 * SIDE - 1, rows) ||
        !write_column(4, 4, -(int)sizeof rows[0], rows[SIDE - 1] + 1)) return FALSE;
    step = "LFB word positions";
    grLfbWriteColorFormat(1);
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = (x & 1) ? 0xf800 : 0x001f;
    if (!write_column(5, 0, sizeof column[0], column)) return FALSE;
    grLfbWriteColorFormat(0);
    grLfbWriteColorSwizzle(TRUE, TRUE);
    if (!locked_column(6, 1, 0, 0xe003) || !locked_column(7, 5, 0, 0xffc5ff00)) return FALSE;
    // A native read ignores the requested write format and bus order.
    step = "LFB read mode";
    if (!grLfbLock(READ_BUFFER, BACK, 5, 1, FALSE, &m) || m.format || m.origin != 1 ||
        m.stride < 2 * width || !m.pixels) return FALSE;
    const WORD *row = (const WORD *)((const BYTE *)m.pixels + (width * 3 / 4 - TOP - 5*SIDE - 1) * m.stride);
    BOOL ok = row[LEFT] == 0x0823 && row[LEFT + SIDE] == 0xf800 && row[LEFT + 2*SIDE] == 0x001f;
    if (!grLfbUnlock(READ_BUFFER, BACK) || !ok) return FALSE;
    grLfbWriteColorSwizzle(FALSE, FALSE);

    // One DWORD and a final WORD, with a different alignment on the
    // second row. Include the two untouched neighbours in the read.
    step = "LFB odd rows";
    BYTE src[2][9], dst[2][13];
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 3; ++i) {
            WORD c = (WORD)(0x1234 + 3*j + i);
            __builtin_memcpy(src[j] + 1 + 2*i, &c, 2);
        }
        dst[j][0] = dst[j][11] = dst[j][12] = 0xa5;
    }
    if (!grLfbWriteRegion(BACK, LEFT + 1, TOP + 5*SIDE, 0, 3, 2,
#ifdef RS_GLIDE3
                          FALSE,
#endif
                          sizeof src[0], src[0] + 1) ||
        !grLfbReadRegion(BACK, LEFT, TOP + 5*SIDE, 5, 2, sizeof dst[0], dst[0] + 1)) return FALSE;
    for (unsigned j = 0; j < 2; ++j) {
        if (dst[j][0] != 0xa5 || dst[j][11] != 0xa5 || dst[j][12] != 0xa5) return FALSE;
        for (unsigned i = 0; i < 5; ++i) {
            WORD c;
            __builtin_memcpy(&c, dst[j] + 1 + 2*i, 2);
            if (c != (i && i < 4 ? 0x1233 + 3*j + i : 0x0823)) return FALSE;
        }
    }
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 0x0823;
    return write_column(0, 0, sizeof column[0], column) && rle_tiles();
}
