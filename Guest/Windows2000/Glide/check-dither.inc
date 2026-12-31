// Eight RGB565 bands through the public Glide entry points.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL dither_test;

static void dither_band(unsigned left, unsigned right, BOOL black)
{
    Vertex2 p = ordered_vertex(left,0);
    p.r = black ? 0 : 85;
    p.g = black ? 0 : 115;
    p.b = black ? 0 : 201;
    Vertex2 q = p, r = p, s = p;
    q.x = s.x = right;
    r.y = s.y = AA_HEIGHT;
    grDrawTriangle(&p,&q,&r);
    grDrawTriangle(&r,&q,&s);
}

static unsigned dither_reference(unsigned x, unsigned y, BOOL z)
{
    (void)z;
    // RGB(85,115,201) splits at three different thresholds, so all
    // four phases of the small matrix have a distinct 565 value.
    static const WORD small[] = {0x5398,0x53b9,0x5bb9,0x5399};
    static const WORD large[] = {
        0x5398,0x5398,0x5398,0x53b9, 0x5bb9,0x5398,0x5bb9,0x5398,
        0x5398,0x5bb9,0x5398,0x5399, 0x5bb9,0x5398,0x5bb9,0x5398
    };
    unsigned i = (y&3)*4+(x&3);
    switch (x/8) {
    case 0: case 4: return large[i];
    case 1: case 3: return small[(y&1)*2+(x&1)];
    case 2: case 5: return 0x5399;
    // Half-transparent black over 0x5399. Only the 4x4 mode
    // compensates for destination quantization before blending.
    case 6: return i==0 || i==10 ? 0x29cc : 0x29cd;
    default: return 0x29cd;
    }
}

static BOOL check_dither(void)
{
    BYTE initial[512], mode[512];
#ifdef CHECK_EARLY
    stage=43;
#else
    step="Dither RGB";
#endif
    grGlideGetState(initial);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grBufferClear(0,0,65535);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    dither_band(0,8,FALSE);         // default after each open
    grDitherMode(1);
    dither_band(8,16,FALSE);
    grGlideGetState(mode);
    grDitherMode(0);
    dither_band(16,24,FALSE);
    dither_band(40,64,FALSE);       // base for mask and blend probes
    grGlideSetState(mode);
    dither_band(24,32,FALSE);
    grDitherMode(2);
    dither_band(32,40,FALSE);
    grColorMask(FALSE,FALSE);
    dither_band(40,48,TRUE);
    grColorMask(TRUE,FALSE);
    grAlphaBlendFunction(1,5,4,0);
    dither_band(48,56,TRUE);
    grDitherMode(1);
    dither_band(56,64,TRUE);
    BOOL ok = check_tile(BACK,dither_reference);
    grGlideSetState(initial);
    return ok;
}
