// Count samples without adding a present or changing the reference image.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DQuery9 *visibility[4];

static void release_visibility(void)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (visibility[i]) IDirect3DQuery9_Release(visibility[i]);
        visibility[i] = NULL;
    }
}

static BOOL create_visibility(void)
{
    TRY("Occlusion support", IDirect3DDevice9_CreateQuery(dev, D3DQUERYTYPE_OCCLUSION, NULL));
    for (unsigned i = 0; i < 4; ++i) {
        TRY("Create occlusion", IDirect3DDevice9_CreateQuery(dev, D3DQUERYTYPE_OCCLUSION, &visibility[i]));
        if (IDirect3DQuery9_GetType(visibility[i]) != D3DQUERYTYPE_OCCLUSION ||
            IDirect3DQuery9_GetDataSize(visibility[i]) != sizeof(DWORD)) return fail("Occlusion metadata");
    }
    return TRUE;
}

static BOOL visible_count(unsigned slot, DWORD pixels)
{
    DWORD value = 0xcdcdcdcd;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        TRY("Occlusion read", IDirect3DQuery9_GetData(visibility[slot], &value, sizeof value,
                                                     attempt ? D3DGETDATA_FLUSH : 0));
        if (hr == S_OK) {
            if (value == pixels) return TRUE;
            expected = pixels;
            actual = value;
            bad_x = slot;
            return fail("Occlusion count");
        }
        if (hr != S_FALSE) break;
        Sleep(1);
    }
    return fail("Occlusion timeout");
}

static BOOL draw_visibility(unsigned pass)
{
    // The near quad covers 128x128 samples. Its second, farther copy
    // should contribute zero, including along the shared diagonal.
    TRY("Begin outer", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_BEGIN));
    for (unsigned i = 0; i < 2; ++i) {
        TRY("Begin quad", IDirect3DQuery9_Issue(visibility[1+i], D3DISSUE_BEGIN));
        if (!draw(pass, i != 0)) return FALSE;
        TRY("End quad", IDirect3DQuery9_Issue(visibility[1+i], D3DISSUE_END));
    }
    if (pass == SCREEN) {
        // No colour or depth writes. A 31x17 scissor limits the count.
        RECT rect = {width/2-15, height/2-8, width/2+16, height/2+9};
        TRY("Occlusion rectangle", IDirect3DDevice9_SetScissorRect(dev, &rect));
#define OCC_STATE(state, value) TRY(#state, IDirect3DDevice9_SetRenderState(dev, D3DRS_##state, value))
        OCC_STATE(SCISSORTESTENABLE, TRUE);
        OCC_STATE(COLORWRITEENABLE, 0);
        OCC_STATE(ZWRITEENABLE, FALSE);
        OCC_STATE(ZFUNC, D3DCMP_ALWAYS);
        TRY("Begin masked", IDirect3DQuery9_Issue(visibility[3], D3DISSUE_BEGIN));
        if (!draw(pass, TRUE)) return FALSE;
        OCC_STATE(ALPHAFUNC, D3DCMP_NEVER);
        OCC_STATE(ALPHATESTENABLE, TRUE);
        if (!draw(pass, TRUE)) return FALSE;
        OCC_STATE(ALPHATESTENABLE, FALSE);
        OCC_STATE(ALPHAFUNC, D3DCMP_ALWAYS);
        OCC_STATE(STENCILFUNC, D3DCMP_NEVER);
        OCC_STATE(STENCILENABLE, TRUE);
        if (!draw(pass, TRUE)) return FALSE;
        TRY("End masked", IDirect3DQuery9_Issue(visibility[3], D3DISSUE_END));
        OCC_STATE(STENCILENABLE, FALSE);
        OCC_STATE(STENCILFUNC, D3DCMP_ALWAYS);
        OCC_STATE(ZFUNC, D3DCMP_LESS);
        OCC_STATE(ZWRITEENABLE, TRUE);
        OCC_STATE(COLORWRITEENABLE, 15);
        OCC_STATE(SCISSORTESTENABLE, FALSE);
#undef OCC_STATE
    }
    TRY("End outer", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_END));
    return visible_count(0, SIDE*SIDE + (pass == SCREEN ? 31*17 : 0)) &&
           visible_count(1, SIDE*SIDE) && visible_count(2, 0) &&
           (pass != SCREEN || visible_count(3, 31*17));
}
