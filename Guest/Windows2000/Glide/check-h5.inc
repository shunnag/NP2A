// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Exercise the public stdcall ABI, just as a Glide 3 application does.
// These values are from the Glide 3 extension interface. The probe
// deliberately does not include any private driver or combiner header.
typedef void (WINAPI *FramebufferExt)(unsigned,unsigned,unsigned,unsigned,unsigned,BOOL,unsigned,BOOL,unsigned,BOOL);
typedef void (WINAPI *TextureExt)(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,BOOL,unsigned,BOOL,unsigned,BOOL);
typedef void (WINAPI *ConstantExt)(unsigned,DWORD);

static BOOL combine_tiles(void)
{
    enum {
        ZERO=0, TEX_A=1, LOCAL_A=2, OTHER_A=3, RAW_B=4, CONST_A=5, CONST_RGB=6,
        DETAIL=7, ITER_A=8, ITER_RGB=9, LOCAL_RGB=11, LOD_FRAC=12, PREV_A=13,
        PREV_RGB=14, TEX_RGB=15, TMU_A=16, TMU_RGB=17,
        X=1, ONE_MINUS=2, NEG=3, HALF_BIAS=4
    };
    step = "Glide 3 COMBINE";
    FramebufferExt rgb = (FramebufferExt)grGetProcAddress("grColorCombineExt");
    FramebufferExt alpha = (FramebufferExt)grGetProcAddress("grAlphaCombineExt");
    TextureExt tex = (TextureExt)grGetProcAddress("grTexColorCombineExt");
    TextureExt ta = (TextureExt)grGetProcAddress("grTexAlphaCombineExt");
    ConstantExt constant = (ConstantExt)grGetProcAddress("grConstantColorValueExt");
    if (!rgb || !alpha || !tex || !ta || !constant) return FALSE;
    BYTE restore[sizeof saved];
    grGlideGetState(restore);
    grVertexLayout(0x41, offsetof(Vertex2, uv[1]), 1);
    grVertexLayout(0x51, offsetof(Vertex2, uv[1].q), 1);
    WORD texels[85];
    Texture2 map = {LOD_1, LOD_8, SQUARE, RGB565, texels};
    for (unsigned j = 0; j < 2; ++j) {
        for (unsigned i = 0; i < 85; ++i) texels[i] = j ? 0x07e0 : 0xf800;
        grTexDownloadMipMap(j, 4096, 3, &map);
        grTexSource(j, 4096, 3, &map);
        grTexFilterMode(j, 0, 0);
        grTexMipMapMode(j, 0, FALSE);
        grTexLodBiasValue(j, 0);
    }

    rgb(ITER_RGB,X,0,0,ZERO,1,0,0,0,0);
    tile(40, 0x7f204080);
    rgb(ITER_RGB,ONE_MINUS,0,0,ZERO,1,0,0,0,0);
    tile(41, 0xffff00ff);
    rgb(ITER_RGB,HALF_BIAS,0,0,ZERO,1,0,0,1,0);
    tile(42, 0xffc080ff);
    grConstantColorValue(0xff4090ff);
    rgb(ITER_RGB,NEG,CONST_RGB,X,ZERO,1,0,0,0,0);
    tile(43, 0xff802080);
    grConstantColorValue(0x3fff0000);
    rgb(ITER_RGB,X,CONST_RGB,NEG,ITER_A,0,RAW_B,0,0,0);
    tile(44, 0x7f00ff00);
    rgb(0,0,CONST_RGB,0,0,0,RAW_B,1,0,0);
    tile(45, 0);
    // Both aliases are live even with alpha testing off, even when
    // the alpha equation has zeroed the two operands at its adder.
    alpha(ITER_A,0,CONST_A,0,ZERO,1,0,0,0,0);
    rgb(ITER_RGB,X,0,0,LOCAL_A,0,0,0,0,0);
    tile(46, 0x80ffffff);
    rgb(ITER_RGB,X,0,0,OTHER_A,0,0,0,0,0);
    tile(47, 0x80ffffff);

    rgb(TEX_RGB,X,0,0,ZERO,1,0,0,0,0);
    alpha(TEX_A,X,0,0,ZERO,1,0,0,0,0);
    tex(1,LOCAL_RGB,X,0,0,ZERO,1,0,0,0,0);
    tex(0,LOCAL_RGB,X,0,0,ZERO,1,0,0,0,0);
    tile(48, 0);
    tex(0,PREV_RGB,X,0,0,ZERO,1,0,0,0,0);
    tile(49, 0);
    constant(0, 0x7f103050);
    tex(0,LOCAL_RGB,X,PREV_RGB,NEG,TMU_A,0,RAW_B,0,0,0);
    tile(50, 0);
    constant(1, 0x7f204080);
    tex(1,TMU_RGB,X,0,0,ZERO,1,0,0,0,0);
    tex(0,PREV_RGB,X,0,0,ZERO,1,0,0,0,0);
    tile(51, 0);
    tex(0,TMU_RGB,X,0,0,ZERO,1,0,0,2,0);
    tile(52, 0);
    tex(0,LOCAL_RGB,X,0,0,ZERO,1,0,0,0,0);
    ta(0,ITER_A,X,0,0,ZERO,1,0,0,0,0);
    grAlphaTestFunction(2);
    grAlphaTestReferenceValue(128);
    tile(53, 0x80000000);
    tile(54, 0x7f000000);
    grAlphaTestFunction(7);
    ta(1,TMU_A,X,0,0,ZERO,1,0,0,0,0);
    tex(0,PREV_A,X,0,0,ZERO,1,0,0,0,0);
    tile(55, 0);

    constant(0, 0xff804020);
    tex(0,TMU_RGB,X,0,0,ZERO,1,0,0,0,0);
    tile(56, 0);
    saved[state_bytes] = 0xb3;
    grGlideGetState(saved);
    if (saved[state_bytes] != 0xb3) return FALSE;
    constant(0, ~0u);
    grTexCombine(0, 1,0,1,0,0,0);
    grColorCombine(1,0,0,0,0);
    grGlideSetState(saved);
    tile(57, 0);
    // The older calls override exactly the addressed stage.
    tex(1,LOCAL_RGB,X,0,0,ZERO,1,0,0,0,0);
    grTexCombine(0, 3,8,3,8,0,0);
    tile(58, 0);
    tex(0,LOCAL_RGB,X,0,0,ZERO,1,0,0,0,0);
    grColorCombine(3,8,0,1,0);
    tile(59, 0);
    grChromakeyMode(1);
    grChromakeyValue(0xff00ff00);
    rgb(ITER_RGB,0,0,0,ZERO,1,TEX_RGB,0,0,0);
    tile(60, 0xff00ff00);
    tile(61, 0xff00fe00);
    grChromakeyMode(0);
    rgb(TEX_RGB,X,0,0,ZERO,1,0,0,0,0);
    grTexDetailControl(0, 6, 7, 1.f);
    tex(0,PREV_RGB,X,LOCAL_RGB,NEG,DETAIL,0,RAW_B,0,0,0);
    draw(62, ~0u, 0, 1, 1024, 0, FALSE);
    grTexMipMapMode(0, 1, FALSE);
    grTexLodBiasValue(0, .25f);
    tex(0,PREV_RGB,X,LOCAL_RGB,NEG,LOD_FRAC,0,RAW_B,0,0,0);
    draw(63, ~0u, 0, 1, 1024, 0, FALSE);
    grGlideSetState(restore);
    return TRUE;
}
