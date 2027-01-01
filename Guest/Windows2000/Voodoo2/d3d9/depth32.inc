// Lockable Direct3D 9 floating-point depth. Copyright (c) 2027 shunnag.
// MIT licence (see LICENSE).

static BOOL d32f, no_d32f;

static BOOL check_d32f_format(IDirect3D9 *api, D3DFORMAT color)
{
    HRESULT format = IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, color,
                     D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D32F_LOCKABLE);
    if (no_d32f) return format == D3DERR_NOTAVAILABLE || fail("Unexpected D32F support");
    TRY("D32F format", format);
    if (IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, color, D3DUSAGE_DEPTHSTENCIL,
        D3DRTYPE_CUBETEXTURE, D3DFMT_D32F_LOCKABLE) != D3DERR_NOTAVAILABLE) return fail("D32F cube");
    if (IDirect3D9_CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, D3DFMT_D32F_LOCKABLE, FALSE,
        D3DMULTISAMPLE_2_SAMPLES, NULL) != D3DERR_NOTAVAILABLE) return fail("D32F MSAA");
    TRY("D32F pairing", IDirect3D9_CheckDepthStencilMatch(api, 0, D3DDEVTYPE_HAL,
                        color, color, D3DFMT_D32F_LOCKABLE));
    return TRUE;
}

// The three adjacent floats centred on 1/8 all round to the same
// D24 code. A 24-bit comparison cannot distinguish the two sides.
static DWORD near_eighth(unsigned x, unsigned y)
{
    return (x ^ y) & 1 ? 0x3e000001u : 0x3dffffffu;
}

static BOOL depth32_region(IDirect3DSurface9 *z, BOOL check)
{
    RECT inner = {11,13,69,67}, outer = {8,8,72,72};
    RECT box = check ? outer : inner;
    D3DLOCKED_RECT r;
    TRY("Lock D32F", IDirect3DSurface9_LockRect(z, &r, &box, check ? D3DLOCK_READONLY : 0));
    BOOL ok = r.pBits && r.Pitch >= (box.right - box.left)*4 && !(r.Pitch & 3);
    for (LONG y = box.top; ok && y < box.bottom; ++y) {
        DWORD *row = (DWORD *)((BYTE *)r.pBits + (y - box.top)*r.Pitch);
        for (LONG x = box.left; x < box.right; ++x) {
            DWORD value = near_eighth(x, y);
            BOOL inset = x >= inner.left && x < inner.right && y >= inner.top && y < inner.bottom;
            expected = !check ? 0x3f400000u : inset && value < 0x3e000000u ? value : 0x3e000000u;
            actual = row[x - box.left];
            if (actual != expected) {
                bad_x = x; bad_y = y;
                ok = FALSE;
                break;
            }
            if (!check) row[x - box.left] = value;
        }
    }
    TRY("Unlock D32F", IDirect3DSurface9_UnlockRect(z));
    return ok || fail(check ? "D32F draw after lock" : "D32F partial lock");
}

static BOOL depth32_pass(IDirect3DSurface9 *z)
{
    D3DSURFACE_DESC desc;
    TRY("Describe D32F", IDirect3DSurface9_GetDesc(z, &desc));
    if (desc.Format != D3DFMT_D32F_LOCKABLE || desc.Width != width || desc.Height != height)
        return fail("Lockable D32F surface");
    TRY("Clear D32F", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, .75f, 0));
    if (!depth32_region(z, FALSE)) return FALSE;
    TRY("D32F FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    TRY("D32F cull", IDirect3DDevice9_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("D32F comparison", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    static const struct { float x, y, z, rw; DWORD color; } strip[] = {
        {8,8,.125f,1,~0u}, {72,8,.125f,1,~0u}, {8,72,.125f,1,~0u}, {72,72,.125f,1,~0u}
    };
    TRY("Begin D32F", IDirect3DDevice9_BeginScene(dev));
    HRESULT draw = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, strip, sizeof *strip);
    TRY("End D32F", IDirect3DDevice9_EndScene(dev));
    TRY("Draw D32F", draw);
    TRY("Restore D32F comparison", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
    return depth32_region(z, TRUE);
}

// Copy the bound page, overwrite its source, then draw at the
// opposite corner. Only the shader output can pass the depth test.
static BOOL depth32_copy(IDirect3DSurface9 *src, IDirect3DSurface9 *dst, IDirect3DPixelShader9 *ps)
{
    TRY("Copy D32F", IDirect3DDevice9_StretchRect(dev, src, NULL, dst, NULL, D3DTEXF_NONE));
    TRY("Erase D32F source", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, 0, 0));
    TRY("Use D32F copy", IDirect3DDevice9_SetDepthStencilSurface(dev, dst));
    if (!depth32_region(dst, TRUE)) return FALSE;

    const WORD indices[] = {0,1,2, 2,1,3};
    float x = width, y = height;
    const struct { float x, y, z, rw; DWORD color; } v[] = {
        {x-16,y-16,.875f,1,~0u}, {x,y-16,.875f,1,~0u}, {x-16,y,.875f,1,~0u}, {x,y,.875f,1,~0u}
    };
    TRY("Use D32F shader", IDirect3DDevice9_SetPixelShader(dev, ps));
    TRY("Begin D32F shader", IDirect3DDevice9_BeginScene(dev));
    HRESULT draw = IDirect3DDevice9_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST, 0, 4, 2,
                                                           indices, D3DFMT_INDEX16, v, sizeof *v);
    TRY("End D32F shader", IDirect3DDevice9_EndScene(dev));
    TRY("Draw D32F shader", draw);
    TRY("Restore D32F shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Copy D32F back", IDirect3DDevice9_StretchRect(dev, dst, NULL, src, NULL, D3DTEXF_NONE));
    TRY("Restore D32F surface", IDirect3DDevice9_SetDepthStencilSurface(dev, src));
    RECT box = {width-32, height-32, width, height};
    D3DLOCKED_RECT r;
    TRY("Lock D32F edge", IDirect3DSurface9_LockRect(src, &r, &box, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= 128 && !(r.Pitch & 3);
    for (unsigned j = 0; ok && j < 32; ++j) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + j*r.Pitch);
        for (unsigned i = 0; i < 32; ++i) {
            expected = j >= 16 && i >= 16 ? 0x3e000001u : 0x3f400000u;
            actual = row[i];
            if (actual != expected) {
                bad_x = box.left + i; bad_y = box.top + j;
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock D32F edge", IDirect3DSurface9_UnlockRect(src));
    return ok || fail("D32F shader depth");
}

static BOOL depth32_shader(IDirect3DSurface9 *z)
{
    static const DWORD program[] = {
        D3DPS_VERSION(2, 0),
        0x05000051, 0xa00f0000, 0x3e000001, 0, 0, 0x3f800000, // def c0, next float above 1/8, 0, 0, 1
        0x02000001, 0x900f0800, 0xa0000000, // mov oDepth, c0.x
        0x02000001, 0x800f0800, 0xa0e40000, // mov oC0, c0
        D3DPS_END()
    };
    IDirect3DPixelShader9 *ps;
    TRY("Create D32F shader", IDirect3DDevice9_CreatePixelShader(dev, program, &ps));
    IDirect3DSurface9 *second = NULL;
    operation = "Create D32F surface";
    hr = IDirect3DDevice9_CreateDepthStencilSurface(dev, width, height, D3DFMT_D32F_LOCKABLE,
                                                    D3DMULTISAMPLE_NONE, 0, FALSE, &second, NULL);
    BOOL ok = SUCCEEDED(hr) && depth32_copy(z, second, ps);
    if (second) IDirect3DSurface9_Release(second);
    IDirect3DPixelShader9_Release(ps);
    return ok;
}

static BOOL check_d32f(void)
{
    IDirect3DSurface9 *z;
    TRY("Get D32F", IDirect3DDevice9_GetDepthStencilSurface(dev, &z));
    BOOL ok = depth32_pass(z) && depth32_shader(z);
    IDirect3DSurface9_Release(z);
    return ok;
}
