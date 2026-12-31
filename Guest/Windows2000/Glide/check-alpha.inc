// Read the RGB and auxiliary planes separately using only public calls.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL alpha_test;

static void alpha_strip(unsigned slot, unsigned alpha)
{
    Vertex2 a = ordered_vertex((slot % 8) * 8, (slot / 8) * 16);
    a.g = a.b = 0;
    a.a = (float)alpha;
    Vertex2 b = a, c = a, d = a;
    b.x = d.x = a.x + 8;
    c.y = d.y = a.y + 16;
    grDrawTriangle(&a,&b,&c);
    grDrawTriangle(&c,&b,&d);
}

static unsigned alpha_reference(unsigned x, unsigned y, BOOL aux)
{
    static const WORD color[] = {
        31,31,0x4017,0x4017,0xb808,0xc000,0xf800,31,
        0x0217,0x05c8,31,0x07e0,31,0xf800,0xb808,31
    };
    static const WORD opacity[] = {
        64,192,192,255,64,64,0,64,
        160,255,23,64,4096,57,81,64
    };
    unsigned slot = x/8 + (y/16)*8;
    return aux ? opacity[slot] : color[slot];
}

static BOOL alpha_linear(void)
{
    // A second identical green store reads the first one's new
    // destination alpha (160), then clamps the sum of 160 and 96.
    grLfbConstantAlpha(96);
#ifdef CHECK_EARLY
    grLfbBypassMode(0);
    grLfbWriteMode(0);
    volatile WORD *p = grLfbGetWritePtr(BACK);
    if (!p) return FALSE;
    grLfbBegin();
    unsigned stride = STRIDE;
#else
    Mapping2 m = {.size = sizeof m};
    if (!grLfbLock(WRITE_BUFFER, BACK, 0, 0, TRUE, &m)) return FALSE;
    volatile WORD *p = m.pixels;
    unsigned stride = m.stride / 2;
#endif
    for (unsigned y = 16; y < 32; ++y)
        for (unsigned x = 0; x < 16; ++x) {
            p[y*stride+x] = 0x07e0;
            if (x >= 8) p[y*stride+x] = 0x07e0;
        }
#ifdef CHECK_EARLY
    grLfbEnd();
    return TRUE;
#else
    return grLfbUnlock(WRITE_BUFFER, BACK);
#endif
}

static BOOL check_alpha(void)
{
    BYTE initial[512], both[512];
#ifdef CHECK_EARLY
    stage = 51;
#else
    step = "Auxiliary alpha";
#endif
    grGlideGetState(initial);
    grDepthBufferMode(0);
    grDitherMode(0);
    grColorCombine(1,0,0,0,FALSE);
    grAlphaCombine(1,0,0,0,FALSE);
    grColorMask(TRUE,TRUE);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grBufferClear(0xff0000ff,64,0x9123);
    grColorMask(FALSE,TRUE);
    alpha_strip(1,192);
    grColorMask(TRUE,TRUE);
    grAlphaBlendFunction(3,7,4,0);
    alpha_strip(2,192);
    grAlphaBlendFunction(3,7,4,4);
    grGlideGetState(both);
    grColorMask(FALSE,FALSE);
    grAlphaBlendFunction(4,0,0,0);
    grGlideSetState(both);
    alpha_strip(3,192);
    grColorMask(TRUE,FALSE);
    grAlphaBlendFunction(7,3,0,0);
    alpha_strip(4,72);
    grColorMask(TRUE,TRUE);
    grAlphaBlendFunction(15,0,0,4);
    alpha_strip(5,240);
    grAlphaBlendFunction(4,0,0,0);
    alpha_strip(6,200);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(128);
    alpha_strip(7,128);
    grAlphaTestFunction(7);

    grGlideSetState(both);
    if (!alpha_linear()) return FALSE;
    grColorMask(FALSE,TRUE);
    grClipWindow(16,16,24,32);
    grBufferClear(0xff00ff00,23,0xabcd);
    grColorMask(TRUE,FALSE);
    grClipWindow(24,16,32,32);
    grBufferClear(0xff00ff00,23,0xabcd);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);

    // Selecting depth must restore 16-bit writes and comparisons.
    grAlphaBlendFunction(4,0,4,0);
    grDepthBufferMode(1);
    grDepthBufferFunction(7);
    grDepthMask(TRUE);
    grColorMask(FALSE,TRUE);
    alpha_strip(12,13);
    grDepthMask(FALSE);
    grDepthBufferMode(0);
    grColorMask(TRUE,TRUE);
    alpha_strip(13,57);
    grAlphaBlendFunction(7,3,3,5);
    alpha_strip(14,81);
    grColorMask(FALSE,FALSE);
    grAlphaBlendFunction(3,7,4,4);
    alpha_strip(15,200);
    BOOL ok = check_tile(BACK,alpha_reference) && check_tile(AUX_BUFFER,alpha_reference);
    grGlideSetState(initial);
    return ok;
}
