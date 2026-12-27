// The visible page and the next back buffer keep different contents.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL front_row(unsigned buffer, const WORD colors[8])
{
    for (unsigned y = 0; y < SIDE; ++y) pixels[y][W] = 0xa716;
    if (!grLfbReadRegion(buffer, LEFT, TOP + 5*SIDE, W, SIDE, sizeof pixels[0], pixels)) return FALSE;
    for (unsigned y = 0; y < SIDE; ++y) {
        if (pixels[y][W] != 0xa716) return FALSE;
        for (unsigned x = 0; x < W; ++x) {
            wanted = colors[x / SIDE];
            actual = pixels[y][x];
            if (actual != wanted) {
                failed_x = x;
                failed_y = y;
                return FALSE;
            }
            ++samples;
        }
    }
    return TRUE;
}

// Paint a distinct hidden row and change the front independently.
// Two swaps later the edited front must come back as the new back.
static BOOL check_triple(void)
{
    static const DWORD colors[] = {0xffff0000,0xff00ff00,0xff0000ff,0xffffff00,0xffff00ff,0xff00ffff};
    static const WORD rgb[] = {0xf800,0x07e0,0x001f,0xffe0,0xf81f,0x07ff};
    WORD pages[3][8] = {{0}};
    grColorCombine(1, 0, 0, 0, FALSE);
    for (unsigned i = 0; i < 6; ++i) {
        unsigned front = i % 3, back = (i + 1) % 3;
        step = "Third page";
        if (!wait_swap(front) || (i >= 2 && !front_row(BACK, pages[back]))) return FALSE;
        grRenderBuffer(BACK);
        grBufferClear(colors[i], 0, 65535);
        grRenderBuffer(FRONT);
        grBufferClear(0, 0, 65535);
        tile(40+i, 0xffffffff);
        for (unsigned j = 0; j < 8; ++j) {
            pages[back][j] = rgb[i];
            pages[front][j] = j == i ? 0xffff : 0;
        }
        step = "Triple front";
        if (!front_row(FRONT, pages[front]) || !wait_swap(front)) return FALSE;
        grRenderBuffer(BACK);
        step = "Triple back";
        if (!front_row(BACK, pages[back])) return FALSE;
        grBufferSwap(i % 3);
        ++frames;
        step = "Triple swap";
        if (!wait_swap(back) || !front_row(FRONT, pages[back])) return FALSE;
    }
    return TRUE;
}

static BOOL check_front(void)
{
    static const WORD hidden[] = {0xffff,31,31,31,31,31,31,31};
    static const WORD visible[] = {0xf800,0x07e0,31,0x07ff,0xffe0,0xf81f,0xf800,0xf800};
    static const WORD final[] = {0xf800,0x07e0,31,0x07ff,0xffe0,0xf81f,0xffff,0xf800};
    unsigned y0 = TOP + 5*SIDE;
    step = "Front initial swap";
    if (!wait_swap(0)) return FALSE;
    grBufferClear(0xff0000ff, 0, 65535);
    grRenderBuffer(FRONT);
    grClipWindow(LEFT, y0, LEFT + W, y0 + SIDE);
    grBufferClear(0xffff0000, 0, 65535);
    grClipWindow(0, 0, width, width*3/4);
    grColorCombine(1, 0, 0, 0, FALSE);
    grGlideGetState(saved);
    grRenderBuffer(BACK);
    tile(40, 0xffffffff);
    grGlideSetState(saved);
    tile(41, 0xff00ff00);
    tile(42, 0xff0000ff);
    tile(43, 0xff00ffff);
    step = "Front LFB write";
    for (unsigned y = 0; y < SIDE; ++y)
        for (unsigned x = 0; x < SIDE; ++x) column[y][x] = 0xffe0;
    if (!grLfbWriteRegion(FRONT, LEFT+4*SIDE, y0, 0, SIDE, SIDE,
#ifdef RS_GLIDE3
                          FALSE,
#endif
                          sizeof column[0], column)) return FALSE;
    step = "Front LFB lock";
    Mapping2 m = {.size=sizeof m};
    if (!grLfbLock(WRITE_BUFFER, FRONT, 0, 0, FALSE, &m)) return FALSE;
    for (unsigned y = y0; y < y0+SIDE; ++y) {
        WORD *row = (WORD *)((BYTE *)m.pixels + m.stride * y);
        for (unsigned x = LEFT+5*SIDE; x < LEFT+6*SIDE; ++x) row[x] = 0xf81f;
    }
    if (grLfbUnlock(WRITE_BUFFER, BACK) || !grLfbUnlock(WRITE_BUFFER, FRONT)) return FALSE;
    step = "Back after front draw";
    if (!front_row(BACK, hidden)) return FALSE;
    step = "Front after back lock";
    if (!front_row(FRONT, visible) || !wait_swap(0)) return FALSE;
    step = "Front target swap";
    grBufferSwap(0);
    if (!wait_swap(1) || !front_row(FRONT, hidden) || !front_row(BACK, visible)) return FALSE;
    grBufferSwap(1);
    step = "Live front update";
    if (!wait_swap(0)) return FALSE;
    // No presentation follows this draw. The host must see white in
    // the seventh tile while the other five rows stay unchanged.
    tile(46, 0xffffffff);
    return front_row(FRONT, final) && front_row(BACK, hidden) && wait_swap(0);
}
