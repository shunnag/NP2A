// Direct3D 9 HAL test. The clear and both draws have different clips.
// The depth outside the clear must still reject both draws.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexBuffer9 *vb;
static IDirect3DIndexBuffer9 *ib;
static IDirect3DTexture9 *dynamic;
static IDirect3DStateBlock9 *clip;

static void release_dynamic(void)
{
    if (clip) IDirect3DStateBlock9_Release(clip);
    if (dynamic) IDirect3DTexture9_Release(dynamic);
    if (ib) IDirect3DIndexBuffer9_Release(ib);
    if (vb) IDirect3DVertexBuffer9_Release(vb);
    clip = NULL;
    dynamic = NULL;
    ib = NULL;
    vb = NULL;
}

static unsigned dynamic_color(unsigned x, unsigned y)
{
    if (x < 13 || x >= 115 || y < 11 || y >= 117) return 0x203040;
    if (x >= 54 && y >= 40 && y < 93) return 0x0000ff;
    if (x < 108 && y >= 19 && y < 110) return 0x00ff00;
    return 0xff0000;
}

static BOOL dynamic_texels(BOOL partial)
{
    RECT part = {2, 2, 4, 4};
    D3DLOCKED_RECT r;
    TRY("Lock dynamic", IDirect3DTexture9_LockRect(dynamic, 0, &r, partial ? &part : NULL,
                                                   partial ? 0 : D3DLOCK_DISCARD));
    int side = partial ? 2 : 4;
    BOOL ok = r.pBits && r.Pitch >= side * 4 && r.Pitch < 0x10000 && !(r.Pitch & 3);
    if (ok) for (int y = 0; y < side; ++y) {
        DWORD *row = (DWORD *)r.pBits + (r.Pitch / 4) * y;
        for (int x = 0; x < side; ++x) row[x] = partial ? 0xff0000ff : 0xffffffff;
    }
    TRY("Unlock dynamic", IDirect3DTexture9_UnlockRect(dynamic, 0));
    return ok || fail("Dynamic pitch");
}

static BOOL dynamic_quad(unsigned pass)
{
    static const WORD pattern[6] = {0, 1, 2, 2, 1, 3};
    DWORD flags = pass ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD;
    void *data;
    TRY("Lock vertices", IDirect3DVertexBuffer9_Lock(vb, (1 + 4 * pass) * sizeof(Screen),
                                                     4 * sizeof(Screen), &data, flags));
    Screen *quad = data;
    float uv = pass ? .875f : .125f;
    for (int i = 0; i < 4; ++i) {
        float x = (width - SIDE) / 2.f - .5f + (i & 1) * SIDE;
        float y = (height - SIDE) / 2.f - .5f + (i >> 1) * SIDE;
        quad[i] = (Screen){x, y, pass ? .375f : .5f, 1, pass ? 0xffffffff : 0xff00ff00, uv, uv};
    }
    TRY("Unlock vertices", IDirect3DVertexBuffer9_Unlock(vb));
    TRY("Lock indices", IDirect3DIndexBuffer9_Lock(ib, 6 * pass * sizeof(WORD), 6 * sizeof(WORD), &data, flags));
    WORD *idx = data;
    for (int i = 0; i < 6; ++i) idx[i] = pattern[i] + (pass ? 0 : 5);
    TRY("Unlock indices", IDirect3DIndexBuffer9_Unlock(ib));
    TRY("Stream offset", IDirect3DDevice9_SetStreamSource(dev, 0, vb, sizeof(Screen), sizeof(Screen)));
    TRY("Set indices", IDirect3DDevice9_SetIndices(dev, ib));
    TRY("Dynamic draw", IDirect3DDevice9_DrawIndexedPrimitive(dev, D3DPT_TRIANGLELIST, pass ? 4 : -5,
                                                              pass ? 0 : 5, 4, 6 * pass, 2));
    return TRUE;
}

static BOOL draw_dynamic(void)
{
    LONG x = (width - SIDE) / 2, y = (height - SIDE) / 2;
    RECT red = {x+13, y+11, x+115, y+117};
    RECT green = {x+8, y+19, x+108, y+110};
    RECT blue = {x+54, y+40, x+126, y+93};
    DWORD flags = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
    TRY("Create dynamic vertices", IDirect3DDevice9_CreateVertexBuffer(dev, 9 * sizeof(Screen), flags,
        D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, D3DPOOL_DEFAULT, &vb, NULL));
    TRY("Create dynamic indices", IDirect3DDevice9_CreateIndexBuffer(dev, 12 * sizeof(WORD), flags,
        D3DFMT_INDEX16, D3DPOOL_DEFAULT, &ib, NULL));
    TRY("Dynamic texture", IDirect3DDevice9_CreateTexture(dev, 4, 4, 1, D3DUSAGE_DYNAMIC,
        D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dynamic, NULL));
    if (!dynamic_texels(FALSE) || !dynamic_texels(TRUE)) return FALSE;
    TRY("Bind dynamic", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
    TRY("Record clip", IDirect3DDevice9_BeginStateBlock(dev));
    TRY("Green rectangle", IDirect3DDevice9_SetScissorRect(dev, &green));
    TRY("End clip", IDirect3DDevice9_EndStateBlock(dev, &clip));
    TRY("Enable clip", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, TRUE));
    TRY("Red rectangle", IDirect3DDevice9_SetScissorRect(dev, &red));
    TRY("Scissored clear", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xffff0000, 1, 0));
    TRY("Apply clip", IDirect3DStateBlock9_Apply(clip));
    if (!dynamic_quad(0)) return FALSE;
    TRY("Blue rectangle", IDirect3DDevice9_SetScissorRect(dev, &blue));
    if (!dynamic_quad(1)) return FALSE;
    TRY("Disable clip", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, FALSE));
    TRY("Detach indices", IDirect3DDevice9_SetIndices(dev, NULL));
    TRY("Detach vertices", IDirect3DDevice9_SetStreamSource(dev, 0, NULL, 0, 0));
    TRY("Detach dynamic", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
