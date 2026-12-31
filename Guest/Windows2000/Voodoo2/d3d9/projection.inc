// Divide at the pixel, after vertex processing. The first two strips
// project the same pattern with different stages and denominators.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *project_ps;

static DWORD projected_color(unsigned pass, unsigned x)
{
    // The pixel centre in normalized input space is (2x+1)/256.
    if (pass == PROJ_MIP) {
        // The horizontal difference of 64u/(1+u) in an 8-wide
        // texture is 4*256^2 / ((257+2i)*(259+2i)), i even. Compare
        // the denominator with floor(4*256^2/sqrt(8)) and .../sqrt(2).
        unsigned i = x & ~1u, d = (257+2*i)*(259+2*i);
        return d <= 92681 ? 0x0000ff : d <= 185363 ? 0x00ff00 : 0xff0000;
    }
    // Fixed coordinates are 2u/(1+u). On the ps_1_3 strip RHW
    // halves at the right edge, cancelling the texture projection.
    return (pass == PROJ_PS ? x >= 64 : 3*(2*x+1) >= 256) ? 0x00ffff : 0xff0000;
}

static BOOL draw_projection(unsigned pass)
{
    static const DWORD program[] = {
        D3DPS_VERSION(1,3), D3DSIO_TEX, 0xb00f0000,
        D3DSIO_MOV, 0x800f0000, 0xb0e40000, D3DPS_END()
    };
    static const D3DMATRIX identity = {.m = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    BOOL screen = pass == PROJ_PS, second = pass == PROJ_W, mip = pass == PROJ_MIP;
    unsigned stage = second ? 1 : 0, count = screen || second ? D3DTTFF_COUNT4 : D3DTTFF_COUNT3;
    D3DTRANSFORMSTATETYPE which = second ? D3DTS_TEXTURE1 : D3DTS_TEXTURE0;
    if (!bind_lod(!mip)) return FALSE;
    if (second) {
        TRY("Second texture", IDirect3DDevice9_SetTexture(dev, 1, (IDirect3DBaseTexture9 *)dynamic));
        TRY("Second UV", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_TEXCOORDINDEX, 0));
        TRY("Second stage", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    }
    if (mip) TRY("Projection mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    TRY("Texture projection", IDirect3DDevice9_SetTextureStageState(dev, stage,
        D3DTSS_TEXTURETRANSFORMFLAGS, count | D3DTTFF_PROJECTED));
    if (screen) {
        if (!project_ps) TRY("Project ps_1_3", IDirect3DDevice9_CreatePixelShader(dev, program, &project_ps));
        TRY("Bind project PS", IDirect3DDevice9_SetPixelShader(dev, project_ps));
        TRY("Screen projection FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX1 |
                                                              D3DFVF_TEXCOORDSIZE4(0)));
        struct { float x, y, z, rw, u, v, r, q; } a[4];
        for (unsigned j = 0; j < 4; ++j) {
            float u = j & 1;
            a[j].x = (width-SIDE)*.5f + SIDE*u - .5f;
            a[j].y = (height-SIDE)*.5f + SIDE*(j>>1) - .5f;
            a[j].z = .25f;
            a[j].rw = 1.f - .5f*u;
            // Scale U, V and Q together. COUNT4 divides by Q, leaving
            // the same image even though the unused R/Q is over 1e30.
            a[j].u = 2.f*u * 0x1p-110f;
            a[j].v = .5f * 0x1p-110f;
            a[j].r = 1.f;
            a[j].q = (1.f+u) * 0x1p-110f;
        }
        TRY("Draw projected PS", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, a, sizeof a[0]));
        TRY("Reset project PS", IDirect3DDevice9_SetPixelShader(dev, NULL));
    } else {
        // The fixed-function path appends a one to the 2D input.
        D3DMATRIX matrix = {.m = {{2,0,1,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
        if (second) {
            matrix.m[0][2] = 0;
            matrix.m[0][3] = matrix.m[2][3] = 1;
        }
        if (mip) matrix.m[0][0] = 64;
        TRY("Texture matrix", IDirect3DDevice9_SetTransform(dev, which, &matrix));
        TRY("Projection FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1));
        Model a[4];
        for (unsigned j = 0; j < 4; ++j) {
            float u = j & 1;
            float x = (SIDE*(2*u-1.f)-1.f)/width;
            float y = (SIDE*(1.f-2*(j>>1))+1.f)/height;
            a[j] = (Model){x, y, .25f, 0xffffffff, u, .5f};
        }
        TRY("Draw projection", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, a, sizeof a[0]));
        TRY("Reset texture matrix", IDirect3DDevice9_SetTransform(dev, which, &identity));
    }
    TRY("Reset projection", IDirect3DDevice9_SetTextureStageState(dev, stage, D3DTSS_TEXTURETRANSFORMFLAGS, 0));
    if (second) {
        TRY("End second stage", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_DISABLE));
        TRY("Reset second UV", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_TEXCOORDINDEX, 1));
        TRY("Reset second texture", IDirect3DDevice9_SetTexture(dev, 1, NULL));
    }
    if (mip) TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Reset projection texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
