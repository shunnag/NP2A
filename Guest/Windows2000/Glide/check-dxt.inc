/* One DXT1 chain, a narrow pair of rows, and all four alpha formats.
 * Only public Glide calls are used. Each tile samples one known pixel.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL dxt_tiles(void)
{
    BYTE original[sizeof saved];
    grGlideGetState(original);
    static const DWORD chain[][2] = {
        {0xf800,0}, {0x07e0,0}, {0x001f,0}, {0x07ff,0}, // 8x8
        {0x07e0,0}, {0xf800,0}, {0xffff,0}               // 4, 2, 1
    };
    static const DWORD yellow = 0xffe0;
    Texture2 map = {LOD_1, LOD_8, SQUARE, ARGB_CMP_DXT1, chain};
    if (grTexTextureMemRequired(3,&map) != 80 || grTexTextureMemRequired(1,&map) != 32 ||
        grTexTextureMemRequired(2,&map) != 48) return FALSE;
    grTexFilterMode(0,0,0);
    grColorCombine(3,8,0,1,FALSE);
    grAlphaCombine(3,8,0,1,FALSE);
    grTexCombine(0,1,0,1,0,FALSE,FALSE);
    grTexDownloadMipMap(0,4096,3,&map);
    map.small = LOD_8;
    grTexSource(0,4096,3,&map);
    for (unsigned i = 0; i < 4; ++i)
        draw(40+i,0,0,1,i&1 ? 192 : 32,i&2 ? 192 : 32,FALSE);
    grTexDownloadMipMapLevelPartial(0,4096,LOD_8,LOD_8,SQUARE,ARGB_CMP_DXT1,3,&yellow,6,6);
    draw(44,0,0,1,192,192,FALSE);
    map.small = map.large = LOD_1;
    grTexSource(0,4096+64,3,&map);
    tile(45,0);
    // Two 64-bit input blocks occupy separate 128-bit slots on the TMU.
    map = (Texture2){LOD_8,LOD_8,-1,ARGB_CMP_DXT1,chain};
    if (grTexTextureMemRequired(3,&map) != 32) return FALSE;
    grTexDownloadMipMap(0,4096,3,&map);
    grTexSource(0,4096,3,&map);
    draw(46,0,0,1,32,32,FALSE);
    draw(47,0,0,1,32,224,FALSE);

    // Test adjacent alpha codes on either side of 127. In DXT4/5
    // the two endpoint orders select different interpolation tables.
    static const DWORD alpha[][4] = {
        {0xf0,0,0xf800,0}, {0x78,0,0x07e0,0},
        {0x003a00ff,0,0x001f,0}, {0x003eff00,0,0xffe0,0}
    };
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    for (unsigned i = 0; i < 4; ++i) {
        map = (Texture2){2,2,SQUARE,ARGB_CMP_DXT2+i,alpha[i]};
        if (grTexTextureMemRequired(3,&map) != 16) return FALSE;
        grTexDownloadMipMap(0,4096,3,&map);
        grTexSource(0,4096,3,&map);
        draw(48+2*i,0,0,1,16,16,FALSE);
        draw(49+2*i,0,0,1,80,16,FALSE);
    }
    grGlideSetState(original);
    return TRUE;
}
