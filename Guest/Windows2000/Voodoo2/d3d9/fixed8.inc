// Each texture supplies a different bit of the final RGB value. All
// bits survive RGB565 packing. Reset must preserve the managed images.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DTexture9 *fixed_image[8];
static unsigned fixed_units;
static BOOL fixed_uv;

// Use the normal stage selectors. Omit the final set (two in the
// eight-stage case) from the stream, keeping the texture bound.
static unsigned fixed_stages(unsigned pass)
{
    if (!fixed_uv) return fixed_units - (pass == FIXED_SHORT);
    return pass == FIXED_SHORT ? 1 : pass == FIXED_FULL ? 2 : pass == FIXED_MODEL ? 3 : 8;
}

static unsigned fixed_bit(unsigned unit)
{
    return 32u << (8*(unit % 3) + unit/3);
}

static BOOL upload_fixed(void)
{
    for (unsigned i = 0; i < fixed_units; ++i) {
        D3DLOCKED_RECT r;
        TRY("Fixed image", IDirect3DDevice9_CreateTexture(dev, 2, 1, 1, 0, D3DFMT_A8R8G8B8,
                                                           D3DPOOL_MANAGED, &fixed_image[i], NULL));
        TRY("Fixed lock", IDirect3DTexture9_LockRect(fixed_image[i], 0, &r, NULL, 0));
        BOOL ok = r.pBits && r.Pitch >= 8;
        if (ok) {
            // For missing UVs the first texel must contribute a bit.
            ((DWORD *)r.pBits)[fixed_uv ? 1 : 0] = 0xff000000;
            ((DWORD *)r.pBits)[fixed_uv ? 0 : 1] = 0xff000000 | fixed_bit(i);
        }
        TRY("Fixed unlock", IDirect3DTexture9_UnlockRect(fixed_image[i], 0));
        if (!ok) return fail("Fixed pitch");
    }
    return TRUE;
}

static unsigned fixed_mask(unsigned band)
{
    static const unsigned masks[] = {0xff, 0x55, 0xaa, 0xc3};
    return masks[band];
}

static unsigned fixed_color(unsigned pass, unsigned x)
{
    // One band keeps all three images bound but uses only diffuse.
    if (fixed_uv && pass == FIXED_MODEL && x / (SIDE/4) == 1) return 0xffffff;
    unsigned mask = fixed_mask(x / (SIDE/4)), value = 0;
    unsigned stages = fixed_stages(pass);
    for (unsigned i = 0; i < stages; ++i) {
        BOOL first = !(mask & (1u << i));
        if (fixed_uv && (i + 1 == stages || i >= 6)) first = TRUE;
        if (first == fixed_uv) value |= fixed_bit(i);
    }
    return value;
}

static BOOL draw_fixed(unsigned pass)
{
    BOOL model = pass == FIXED_MODEL, temp = pass == FIXED_TEMP;
    BOOL project = model && !fixed_uv;
    unsigned n = fixed_stages(pass), sets = fixed_uv ? (n == 8 ? 6 : n - 1) : n;
    DWORD fvf = (model ? D3DFVF_XYZ : D3DFVF_XYZRHW) | D3DFVF_DIFFUSE | (sets << D3DFVF_TEXCOUNT_SHIFT);
    // Some SDKs expand CoordIndex*2 without parentheses.
    unsigned last = n - 1;
    if (project) fvf |= D3DFVF_TEXCOORDSIZE3(last);
    TRY("Fixed FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    for (unsigned i = 0; i < n; ++i) {
        TRY("Fixed bind", IDirect3DDevice9_SetTexture(dev, i, (IDirect3DBaseTexture9 *)fixed_image[i]));
        TRY("Fixed RGB", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_COLOROP,
                                                                i ? D3DTOP_ADD : D3DTOP_SELECTARG1));
        TRY("Fixed alpha", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
        TRY("Fixed alpha source", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_ALPHAARG1, D3DTA_TEXTURE));
    }
    if (project)
        TRY("Fixed projection", IDirect3DDevice9_SetTextureStageState(dev, n-1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                                                       D3DTTFF_COUNT3 | D3DTTFF_PROJECTED));
    if (temp) {
        TRY("Fixed save", IDirect3DDevice9_SetTextureStageState(dev, n-2, D3DTSS_RESULTARG, D3DTA_TEMP));
        TRY("Fixed load", IDirect3DDevice9_SetTextureStageState(dev, n-1, D3DTSS_COLORARG2, D3DTA_TEMP));
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (fixed_uv && model && (i == 1 || i == 2)) {
            // Leave the later stages enabled and all three textures
            // bound. COUNT3 on the disabled stage must not reach a 2D
            // sample. Resume without rebinding for the last two bands.
            DWORD op = i == 1 ? D3DTOP_DISABLE : D3DTOP_SELECTARG1;
            TRY("Stage zero RGB", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLOROP, op));
            TRY("Stage zero alpha", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP, op));
            TRY("Stage zero transform", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                                                             i == 1 ? D3DTTFF_COUNT3 : 0));
        }
        // Use one packed array so a six-stage host never needs FVF_TEX8.
        unsigned stride = (model ? 4 : 5) + 2*sets + project;
        float data[4*(5+2*8)];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + (SIDE/4)*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j >> 1) - .5f;
            float *v = data + j*stride;
            *v++ = model ? 2*x/width-1 : x;
            *v++ = model ? 1-2*y/height : y;
            *v++ = .5f;
            if (!model) *v++ = 1.f;
            DWORD diffuse = 0xffffffff;
            __builtin_memcpy(v++, &diffuse, sizeof diffuse);
            for (unsigned k = 0; k < sets; ++k) {
                float q = project && k+1 == n ? .5f : 1.f;
                *v++ = (fixed_mask(i) & (1u << k) ? .75f : .25f) * q;
                *v++ = .25f * q;
                if (q != 1.f) *v++ = q;
            }
        }
        TRY("Fixed strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, data, 4*stride));
    }
    if (project)
        TRY("Reset projection", IDirect3DDevice9_SetTextureStageState(dev, n-1, D3DTSS_TEXTURETRANSFORMFLAGS, 0));
    if (temp) {
        TRY("Reset result", IDirect3DDevice9_SetTextureStageState(dev, n-2, D3DTSS_RESULTARG, D3DTA_CURRENT));
        TRY("Reset source", IDirect3DDevice9_SetTextureStageState(dev, n-1, D3DTSS_COLORARG2, D3DTA_CURRENT));
    }
    for (unsigned i = n; i--;) {
        TRY("Fixed detach", IDirect3DDevice9_SetTexture(dev, i, NULL));
        TRY("Reset RGB", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_COLOROP,
                                                              i ? D3DTOP_DISABLE : D3DTOP_MODULATE));
        TRY("Reset alpha", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_ALPHAOP,
                                                                i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1));
    }
    return TRUE;
}
