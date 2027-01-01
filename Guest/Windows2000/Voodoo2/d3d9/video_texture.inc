// Packed 4:2:2 sampling. Each row is drawn once through fixed-function
// stages and once through a ps_2_0 texture read.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned video_texel(unsigned x, unsigned y)
{
    unsigned row = (y / 8) & 7;
    unsigned column = (x & 63) / 8;
    switch (row) {
    case 0: return yuv_rgb(column,0);
    case 1: return 0xff2525; // halfway between red and light red
    case 2: return yuv_rgb(4 + column/2,0);
    case 3: return yuv_rgb(2 + column/4,0);
    case 4: return yuv_rgb(4,0);
    case 5: return yuv_rgb(6 - 2*(column/2) + (column & 1),0);
    case 6: return yuv_rgb((column < 2 || (column >= 4 && column < 6) ? 6 : 0) + (column & 1),0);
    default: return 0x4040ff; // three quarters blue and one quarter white
    }
}

static BOOL video_upload(unsigned lane, unsigned level, BOOL local, BOOL partial)
{
    D3DLOCKED_RECT lock;
    RECT crop = {2,1,6,2};
    TRY("Video lock", IDirect3DTexture9_LockRect(dynamic, level, &lock,
        partial ? &crop : NULL, local && !partial ? D3DLOCK_DISCARD : 0));
    unsigned pairs = partial ? 2 : level == 0 ? 4 : level == 1 ? 2 : 1;
    BOOL valid = lock.pBits && lock.Pitch >= (int)(4*pairs);
    if (valid) for (unsigned y = 0; y < (level || partial ? 1u : 2u); ++y) {
        for (unsigned x = 0; x < pairs; ++x) {
            unsigned index = partial ? x*3 : local ? 3-x : level == 1 ? 2+x :
                             level == 2 ? 1 : level == 3 ? 2 : x;
            write_pair((BYTE *)lock.pBits + y*lock.Pitch + 4*x, index, lane);
        }
    }
    TRY("Video unlock", IDirect3DTexture9_UnlockRect(dynamic, level));
    if (!valid) return fail("Video texture pitch");
    return TRUE;
}

static BOOL draw_video(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT fmt = i ? D3DFMT_UYVY : D3DFMT_YUY2;
        for (unsigned row = 0; row < 8; ++row) {
            BOOL local = row >= 5;
            if (row == 0 || row == 5) {
                TRY("Video texture", IDirect3DDevice9_CreateTexture(dev, 8, 2, local ? 1 : 0,
                    local ? D3DUSAGE_DYNAMIC : 0, fmt, local ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED, &dynamic, NULL));
                if (IDirect3DTexture9_GetLevelCount(dynamic) != (local ? 1u : 4u)) return fail("Video mip count");
                for (unsigned j = 0; j < (local ? 1u : 4u); ++j)
                    if (!video_upload(i,j,local,FALSE)) return FALSE;
                TRY("Video bind", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
            }
            if (row == 6 && !video_upload(i,0,TRUE,TRUE)) return FALSE;
            DWORD level = row >= 2 && row <= 4 ? row-1 : 0;
            DWORD filter = row == 1 || row == 7 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
            TRY("Video min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, filter));
            TRY("Video mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, filter));
            TRY("Video mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, level ? D3DTEXF_POINT : D3DTEXF_NONE));
            TRY("Video level", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, level));
            for (unsigned shader = 0; shader < 2; ++shader) {
                if (shader) {
                    if (!p8_shader(0)) return FALSE;
                } else TRY("Video fixed", IDirect3DDevice9_SetPixelShader(dev, NULL));
                Screen v[4];
                for (unsigned j = 0; j < 4; ++j) {
                    float x = (width-SIDE)/2.f + 64*(shader + (j&1)) - .5f;
                    float y = (height-SIDE)/2.f + 64*i + 8*(row + (j >> 1)) - .5f;
                    float u = row == 1 ? .375f : row == 7 ? 4.25f/8.f : (float)(j&1);
                    v[j] = (Screen){x,y,.5f,1,0xffffffff,u,.75f};
                }
                TRY("Video draw", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
            }
            if (row == 4 || row == 7) {
                TRY("Video unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
                release_dynamic();
            }
        }
    }
    TRY("Video shader reset", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Video min reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    TRY("Video mag reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    return TRUE;
}
