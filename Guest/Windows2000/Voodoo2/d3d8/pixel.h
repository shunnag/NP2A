// Compare programmed, fixed and dependent reads using known colors.
// Each test runs through the public Direct3D 8 interfaces without D3DX.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL pixel_program, cube_test, quad_test, dependent, view_reflection, unused_c7;
static DWORD ps_handle;
static IDirect3DCubeTexture8 *cube;

static BOOL create_cube(void)
{
    unsigned edge = cube_aniso ? 256 : 16, levels = cube_aniso ? 3 : 1;
    TRY("CreateCubeTexture", IDirect3DDevice8_CreateCubeTexture(dev, edge, levels, 0, D3DFMT_R5G6B5,
                                                               D3DPOOL_MANAGED, &cube));
    if (IDirect3DCubeTexture8_GetLevelCount(cube) != levels) {
        operation = "Cube levels";
        hr = E_FAIL;
        return FALSE;
    }
    for (unsigned j = 0; j < IMAGES; ++j) {
        D3DLOCKED_RECT r;
        for (unsigned k = 0; k < levels; ++k) {
            unsigned size = edge >> k;
            TRY("Lock cube face", IDirect3DCubeTexture8_LockRect(cube, (D3DCUBEMAP_FACES)j, k, &r, NULL, 0));
            BOOL valid = r.pBits && r.Pitch >= (int)size*2 && r.Pitch <= 0x7fffff && !(r.Pitch & 1);
            if (valid) for (unsigned y = 0; y < size; ++y) {
                WORD *row = (WORD *)((BYTE *)r.pBits + r.Pitch * y);
                for (unsigned x = 0; x < size; ++x) row[x] = (WORD)colors[(j + 2*k) % IMAGES];
            }
            TRY("Unlock cube face", IDirect3DCubeTexture8_UnlockRect(cube, (D3DCUBEMAP_FACES)j, k));
            if (!valid) {
                operation = "Cube pitch";
                hr = E_FAIL;
                return FALSE;
            }
        }
        if (dependent) {
            D3DFORMAT format = view_reflection ? D3DFMT_Q8W8V8U8 : D3DFMT_A8R8G8B8;
            TRY("Normal map", IDirect3DDevice8_CreateTexture(dev, 1, 1, 1, 0, format,
                                                              D3DPOOL_MANAGED, images + j));
            if (!check_levels(images[j], 1) || !lock_texture(images[j], 0, &r, 4, 1, 4)) return FALSE;
            if (view_reflection) {
                // The matrix maps (U,V,W) to (W,U,V). Use a non-unit
                // bisector of axes A and B, with B negated for A=Y.
                unsigned a = j / 2, size = 32 + a * 27;
                BYTE *v = r.pBits;
                v[0] = v[1] = v[2] = 0;
                v[3] = 95;
                v[(a + 2) % 3] = (BYTE)size;
                v[a] = (BYTE)(a == 1 ? 256 - size : size);
            } else {
                unsigned shift = 16 - 8 * (j / 2);
                *(DWORD *)r.pBits = (0xff808080u & ~(255u << shift)) | ((j & 1 ? 0u : 255u) << shift);
            }
            TRY("Unlock normal", IDirect3DTexture8_UnlockRect(images[j], 0));
        }
    }
    DWORD fvf = D3DFVF_XYZ | D3DFVF_NORMAL;
    if (view_reflection) fvf |= D3DFVF_TEX4 | D3DFVF_TEXCOORDSIZE4(1) |
                                D3DFVF_TEXCOORDSIZE4(2) | D3DFVF_TEXCOORDSIZE4(3);
    else if (dependent) fvf |= D3DFVF_TEX4 | D3DFVF_TEXCOORDSIZE3(1) |
                          D3DFVF_TEXCOORDSIZE3(2) | D3DFVF_TEXCOORDSIZE3(3);
    else fvf |= D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0);
    TRY("Cube FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
    TRY("Bind cube", IDirect3DDevice8_SetTexture(dev, dependent ? 3 : 0, (IDirect3DBaseTexture8 *)cube));
    return TRUE;
}

static BOOL setup_pixel(IDirect3D8 *api)
{
    D3DCAPS8 caps;
    TRY("Pixel caps", IDirect3D8_GetDeviceCaps(api, 0, D3DDEVTYPE_HAL, &caps));
    if ((pixel_program && caps.PixelShaderVersion < D3DPS_VERSION(1,1)) ||
        (cube_test && !(caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP)) ||
        ((quad_test || dependent) && caps.MaxSimultaneousTextures < 4)) {
        operation = "Texture or PS 1.1 caps";
        hr = D3DERR_NOTAVAILABLE;
        return FALSE;
    }
    if (cube_test && !create_cube()) return FALSE;
    if (quad_test) for (unsigned i = 1; i < 4; ++i) {
        TRY("UV index", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_TEXCOORDINDEX, 0));
        TRY("Stage mip", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_MIPFILTER, D3DTEXF_POINT));
        if (!pixel_program) {
            TRY("Stage op", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_COLOROP,
                                                               i == 2 ? D3DTOP_ADD : D3DTOP_MODULATE));
            TRY("Stage alpha", IDirect3DDevice8_SetTextureStageState(dev, i, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2));
        }
    }
    if (!pixel_program) return TRUE;
    static const DWORD single[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEX, 0xb00f0000,
        D3DSIO_MUL, 0x800f0000, 0xb0e40000, 0x90e40000,   // texture * vertex color
        D3DSIO_MUL, 0x800f0000, 0x80e40000, 0xa0e40000,   // * changing pixel constant
        D3DPS_END()
    };
    static const DWORD four[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEX, 0xb00f0000, D3DSIO_TEX, 0xb00f0001,
        D3DSIO_TEX, 0xb00f0002, D3DSIO_TEX, 0xb00f0003,
        // ps_1_1 permits only two distinct texture inputs per ALU instruction.
        D3DSIO_MUL, 0x800f0000, 0xb0e40000, 0xb0e40001,
        D3DSIO_ADD, 0x801f0000, 0x80e40000, 0xb0e40002,
        D3DSIO_MUL, 0x800f0000, 0x80e40000, 0xb0e40003,
        D3DSIO_MUL, 0x800f0000, 0x80e40000, 0x90e40000,
        D3DPS_END()
    };
    static const DWORD reflect[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb4e40000,
        D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb4e40000,
        D3DSIO_TEXM3x3TEX, 0xb00f0003, 0xb4e40000,
        D3DSIO_MUL, 0x800f0000, 0xb0e40003, 0x90e40000,
        D3DPS_END()
    };
    static const DWORD vspec[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEX, 0xb00f0000,
        D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb0e40000,
        D3DSIO_TEXM3x3VSPEC, 0xb00f0003, 0xb0e40000,
        D3DSIO_MUL, 0x800f0000, 0xb0e40003, 0x90e40000,
        D3DPS_END()
    };
    const DWORD *code = view_reflection ? vspec : dependent ? reflect : quad_test ? four : single;
    TRY("CreatePixelShader", IDirect3DDevice8_CreatePixelShader(dev, code, &ps_handle));
    TRY("SetPixelShader", IDirect3DDevice8_SetPixelShader(dev, ps_handle));
    return TRUE;
}

static BOOL pixel_lamp(unsigned level)
{
    float tint[4] = {1, level == 1 ? 0 : 1, 1, 1};
    TRY("PS constant", IDirect3DDevice8_SetPixelShaderConstant(dev, 0, tint, 1));
    if (unused_c7) {
        // No instruction reads c7. Its contents must not cancel a draw.
        static const DWORD bits[] = {0x7fc00000, 0x7f800000, 0xff800000, 0x3f000000};
        TRY("Unused c7", IDirect3DDevice8_SetPixelShaderConstant(dev, 7, bits, 1));
    }
    return TRUE;
}

static BOOL cube_tile(unsigned face, const Model *model, const WORD *indices)
{
    static float positions[VERTICES * 20];
    unsigned stride = view_reflection ? 20 : dependent ? 17 : 9;
    for (unsigned i = 0; i < VERTICES; ++i) {
        float *p = positions + stride * i;
        p[0] = model[i].x; p[1] = model[i].y; p[2] = model[i].z;
        p[3] = p[4] = 0; p[5] = -1;
        if (view_reflection) {
            // Put the eye along B in the fourth components of t1..t3.
            // Reflection about A +/- B must give the requested +/- A.
            p[6] = p[7] = .5f;
            for (unsigned j = 0; j < 12; ++j) p[8+j] = 0;
            for (unsigned j = 0; j < 3; ++j) p[8 + 4*j + (j+2)%3] = 1;
            unsigned a = face / 2, b = (a + 1) % 3;
            p[11 + 4*b] = ((face & 1) ^ (a == 1)) ? -1.f : 1.f;
        } else if (dependent) {
            p[6] = p[7] = .5f;
            for (unsigned j = 0; j < 9; ++j) p[8+j] = (j % 4) == 0 ? 1 : 0;
        } else {
            for (unsigned j = 0; j < 3; ++j)
                p[6+j] = face / 2 == j ? (face & 1 ? -1.f : 1.f) : 0;
            // Each cell spans a whole 256-texel face in 16 pixels.
            // Reverse at each grid line to keep the direction inside.
            if (cube_aniso) {
                unsigned axis = face & 1 ? i / ROW : i % ROW;
                p[6 + (face/2 + 1)%3] = axis & 1 ? 1.f : -1.f;
            }
        }
    }
    if (dependent)
        TRY("Bind normal", IDirect3DDevice8_SetTexture(dev, 0, (IDirect3DBaseTexture8 *)images[face]));
    TRY("Cube draw", IDirect3DDevice8_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST, 0,
        VERTICES, TRIANGLES, indices, D3DFMT_INDEX16, positions, stride * sizeof(float)));
    return TRUE;
}

static void release_pixel(void)
{
    if (ps_handle) {
        IDirect3DDevice8_SetPixelShader(dev, 0);
        IDirect3DDevice8_DeletePixelShader(dev, ps_handle);
        ps_handle = 0;
    }
    if (cube) {
        IDirect3DCubeTexture8_Release(cube);
        cube = NULL;
    }
}
