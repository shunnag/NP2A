// Read all native bits of four simultaneous UNORM targets. On the
// second read, check a partial linear stretch over a nonzero fill.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL unorm_rt;
static const D3DFORMAT unorm_formats[] = {
    D3DFMT_A2B10G10R10, D3DFMT_G16R16, D3DFMT_A2R10G10B10, D3DFMT_A16B16G16R16
};

static BOOL check_unorm_target(unsigned index)
{
    D3DFORMAT format = unorm_formats[index];
    unsigned words = index == 3 ? 2 : 1;
    BOOL ten = index == 0 || index == 2;
    TRY("UNORM staging", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,64,64,format,
                                                                     D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("UNORM copy", IDirect3DDevice9_CreateRenderTarget(dev,64,64,format,D3DMULTISAMPLE_NONE,0,FALSE,&plain,NULL));
    for (unsigned copy = 0; copy < 2; ++copy) {
        if (copy) {
            RECT from = {24,32,40,48}, to = {16,16,48,48};
            TRY("UNORM fill", IDirect3DDevice9_ColorFill(dev,plain,NULL,0xa58b3d09));
            TRY("UNORM linear", IDirect3DDevice9_StretchRect(dev,target,&from,plain,&to,D3DTEXF_LINEAR));
        }
        TRY("UNORM read", IDirect3DDevice9_GetRenderTargetData(dev,copy ? plain : target,readback));
        D3DLOCKED_RECT r;
        TRY("UNORM lock", IDirect3DSurface9_LockRect(readback,&r,NULL,D3DLOCK_READONLY));
        BOOL ok = r.pBits && r.Pitch >= (int)(64*words*4) && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/64;
        for (unsigned y = 0; y < 64 && ok; ++y) {
            const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + y*r.Pitch);
            for (unsigned x = 0; x < 64 && ok; ++x) {
                // The writer emits (-.5,1.5,.25,.75) and (1.5,-.5,.75,-.25).
                // Interpolate the quantized endpoints with weights 1/4 and 3/4.
                unsigned c[4] = {0};
                if (copy && (x < 16 || x >= 48 || y < 16 || y >= 48)) {
                    c[0] = ten ? 558 : 0x8b8b;
                    c[1] = ten ? 245 : 0x3d3d;
                    c[2] = ten ? 36 : 0x0909;
                    c[3] = ten ? 2 : 0xa5a5;
                } else if (copy || y >= 32) {
                    unsigned u = copy && x == 31 ? 1 : copy && x == 32 ? 3 : x < 32 ? 0 : 4;
                    unsigned max = ten ? 1023 : 65535, low = ten ? 256 : 16384;
                    c[0] = (u*max+2)/4;
                    c[1] = ((4-u)*max+2)/4;
                    c[2] = ((4-u)*low + u*(max-low) + 2)/4;
                    c[3] = ((4-u)*(ten ? 2 : 49151)+2)/4;
                }
                DWORD raw[2] = {c[0] | (c[1]<<16), c[2] | (c[3]<<16)};
                if (ten) raw[0] = c[index] | (c[1]<<10) | (c[2-index]<<20) | (c[3]<<30);
                for (unsigned k = 0; k < words; ++k) {
                    expected = raw[k];
                    actual = row[x*words+k];
                    if (actual != expected) {
                        bad_x = index*64 + x;
                        bad_y = copy*128 + k*64 + y;
                        ok = FALSE;
                        break;
                    }
                }
            }
        }
        TRY("UNORM unlock", IDirect3DSurface9_UnlockRect(readback));
        if (!ok) return fail(copy ? "UNORM stretch bits" : "UNORM target bits");
        samples += 64*64;
    }
    return TRUE;
}
