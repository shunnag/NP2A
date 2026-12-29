// Exercise the Direct3D 9 palette API, including changes between draws
// of one bound texture. The right strip replicates alpha into RGB.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *p8_reader[2];
static const DWORD p8_colors[3][2] = {
    {0x20d03050, 0x8010a060}, {0xa080d020, 0x60f04080}, {0xe0603020, 0x20a090e0}
};

static BOOL p8_upload_palette(unsigned slot, unsigned pair)
{
    PALETTEENTRY entries[256];
    for (unsigned i = 0; i < 256; ++i) {
        DWORD c = i == 1 || i == 255 ? p8_colors[pair][i == 255] : 0xff00ff00;
        entries[i] = (PALETTEENTRY){(BYTE)(c >> 16), (BYTE)(c >> 8), (BYTE)c, (BYTE)(c >> 24)};
    }
    TRY("P8 entries", IDirect3DDevice9_SetPaletteEntries(dev, slot, entries));
    return TRUE;
}

static BOOL p8_upload(unsigned bytes, unsigned level, BOOL reverse, DWORD flags)
{
    unsigned w = level == 0 ? 4 : level == 1 ? 2 : 1, h = level ? 1 : 2;
    D3DLOCKED_RECT rect;
    TRY("P8 lock", IDirect3DTexture9_LockRect(dynamic, level, &rect, NULL, flags));
    BOOL valid = rect.pBits && rect.Pitch >= (int)(w*bytes) && rect.Pitch < 0x40000000;
    if (valid) for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        BYTE *dst = (BYTE *)rect.pBits + rect.Pitch * y + x * bytes;
        BOOL right = (x >= w/2) != reverse;
        dst[0] = y + 1 < h || level == 2 ? 128 : right ? 255 : 1;
        if (bytes == 2) dst[1] = right ? 0x50 : 0x10;
    }
    TRY("P8 unlock", IDirect3DTexture9_UnlockRect(dynamic, level));
    return valid || fail("P8 texture pitch");
}

static unsigned p8_color(unsigned x, unsigned y)
{
    unsigned row = (y / 8) % 8;
    BOOL right = ((x % 64) >= 32) != (row == 4 || row == 5);
    unsigned pair = row == 0 || row == 5 ? 0 : row == 1 ? 1 : 2;
    BOOL linear = row == 3 || row == 7;
    DWORD c = linear ? 0x80806080 : p8_colors[pair][right];
    if (x < 64) return c & 0xffffff;
    unsigned a = y < 64 ? c >> 24 : linear ? 0x30 : right ? 0x50 : 0x10;
    return a * 0x010101;
}

static BOOL p8_shader(unsigned alpha)
{
    if (!p8_reader[alpha]) {
        const DWORD code[] = {
            D3DPS_VERSION(2,0),
            0x0200001f, 0x80000000, 0xb00f0000, // dcl t0
            0x0200001f, 0x90000000, 0xa00f0800, // dcl_2d s0
            0x03000042, 0x800f0000, 0xb0e40000, 0xa0e40800, // texld r0, t0, s0
            0x02000001, 0x800f0001, alpha ? 0x80ff0000 : 0x80e40000,
            0x02000001, 0x800f0800, 0x80e40001, D3DPS_END()
        };
        TRY("P8 shader", IDirect3DDevice9_CreatePixelShader(dev, code, &p8_reader[alpha]));
    }
    TRY("P8 shader bind", IDirect3DDevice9_SetPixelShader(dev, p8_reader[alpha]));
    return TRUE;
}

static BOOL draw_p8(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT format = i ? D3DFMT_A8P8 : D3DFMT_P8;
        if (!p8_upload_palette(0, 0) || !p8_upload_palette(1, 1)) return FALSE;
        for (unsigned row = 0; row < 8; ++row) {
            BOOL local = row >= 5, linear = row == 3 || row == 7;
            if (row == 0 || row == 5) {
                TRY("P8 texture", IDirect3DDevice9_CreateTexture(dev, 4, 2, local ? 1 : 0,
                    local ? D3DUSAGE_DYNAMIC : 0, format, local ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED, &dynamic, NULL));
                if (!p8_upload(i+1, 0, local, local ? D3DLOCK_DISCARD : 0)) return FALSE;
                if (!local && (!p8_upload(i+1, 1, TRUE, 0) || !p8_upload(i+1, 2, FALSE, 0))) return FALSE;
                TRY("P8 texture bind", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
            }
            if (row == 6 && !p8_upload(i+1, 0, FALSE, D3DLOCK_DISCARD)) return FALSE;
            if (row == 2 && !p8_upload_palette(1, 2)) return FALSE;
            if (row == 0 || row == 1 || row == 5 || row == 6)
                TRY("P8 select", IDirect3DDevice9_SetCurrentTexturePalette(dev, row == 1 || row == 6));
            DWORD filter = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
            TRY("P8 min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, filter));
            TRY("P8 mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, filter));
            TRY("P8 mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, row == 4 ? D3DTEXF_POINT : D3DTEXF_NONE));
            TRY("P8 level", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, row == 4));
            for (unsigned a = 0; a < 2; ++a) {
                if (local) {
                    if (!p8_shader(a)) return FALSE;
                } else TRY("P8 alpha", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                       D3DTA_TEXTURE | (a ? D3DTA_ALPHAREPLICATE : 0)));
                Screen v[4];
                for (unsigned j = 0; j < 4; ++j) {
                    float x = (width-SIDE)/2.f + 64*(a + (j&1)) - .5f;
                    float y = (height-SIDE)/2.f + 64*i + 8*(row + (j >> 1)) - .5f;
                    v[j] = (Screen){x,y,.5f,1,0xffffffff,linear ? .5f : (float)(j&1),.75f};
                }
                TRY("P8 draw", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
            }
            if (row == 4 || row == 7) {
                TRY("P8 unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
                release_dynamic();
            }
        }
        TRY("P8 shader reset", IDirect3DDevice9_SetPixelShader(dev, NULL));
    }
    TRY("P8 point min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    TRY("P8 point mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    TRY("P8 color reset", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    return TRUE;
}
