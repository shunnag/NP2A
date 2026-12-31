// Test writes in bus order. Two identical stores must perform two
// blends, including when there is no change to the staging word.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static WORD pipe_reference(unsigned slot, unsigned x)
{
    BOOL right = x % SIDE >= SIDE / 2;
    switch (slot) {
    case 40: return right ? 0xc007 : 0x800f;
    case 43: return right ? 0 : 0x001f;
    case 44: return 0x07e0;
    case 45: return 0xffe0;
    case 46: return 0xf81f;
    default: return 0;
    }
}

static BOOL pipe_tiles(void)
{
    enum { Y0 = TOP + 5 * SIDE };
    Mapping2 m = {.size = sizeof m};
#ifdef RS_GLIDE3
    step = "LFB pipeline support";
    int enabled = 0;
    if (grGet(9, 4, &enabled) != 4 || enabled != 1) return FALSE;
#endif
    step = "Pipeline 565";
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 31;
    if (!write_column(0, 0, sizeof column[0], column)) return FALSE;
    grLfbConstantAlpha(128);
    grLfbConstantDepth(0x2345);
    grAlphaBlendFunction(1, 5, 4, 0);
    grDepthBufferMode(1);
    grDepthBufferFunction(3);
    grDepthMask(TRUE);
    grDepthBiasLevel(4000);
    grGlideGetState(saved);
    grLfbConstantAlpha(0);
    grLfbConstantDepth(0);
    grGlideSetState(saved);
    unsigned origin = frames & 1;
    if (!grLfbLock(WRITE_BUFFER, BACK, 0, origin, TRUE, &m) ||
        !m.pixels || m.format || m.origin != origin || m.stride < width * 2) return FALSE;
    for (unsigned y = Y0; y < Y0 + SIDE; ++y) {
        unsigned row = origin ? width * 3 / 4 - 1 - y : y;
        volatile WORD *p = (WORD *)((BYTE *)m.pixels + row * m.stride);
        for (unsigned x = LEFT; x < LEFT + SIDE; ++x) {
            p[x] = 0xf800;
#ifdef RS_GLIDE3
            if (y >= Y0 + SIDE / 2) continue;
#endif
            if (x >= LEFT + SIDE / 2) p[x] = 0xf800;
        }
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
#ifdef RS_GLIDE3
    // The lower right quarter must get the same second blend from
    // one compressed run as the upper right gets from repeated stores.
    step = "Pipeline RLE16";
    const DWORD red = ((SIDE * SIDE / 4) << 16) | 0xf800;
    if (!grLfbWriteRegion(BACK, LEFT + SIDE/2, Y0 + SIDE/2, 0x80, SIDE/2, SIDE/2,
                          TRUE, 0, &red)) return FALSE;
#endif
    grAlphaBlendFunction(4, 0, 4, 0);
    grDepthBiasLevel(0);
    grDepthBufferFunction(1);

    step = "Pipeline 8888";
    grLfbConstantAlpha(0);
    grLfbConstantDepth(0x4567);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    grChromakeyMode(1);
    grChromakeyValue(0xff00ff00);
    grClipWindow(0, 0, LEFT + 3 * SIDE + SIDE / 2, width * 3 / 4);
    if (!grLfbLock(WRITE_BUFFER, BACK, 5, 0, TRUE, &m) || !m.pixels ||
        m.format != 5 || m.stride < width * 4) return FALSE;
    for (unsigned y = Y0; y < Y0 + SIDE; ++y) {
        volatile DWORD *p = (DWORD *)((BYTE *)m.pixels + y * m.stride);
        for (unsigned x = LEFT + SIDE; x < LEFT + 2 * SIDE; ++x) {
            p[x] = 0x7fff0000;
            p[x + SIDE] = 0xff00ff00;
            p[x + 2 * SIDE] = 0x800000ff;
        }
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
    grClipWindow(0, 0, width, width * 3 / 4);
    grChromakeyMode(0);
    grAlphaTestFunction(7);
    grLfbConstantAlpha(255);

    step = "Pipeline RGB+Z";
#ifdef RS_GLIDE3
    static DWORD data[SIDE][SIDE + 1];
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) data[SIDE-1-y][x] = 0x123407e0 + (y << 16);
    if (!grLfbWriteRegion(BACK, LEFT + 4 * SIDE, Y0, 12, SIDE, SIDE, TRUE,
                          -(int)sizeof data[0], data[SIDE-1])) return FALSE;
#endif
    if (!grLfbLock(WRITE_BUFFER, BACK, 12, 0, TRUE, &m)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) {
        volatile DWORD *p = (DWORD *)((BYTE *)m.pixels + (Y0 + y) * m.stride);
        for (unsigned x = LEFT + 4 * SIDE; x < LEFT + 5 * SIDE; ++x) {
#ifndef RS_GLIDE3
            p[x] = 0x123407e0 + (y << 16);
#endif
            p[x] = 0x2000f800;
            p[x + SIDE] = 0x7654ffe0;
        }
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;

    step = "Pipeline masks";
    grDepthMask(FALSE);
    if (!grLfbLock(WRITE_BUFFER, BACK, 0, 0, TRUE, &m)) return FALSE;
    for (unsigned y = Y0; y < Y0 + SIDE; ++y) {
        WORD *p = (WORD *)((BYTE *)m.pixels + y * m.stride);
        for (unsigned x = LEFT + 6 * SIDE; x < LEFT + 7 * SIDE; ++x) p[x] = 0xf81f;
    }
    if (!grLfbUnlock(WRITE_BUFFER, BACK)) return FALSE;
    grDepthMask(TRUE);
    grColorMask(FALSE, FALSE);
    if (!grLfbLock(WRITE_BUFFER, AUX_BUFFER, 15, 0, TRUE, &m)) return FALSE;
    for (unsigned y = Y0; y < Y0 + SIDE; ++y) {
        WORD *p = (WORD *)((BYTE *)m.pixels + y * m.stride);
        for (unsigned x = LEFT + 7 * SIDE; x < LEFT + W; ++x) p[x] = 3210;
    }
    if (!grLfbUnlock(WRITE_BUFFER, AUX_BUFFER)) return FALSE;
    grColorMask(TRUE, FALSE);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    grLfbConstantDepth(0);

    step = "Pipeline depth";
    if (!grLfbReadRegion(AUX_BUFFER, LEFT, Y0, W, SIDE, sizeof pixels[0], pixels)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < W; ++x) {
            static const WORD depth[] = {0x2345,65535,65535,0x4567,0x1234,0x7654,65535,3210};
            unsigned i = x / SIDE;
            wanted = depth[i];
            if (i == 3 && x % SIDE >= SIDE / 2) wanted = 65535;
            if (i == 4) wanted += y;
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
