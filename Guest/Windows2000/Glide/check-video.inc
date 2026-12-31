/* Packed video inputs through Glide 3. Compare luma lanes, both
 * chroma orders, a single-row update, the 1x1 tail and AYUV alpha.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL video_tiles(void)
{
    BYTE original[sizeof saved];
    grGlideGetState(original);
    static const BYTE levels[][12] = {
        {16,128,235,128, 81,90,81,240, 145,54,145,34},
        {128,16,128,235, 90,81,240,81, 54,145,34,145}
    };
    static const BYTE blue[][4] = {{41,240,41,110},{240,41,110,41}};
    grTexFilterMode(0,0,0);
    grColorCombine(3,8,0,1,FALSE);
    grAlphaCombine(3,8,0,1,FALSE);
    grTexCombine(0,1,0,1,0,FALSE,FALSE);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned slot = 40 + 6*i;
        int format = i ? UYVY_422 : YUYV_422;
        Texture2 map = {LOD_1,LOD_2,SQUARE,format,levels[i]};
        if (grTexTextureMemRequired(3,&map) != 16 ||
            grTexTextureMemRequired(1,&map) != 8 || grTexTextureMemRequired(2,&map) != 8) return FALSE;
        grTexDownloadMipMap(0,4096,3,&map);
        map.small = LOD_2;
        grTexSource(0,4096,3,&map);
        tile(slot,0);
        draw(slot+1,0,0,1,192,64,FALSE);
        draw(slot+2,0,0,1,64,192,FALSE);
        grTexDownloadMipMapLevelPartial(0,4096,LOD_2,LOD_2,SQUARE,format,3,blue[i],1,1);
        draw(slot+3,0,0,1,192,192,FALSE);
        draw(slot+4,0,0,1,192,64,FALSE);
        map.small = map.large = LOD_1;
        grTexSource(0,4104,3,&map);
        tile(slot+5,0);
    }
    static const DWORD ayuv[] = {0x7f515af0,0x80913622,0xff29f06e,0x00eb8080};
    Texture2 map = {LOD_2,LOD_2,SQUARE,AYUV_444,ayuv};
    if (grTexTextureMemRequired(3,&map) != 16) return FALSE;
    grTexDownloadMipMap(0,4096,3,&map);
    grTexSource(0,4096,3,&map);
    grAlphaTestFunction(4);
    grAlphaTestReferenceValue(127);
    for (unsigned i = 0; i < 4; ++i)
        draw(52+i,0,0,1,i&1 ? 192 : 64,i&2 ? 192 : 64,FALSE);
    grGlideSetState(original);
    return TRUE;
}
