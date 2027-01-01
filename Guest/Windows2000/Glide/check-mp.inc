// Exercise both virtual stages using the same physical TMU. Read back
// the RGB565 destination and depth, including the shared diagonal.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL mp_test;
API(void, guMPInit, void);
API(void, guMPTexCombineFunction, unsigned);
API(void, guMPTexSource, unsigned, unsigned);
API(void, guMPDrawTriangle, const Vertex2 *, const Vertex2 *, const Vertex2 *);
#ifdef CHECK_EARLY
API(void, grTexDetailControl, unsigned, int, BYTE, float);
API(void, grChromakeyMode, unsigned);
#endif

static unsigned mp_errors;
static void __cdecl mp_error(const char *text, BOOL fatal)
{
    if (!text || !*text || fatal) mp_errors = 100;
    else if (++mp_errors == 1) guMPTexSource(2,0); // recursion guard
}

static unsigned mp_reference(unsigned x, unsigned y, BOOL depth)
{
    (void)y;
    // Two separate 565 passes, with detail capped at 63/255
    // and a fractional LOD of 64/255. Full fog adds blue once.
    static const WORD expected[8] = {
        0xffe0,0x001f,0xc1e0,0x3e00,0xba00,0x45e0,0x000f,0x000f
    };
    return depth ? 4096 : expected[x/8];
}

static BOOL mp_textures(void)
{
    static const WORD color[] = {0xf800,0x07e0,0xf81f,0x07ff,0x07e0,0xf81f};
    static WORD data[6][85];
    for (unsigned i = 0; i < 6; ++i) {
        unsigned id = guTexAllocateMemory(i >= 4,3,8,8,RGB565,1,8,5,3,0,0,0,0,.25f,FALSE);
        if (id != i) return FALSE;
        for (unsigned j = 0; j < 85; ++j) data[i][j] = color[i];
        guTexDownloadMipMap(id, data[i], NULL);
    }
    return TRUE;
}

static BOOL mp_invalid(void)
{
    Vertex2 a = ordered_vertex(0,0), b = ordered_vertex(8,0), c = ordered_vertex(0,32);
    mp_errors = 0;
    grErrorSetCallback(mp_error);
    guMPTexSource(0,0);
    guMPTexSource(1,1);
    guTexMemReset();
    if (!mp_textures()) return FALSE;
    guMPDrawTriangle(&a,&b,&c); // old handle numbers were reused
    guMPTexSource(2,0);
    guMPTexSource(0,0);
    guMPTexSource(1,6);
    guMPDrawTriangle(&a,&b,&c); // the second handle is out of range
    guMPTexSource(1,1);
    guMPTexCombineFunction(6);  // subtraction is not a CVG blend mode
    guMPDrawTriangle(&a,&b,&c);
    guMPTexCombineFunction(0);
    grAlphaTestFunction(1);
    guMPDrawTriangle(&a,&b,&c);
    grAlphaTestFunction(7);
    grAlphaBlendFunction(1,5,4,0);
    guMPDrawTriangle(&a,&b,&c);
    grAlphaBlendFunction(4,0,4,0);
    grAlphaControlsITRGBLighting(TRUE);
    guMPDrawTriangle(&a,&b,&c);
    grAlphaControlsITRGBLighting(FALSE);
    grChromakeyMode(1);
    guMPDrawTriangle(&a,&b,&c);
    grChromakeyMode(0);
    grTexMultibase(0,TRUE);
    guMPDrawTriangle(&a,&b,&c);
    grTexMultibase(0,FALSE);
    HandleInfo *second = guTexGetMipMapInfo(1);
    if (!second) return FALSE;
    second->unit = 1;
    guMPDrawTriangle(&a,&b,&c); // modified public record, no first pass either
    second->unit = 0;
    guMPInit();
    guMPDrawTriangle(&a,&b,&c);
    grErrorSetCallback(NULL);
    return mp_errors == 11 && check_stats(0,0);
}

static unsigned mp_bias_reference(unsigned x, unsigned y, BOOL depth)
{
    // In the rightmost strip the new triangles are behind the first tile.
    if (x >= 48) return mp_reference(x,y,depth);
    if (depth) return x < 16 ? 4096 : 2048;
    return x < 32 ? 0xffe8 : 0x0008;
}

static BOOL mp_other_unit(void)
{
    // Draw over the previous tile. Check a single colour bias when
    // adding the two textures, and a single scale when multiplying.
    static const unsigned ids[4][2] = {{0,1},{0,4},{5,3},{4,5}};
    grFogMode(0);
    grConstantColorValue(0xff000040);
    for (unsigned i = 0; i < 4; ++i) {
        grDepthBufferMode(i != 0);
        grDepthMask(i != 0);
        grColorCombine(i == 2 ? 3 : 4, i == 2 ? 1 : 8, 1, 1, FALSE);
        guMPTexCombineFunction(i == 2 ? 1 : 0);
        guMPTexSource(0,ids[i][0]);
        guMPTexSource(1,ids[i][1]);
        Vertex2 a = ordered_vertex(i*16,0);
        a.ooz = i == 3 ? 8192 : 2048;
        Vertex2 b=a,c=a,d=a;
        b.x = d.x = (i+1)*16;
        c.y = d.y = AA_HEIGHT;
        guMPDrawTriangle(&a,&b,&c);
        guMPDrawTriangle(&c,&b,&d);
        if (guTexGetCurrentMipMap(ids[i][1] >= 4) != ids[i][1]) return FALSE;
    }
    return check_stats(50,50) && check_tile(BACK,mp_bias_reference) &&
           check_tile(AUX_BUFFER,mp_bias_reference);
}

static BOOL check_mp(void)
{
#ifdef CHECK_EARLY
    stage = 53;
#else
    step = "Glide 2 multipass";
#endif
    BYTE initial[512];
    grGlideGetState(initial);
    grClipWindow(0,0,AA_WIDTH,AA_HEIGHT);
    grDitherMode(0);
    grDepthBufferMode(1);
    grDepthBufferFunction(1);
    grDepthMask(TRUE);
    grBufferClear(0,0,65535);
    grColorCombine(3,8,0,1,FALSE);
    grTexDetailControl(0,7,7,.25f);
    grFogColorValue(0xff00007c);
    if (!reset_stats() || !mp_invalid()) return FALSE;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned fn = i % 6;
        unsigned id = fn == 1 ? 2 : 0;
        guMPTexSource(0,id);
        guMPTexSource(1,id+1);
        if (i) guMPTexCombineFunction(fn); // initial mode is ADD
        grFogMode(i >= 6 ? 1 : 0);
        guTexSource(id+1);
        static BYTE before[312], after[312];
        grGlideGetState(before);
        Vertex2 a = ordered_vertex(i*8,0);
        a.a = 255;
        Vertex2 b=a,c=a,d=a;
        b.x = d.x = (i+1)*8;
        c.y = d.y = AA_HEIGHT;
        b.uv[0].s = d.uv[0].s = 256;
        guMPDrawTriangle(&a,&b,&c);
        guMPDrawTriangle(&c,&b,&d);
        if (guTexGetCurrentMipMap(0) != id+1) return FALSE;
        grGlideGetState(after);
        for (unsigned k = 0; k < sizeof before; ++k) if (before[k] != after[k]) return FALSE;
    }
    if (!check_stats(34,34) || !check_tile(BACK,mp_reference) || !check_tile(AUX_BUFFER,mp_reference))
        return FALSE;
    if (!mp_other_unit()) return FALSE;
    guTexMemReset();
    grGlideSetState(initial);
    return TRUE;
}
