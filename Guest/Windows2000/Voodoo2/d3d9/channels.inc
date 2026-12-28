// Distinguish channel order, undefined components and pitched rows on
// the real runtime. The right half of each strip displays replicated A.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct {
    D3DFORMAT format;
    unsigned bytes;
    DWORD texel, argb, zero, ones;
    const char *name;
} TextureCase;
static const TextureCase channel_cases[] = {
    {D3DFMT_L8,       1, 0xd7,       0xffd7d7d7, 0xff000000, ~0u, "L8"},
    {D3DFMT_A8,       1, 0x93,       0x93000000, 0, 0xff000000, "A8"},
    {D3DFMT_A4L4,     1, 0xb3,       0xbb333333, 0, ~0u, "A4L4"},
    {D3DFMT_R3G3B2,   1, 0xae,       0xffb66daa, 0xff000000, ~0u, "R3G3B2"},
    {D3DFMT_A8L8,     2, 0x397a,     0x397a7a7a, 0, ~0u, "A8L8"},
    {D3DFMT_A8R3G3B2, 2, 0x714d,     0x71496d55, 0, ~0u, "A8R3G3B2"},
    {D3DFMT_X4R4G4B4, 2, 0x46ab,     0xff66aabb, 0xff000000, ~0u, "X4R4G4B4"},
    {D3DFMT_L16,      2, 0x8040,     0xff808080, 0xff000000, ~0u, "L16"},
    {D3DFMT_A8B8G8R8, 4, 0x759e5b3c, 0x753c5b9e, 0, ~0u, "A8B8G8R8"},
    {D3DFMT_X8B8G8R8, 4, 0x18456ab7, 0xffb76a45, 0xff000000, ~0u, "X8B8G8R8"}
};
enum { CHANNEL_CASES = sizeof channel_cases / sizeof *channel_cases };

static unsigned channel_color(unsigned x, unsigned y)
{
    unsigned i = y / 13, column = ((x % 64) * 2 + 1) * 3 / 128;
    DWORD argb = column == 0 ? channel_cases[i].zero :
                 column == 1 ? channel_cases[i].argb : channel_cases[i].ones;
    return x < 64 ? argb & 0xffffff : (argb >> 24) * 0x010101;
}

static BOOL draw_channels(void)
{
    for (unsigned i = 0; i < CHANNEL_CASES; ++i) {
        const char *name = channel_cases[i].name;
        unsigned n = channel_cases[i].bytes;
        TRY(name, IDirect3DDevice9_CreateTexture(dev, 3, 2, 1, 0, channel_cases[i].format,
                                                 D3DPOOL_MANAGED, &dynamic, NULL));
        D3DLOCKED_RECT r;
        TRY("Lock channel texture", IDirect3DTexture9_LockRect(dynamic, 0, &r, NULL, 0));
        BOOL ok = r.pBits && r.Pitch >= 3*(int)n && r.Pitch < 0x40000000;
        if (ok) for (unsigned j = 0; j < n; ++j) {
            BYTE *p = (BYTE *)r.pBits + j;
            p[0] = p[n] = p[2*n] = 0x5a;
            p[r.Pitch] = 0;
            p[r.Pitch+n] = (BYTE)(channel_cases[i].texel >> (8*j));
            p[r.Pitch+2*n] = 255;
        }
        TRY("Unlock channel texture", IDirect3DTexture9_UnlockRect(dynamic, 0));
        if (!ok) return fail("Channel pitch");
        TRY(name, IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
        for (unsigned alpha = 0; alpha < 2; ++alpha) {
            TRY("Channel selection", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                 D3DTA_TEXTURE | (alpha ? D3DTA_ALPHAREPLICATE : 0)));
            Screen v[4];
            for (unsigned j = 0; j < 4; ++j) {
                unsigned row = 13*(i + (j >> 1));
                float x = (width-SIDE)/2.f + 64*(alpha + (j&1)) - .5f;
                float y = (height-SIDE)/2.f + (row > SIDE ? SIDE : row) - .5f;
                v[j] = (Screen){x, y, .5f, 1, 0xffffffff, (float)(j & 1), .75f};
            }
            TRY(name, IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
        }
        TRY("Unbind channel texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
        release_dynamic();
    }
    TRY("Restore colour", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    return TRUE;
}
