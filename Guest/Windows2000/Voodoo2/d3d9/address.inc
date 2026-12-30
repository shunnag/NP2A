// The original 2x2 managed texture is red/green over blue/white.
// Exercise independent axes, border taps and alpha after each Reset.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static const struct {
    DWORD u, v;
    float s, t;
    DWORD border, rgb;
} bands9[] = {
    {D3DTADDRESS_MIRROR,     D3DTADDRESS_WRAP,        1.25f,  .25f, 0,          0x00ff00},
    {D3DTADDRESS_MIRROR,     D3DTADDRESS_MIRROR,      -.25f, -.75f, 0,          0x0000ff},
    {D3DTADDRESS_MIRRORONCE, D3DTADDRESS_MIRROR,      2.25f, 2.25f, 0,          0x00ff00},
    {D3DTADDRESS_MIRROR,     D3DTADDRESS_MIRRORONCE, -2.25f, -.25f, 0,          0xff0000},
    {D3DTADDRESS_WRAP,       D3DTADDRESS_BORDER,       .25f, -.25f, 0x81405f20, 0x405f20},
    {D3DTADDRESS_BORDER,     D3DTADDRESS_MIRRORONCE,  1.f,   -.25f, 0x81405f20, 0x20af10},
    {D3DTADDRESS_BORDER,     D3DTADDRESS_BORDER,       0.f,   0.f,  0x813f6020, 0x6f4818},
    {D3DTADDRESS_BORDER,     D3DTADDRESS_BORDER,       0.f,   .75f, 0x813f6020, 0xc0c0c0}
};

static BOOL draw_address(void)
{
#define SAMPLER(name, value) TRY(#name, IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_##name, value))
    TRY("Address image", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
    for (unsigned i = 0; i < sizeof bands9 / sizeof bands9[0]; ++i) {
        SAMPLER(ADDRESSU, bands9[i].u);
        SAMPLER(ADDRESSV, bands9[i].v);
        SAMPLER(BORDERCOLOR, bands9[i].border);
        if (i == 5) {
            SAMPLER(MINFILTER, D3DTEXF_LINEAR);
            SAMPLER(MAGFILTER, D3DTEXF_LINEAR);
        }
        if (i == 7) TRY("Replicate alpha", IDirect3DDevice9_SetTextureStageState(dev, 0,
                        D3DTSS_COLORARG1, D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE));
        Screen v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + 16*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j >> 1) - .5f;
            v[j] = (Screen){x, y, .5f, 1, 0xffffffff, bands9[i].s, bands9[i].t};
        }
        TRY("Address strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
    }
    TRY("Texture colour", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    TRY("Detach image", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    SAMPLER(ADDRESSU, D3DTADDRESS_WRAP);
    SAMPLER(ADDRESSV, D3DTADDRESS_WRAP);
    SAMPLER(BORDERCOLOR, 0);
    SAMPLER(MINFILTER, D3DTEXF_POINT);
    SAMPLER(MAGFILTER, D3DTEXF_POINT);
#undef SAMPLER
    return TRUE;
}
