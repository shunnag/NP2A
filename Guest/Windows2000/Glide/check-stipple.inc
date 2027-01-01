// Glide 3. Check pattern selection at physical screen coordinates,
// order-dependent rotation and restart of the programmed pattern.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
API(void, grStippleMode, unsigned);
API(void, grStipplePattern, DWORD);
static BYTE stipple_initial[512];

static void stipple_rect(unsigned x, unsigned y, unsigned w, unsigned h, BOOL lower)
{
    if (lower) y = width * 3 / 4 - y;
    Vertex2 a = ordered_vertex(x, y), b = a, c = a, d = a;
    b.x = d.x = x+w;
    c.y = d.y = lower ? y-h : y+h;
    grDrawTriangle(&a, &b, &c);
    grDrawTriangle(&c, &b, &d);
}

static unsigned stipple_grid(unsigned x, unsigned y, BOOL z)
{
    static const BYTE rows[] = {0x18, 0xde, 0xa7, 0};
    if (rows[y%4] & (0x80u >> (x%8))) return z ? 4096 : 0xffff;
    return z ? 65535 : 0;
}

static void stipple_row(unsigned y)
{
    // At pixel centre y+0.5, x is in [0,17).
    Vertex2 a = ordered_vertex(0,y), b = a, c = a;
    b.x = 34;
    c.y += 1;
    grDrawTriangle(&a, &b, &c);
}

#define STIPPLE_WORD 0x81234567u
static unsigned stipple_shift(unsigned x, unsigned y, BOOL z)
{
    (void)z;
    if (!y && x < 5) return 0xffff;
    unsigned bit;
    if ((y == 2 || y == 4 || y == 6 || y == 8) && x < 17)
        bit = x + (y == 2 ? 5 : y == 4 ? 22 : 0);
    else if (y == 10 && x < 9) bit = 17+x;
    else if (y == 11) bit = 26+x%8; // Row 3 starts at the new high bit.
    else return 0;
    return (STIPPLE_WORD & (0x80000000u >> (bit%32))) ? 0xffff : 0;
}

static BOOL stipple_tile(unsigned buffer, unsigned (*expected)(unsigned, unsigned, BOOL))
{
    if (!stipple32_test) return check_tile(buffer, expected);
    static DWORD tile[AA_HEIGHT][AA_WIDTH+1];
    BOOL aux = buffer == AUX_BUFFER;
    for (unsigned y=0; y<AA_HEIGHT; ++y) tile[y][AA_WIDTH] = 0x17cb1a9f;
    if (!grLfbReadRegion(buffer,0,0,AA_WIDTH,AA_HEIGHT,sizeof tile[0],tile)) return FALSE;
    for (unsigned y=0; y<AA_HEIGHT; ++y) {
        if (tile[y][AA_WIDTH] != 0x17cb1a9f) return FALSE;
        for (unsigned x=0; x<AA_WIDTH; ++x) {
            DWORD color = expected(x,y,aux);
            if (aux) color |= 0x49000000u;
            else if (color) color = 0x80ffffffu;
            if (tile[y][x] != color) {
                failed_x=x; failed_y=y; wanted=color; actual=tile[y][x];
                return FALSE;
            }
            ++samples;
        }
    }
    return TRUE;
}

static BOOL check_stipple(void)
{
    if (!grGetProcAddress("grStipplePattern") || !grGetProcAddress("grStippleMode")) {
        missing_extension = "Glide 3 stipple";
        return FALSE;
    }
    step = "Stipple pattern";
    grGlideGetState(stipple_initial);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grStipplePattern(0x00a7de18);
    grStippleMode(1);
    saved[state_bytes] = 0x4a;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0x4a || !reset_perf()) return FALSE;
    if (stipple32_test) {
        // A cleared stencil byte must survive the mask, the LESS test
        // and the switch of origin. Match ordered_vertex's alpha in LFB.
        FillExt3 clear = (FillExt3)grGetProcAddress("grBufferClearExt");
        WriteExt3 write = (WriteExt3)grGetProcAddress("grStencilMaskExt");
        if (!clear || !write) return FALSE;
        grEnable(7);
        write(255);
        clear(0,0,65535,0x49);
        grDisable(7);
        grLfbConstantAlpha(128);
        grGlideGetState(saved);
    } else grBufferClear(0,0,65535);
    stipple_rect(0,0,AA_WIDTH,AA_HEIGHT,FALSE);
    stipple_rect(0,0,AA_WIDTH,AA_HEIGHT,FALSE);
    // Exactly 13 bits set per 32 pixels. The second identical
    // rectangle fails LESS only at the positions passing the mask.
    if (!perf_is(4096,0,832,0,2880) || !stipple_tile(BACK,stipple_grid) ||
        !stipple_tile(AUX_BUFFER,stipple_grid)) return FALSE;

    step = "Stipple state and origin";
    grStippleMode(0);
    grStipplePattern(0);
    grGlideSetState(saved);
    unsigned height = width * 3 / 4;
    grSstOrigin(1);
    grClipWindow(0,height-AA_HEIGHT,AA_WIDTH,height);
    grBufferClear(0,0,65535);
    stipple_rect(0,0,AA_WIDTH,AA_HEIGHT,TRUE);
    if (!stipple_tile(BACK,stipple_grid) || !stipple_tile(AUX_BUFFER,stipple_grid)) return FALSE;
    grSstOrigin(0);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    step = "Stipple LFB";
    WORD white[AA_WIDTH];
    for (unsigned x=0; x<AA_WIDTH; ++x) white[x] = 0xffff;
    grBufferClear(0,0,65535);
    for (unsigned y=0; y<AA_HEIGHT; ++y) for (unsigned x=0; x<AA_WIDTH; ++x)
        aa_pixels[y][x] = 0xffff;
    if (!grLfbWriteRegion(BACK,0,0,0,AA_WIDTH,AA_HEIGHT,TRUE,sizeof aa_pixels[0],aa_pixels)) return FALSE;
    if (!stipple_tile(BACK,stipple_grid)) return FALSE;

    step = "Stipple rotate";
    grBufferClear(0,0,65535);
    grStippleMode(0);
    grStipplePattern(STIPPLE_WORD);
    stipple_rect(0,0,5,1,FALSE);
    grStippleMode(2);
    grGlideGetState(saved);
    stipple_row(2);
    grFinish();
    grStippleMode(2);
    stipple_row(4);
    grGlideSetState(saved);
    stipple_row(6);
    grStipplePattern(STIPPLE_WORD);
    stipple_row(8);
    if (!grLfbWriteRegion(BACK,0,10,0,9,1,TRUE,sizeof white,white)) return FALSE;
    grStippleMode(1);
    if (!grLfbWriteRegion(BACK,0,11,0,AA_WIDTH,1,TRUE,sizeof white,white)) return FALSE;
    if (!stipple_tile(BACK,stipple_shift)) return FALSE;
    grGlideSetState(stipple_initial);
    return TRUE;
}
#undef STIPPLE_WORD

static void show_stipple(void)
{
    // Choose a non-aligned origin. The host checks the displayed
    // pixels independently, including the zero row in the mask.
    grGlideGetState(saved);
    grGlideSetState(stipple_initial);
    grClipWindow(317,15,317+AA_WIDTH,15+AA_HEIGHT);
    grBufferClear(0,0,65535);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    grStippleMode(1);
    grStipplePattern(0x00a7de18);
    stipple_rect(317,15,AA_WIDTH,AA_HEIGHT,FALSE);
    grGlideSetState(saved);
}
