/* Fixed-function texture operations. Read both RGB and the independent
 * alpha result through an ordinary XRGB or R5G6B5 back buffer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL texblend_test, texargs_test, premod_test, stage_constants;
#if DIRECT3D_VERSION >= 0x0900
typedef IDirect3DTexture9 BlendTexture;
typedef IDirect3DBaseTexture9 BlendBase;
#else
typedef IDirect3DTexture8 BlendTexture;
typedef IDirect3DBaseTexture8 BlendBase;
#endif

static const DWORD blend_texel = 0x9136f889, blend_factor = 0x385de71b;
static const DWORD blend_diffuse[] = {0x2db785e1, 0xc2e13568};
static const DWORD blend_op[] = {
    D3DTOP_BLENDDIFFUSEALPHA, D3DTOP_BLENDTEXTUREALPHA, D3DTOP_BLENDFACTORALPHA,
    D3DTOP_BLENDTEXTUREALPHAPM, D3DTOP_BLENDCURRENTALPHA,
    D3DTOP_MODULATEALPHA_ADDCOLOR, D3DTOP_MODULATECOLOR_ADDALPHA,
    D3DTOP_MODULATEINVALPHA_ADDCOLOR, D3DTOP_MODULATEINVCOLOR_ADDALPHA
};

// Entirely integer reference. The first stage selects the texture
// factor for colour and the inverse diffuse alpha for CURRENT.a.
static unsigned blend_weight(DWORD op, unsigned d)
{
    switch (op) {
    case D3DTOP_BLENDDIFFUSEALPHA: return d;
    case D3DTOP_BLENDTEXTUREALPHA:
    case D3DTOP_BLENDTEXTUREALPHAPM: return blend_texel >> 24;
    case D3DTOP_BLENDFACTORALPHA: return blend_factor >> 24;
    default: return 255-d;
    }
}

static unsigned blend_channel(DWORD op, unsigned a, unsigned b, unsigned d)
{
    unsigned n;
    switch (op) {
    case D3DTOP_MODULATEALPHA_ADDCOLOR: n = 255*a + (255-d)*b; break;
    case D3DTOP_MODULATECOLOR_ADDALPHA: n = a*b + 255*(255-d); break;
    case D3DTOP_MODULATEINVALPHA_ADDCOLOR: n = 255*a + d*b; break;
    case D3DTOP_MODULATEINVCOLOR_ADDALPHA: n = (255-a)*b + 255*(255-d); break;
    default: {
        unsigned w = blend_weight(op, d);
        n = a*(op == D3DTOP_BLENDTEXTUREALPHAPM ? 255 : w) + b*(255-w);
        break;
    }
    }
    return n >= 255*255 ? 255 : (n+127)/255;
}

// Column pairs alternate between MAD and LERP. The first stage writes
// TEMP, leaving CURRENT at the diffuse colour. Stage 1 may sample a
// texture exclusively through ARG0, including just the alpha operand.
static const DWORD blend_saved = 0xa39e77ea, blend_operand = 0x7271ce5f;

static unsigned blend_arg0(unsigned which, unsigned shift)
{
    DWORD saved = stage_constants ? blend_saved : blend_factor;
    DWORD second = stage_constants ? blend_operand : blend_factor;
    DWORD value = saved ^ 0x00ffffff;
    switch (which) {
    case 1: value = blend_texel; break;
    case 2: shift = 24; break;
    case 3: value = ~second; break;
    case 4: value = ~value; break;
    }
    return (value >> shift) & 255;
}

static unsigned blend_ternary(unsigned col, DWORD diffuse, unsigned shift)
{
    BOOL alpha = shift == 24;
    DWORD arg2 = stage_constants && !alpha ? blend_operand : blend_factor;
    unsigned w = blend_arg0((col/2 + alpha) % 5, shift);
    unsigned a = ((diffuse >> shift) & 255) ^ (alpha ? 255 : 0);
    unsigned b = (arg2 >> shift) & 255;
    unsigned n = ((col & 1) != alpha) ? w*a + (255-w)*b : w*255 + a*b;
    return n >= 255*255 ? 255 : (n+127)/255;
}

static DWORD blend_selector(unsigned which, DWORD source)
{
    switch (which) {
    case 1: return D3DTA_TEXTURE;
    case 2: return D3DTA_TEMP | D3DTA_ALPHAREPLICATE;
    case 3: return source | D3DTA_COMPLEMENT;
    case 4: return D3DTA_TEMP | D3DTA_COMPLEMENT;
    default: return D3DTA_TEMP;
    }
}

// Three channel masks, then their complemented results through
// ARG2, then no texture. Repeat with the pair at stages 3 and 4.
static DWORD premod_expected(unsigned col, DWORD diffuse)
{
    unsigned mask = 1 + col % 3;
    DWORD result = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        unsigned value = ((diffuse >> shift) & 255) ^ (shift == 24 ? 0 : 255);
        if (col < 6 && (mask & (shift == 24 ? 2 : 1)))
            value = (value * ((blend_texel >> shift) & 255) + 127) / 255;
        if (col >= 3 && col < 6) value = 255 - value;
        result |= value << shift;
    }
    return result;
}

static DWORD blend_expected(unsigned x, unsigned y)
{
    if (x < 10 || x >= 118 || y < 8 || y >= 120) return 0;
    unsigned col = (x-10)/12, row = (y-8)/28;
    DWORD diffuse = blend_diffuse[row/2];
    if (premod_test) {
        DWORD argb = premod_expected(col, diffuse);
        return row & 1 ? 0x010101 * (argb >> 24) : argb & 0xffffff;
    }
    if (texargs_test) {
        DWORD rgb = (row & 1) ? 0x010101 * blend_ternary(col, diffuse, 24) :
            (blend_ternary(col, diffuse, 16) << 16) | (blend_ternary(col, diffuse, 8) << 8) |
            blend_ternary(col, diffuse, 0);
        return row >= 2 ? rgb ^ 0xffffff : rgb;
    }
    unsigned d = diffuse >> 24;
    if (row & 1) {
        unsigned alpha = blend_channel(blend_op[(col+2)%5], d, 255-(blend_factor >> 24), d);
        return 0x010101 * alpha;
    }
    DWORD value = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        unsigned a = 255-((diffuse >> shift) & 255);
        unsigned b = (blend_factor >> shift) & 255;
        value |= blend_channel(blend_op[col], a, b, d) << shift;
    }
    return value;
}

static BOOL blend_read(ZSurface *target)
{
    RECT area = {0,0,128,128};
    D3DLOCKED_RECT lock;
    TRY("Lock texture blend", target->lpVtbl->LockRect(target, &lock, &area, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (LONG)(128 * (bits / 8));
    for (unsigned y = 0; ok && y < 128; ++y) {
        const BYTE *line = (const BYTE *)lock.pBits + y*lock.Pitch;
        for (unsigned x = 0; x < 128; ++x) {
            DWORD rgb = blend_expected(x, y);
            if (bits == 16) {
                expected = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
                actual = ((const WORD *)line)[x];
            } else {
                expected = rgb;
                actual = ((const DWORD *)line)[x] & 0xffffff;
            }
            if (actual == expected) continue;
#if DIRECT3D_VERSION >= 0x0900
            bad_x = x;
            bad_y = y;
#endif
            ok = FALSE;
            break;
        }
    }
    TRY("Unlock texture blend", target->lpVtbl->UnlockRect(target));
    if (!ok) {
        operation = premod_test ? "PREMODULATE" : texargs_test ? "Texture operands" : "Texture blend";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL blend_uses_texel(DWORD op)
{
    return op == D3DTOP_BLENDTEXTUREALPHA || op == D3DTOP_BLENDTEXTUREALPHAPM;
}

static BOOL blend_scene(BlendTexture *tex)
{
    D3DLOCKED_RECT lock;
    TRY("Lock texel", tex->lpVtbl->LockRect(tex, 0, &lock, NULL, 0));
    *(DWORD *)lock.pBits = blend_texel;
    TRY("Unlock texel", tex->lpVtbl->UnlockRect(tex, 0));
    DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Blend FVF", IDirect3DDevice9_SetFVF(dev, fvf));
#else
    TRY("Blend FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
#endif
    TRY("Blend cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Blend lighting", dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Blend factor", dev->lpVtbl->SetRenderState(dev, D3DRS_TEXTUREFACTOR, blend_factor));
#define BLEND_STAGE(i,k,v) TRY("Blend " #k, dev->lpVtbl->SetTextureStageState(dev, i, D3DTSS_##k, v))
    DWORD source = D3DTA_TFACTOR;
#if DIRECT3D_VERSION >= 0x0900
    if (stage_constants) {
        source = D3DTA_CONSTANT;
        BLEND_STAGE(0, CONSTANT, blend_saved);
        BLEND_STAGE(1, CONSTANT, blend_operand);
    }
#endif
    BLEND_STAGE(0, COLOROP, D3DTOP_SELECTARG1);
    BLEND_STAGE(0, ALPHAOP, D3DTOP_SELECTARG1);
    BLEND_STAGE(1, TEXCOORDINDEX, 0);
    if (texargs_test) {
        BLEND_STAGE(0, COLORARG1, source | D3DTA_COMPLEMENT);
        BLEND_STAGE(0, ALPHAARG1, source);
        BLEND_STAGE(0, RESULTARG, D3DTA_TEMP);
        BLEND_STAGE(1, COLORARG1, D3DTA_CURRENT);
        BLEND_STAGE(1, COLORARG2, source);
        BLEND_STAGE(1, ALPHAARG1, D3DTA_CURRENT | D3DTA_COMPLEMENT);
        BLEND_STAGE(1, ALPHAARG2, D3DTA_TFACTOR);
    } else {
        BLEND_STAGE(0, COLORARG1, D3DTA_TFACTOR);
        BLEND_STAGE(0, ALPHAARG1, D3DTA_DIFFUSE | D3DTA_COMPLEMENT);
        BLEND_STAGE(1, COLORARG1, D3DTA_DIFFUSE | D3DTA_COMPLEMENT);
        BLEND_STAGE(1, COLORARG2, D3DTA_CURRENT);
        BLEND_STAGE(1, ALPHAARG1, D3DTA_DIFFUSE);
        BLEND_STAGE(1, ALPHAARG2, D3DTA_TFACTOR | D3DTA_COMPLEMENT);
    }
    BLEND_STAGE(2, COLOROP, D3DTOP_SELECTARG1);
    BLEND_STAGE(2, ALPHAOP, D3DTOP_SELECTARG1);
    BLEND_STAGE(2, ALPHAARG1, D3DTA_CURRENT);
    TRY("Begin blend", dev->lpVtbl->BeginScene(dev));
    TRY("Clear blend", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0));
    for (unsigned row = 0; row < 4; ++row) {
        // The second colour pair exercises the six-stage route. Keep
        // the answer in TEMP across two CURRENT writes (black, white),
        // then use it as the weight of a final black/white interpolation.
        BOOL extend = texargs_test && row >= 2;
        DWORD replicate = row & 1 ? D3DTA_ALPHAREPLICATE : 0;
        unsigned first = premod_test && row >= 2 ? 3 : 0;
        if (premod_test) {
            for (unsigned i = 0; i < first; ++i) {
                BLEND_STAGE(i, COLOROP, D3DTOP_SELECTARG1);
                BLEND_STAGE(i, COLORARG1, D3DTA_CURRENT);
                BLEND_STAGE(i, ALPHAOP, D3DTOP_SELECTARG1);
                BLEND_STAGE(i, ALPHAARG1, D3DTA_CURRENT);
            }
            BLEND_STAGE(first, COLORARG1, D3DTA_DIFFUSE | D3DTA_COMPLEMENT);
            BLEND_STAGE(first, ALPHAARG1, D3DTA_DIFFUSE);
            BLEND_STAGE(first+1, TEXCOORDINDEX, 0);
            BLEND_STAGE(first+1, COLORARG1, D3DTA_CURRENT);
            BLEND_STAGE(first+1, ALPHAARG1, D3DTA_CURRENT);
            BLEND_STAGE(first+1, COLORARG2, D3DTA_CURRENT | D3DTA_COMPLEMENT);
            BLEND_STAGE(first+1, ALPHAARG2, D3DTA_CURRENT | D3DTA_COMPLEMENT);
            BLEND_STAGE(first+2, COLOROP, D3DTOP_SELECTARG1);
            BLEND_STAGE(first+2, ALPHAOP, D3DTOP_SELECTARG1);
            BLEND_STAGE(first+2, ALPHAARG1, D3DTA_CURRENT);
        }
        BLEND_STAGE(first+2, COLORARG1, D3DTA_CURRENT | (extend ? 0 : replicate));
        if (extend) {
            BLEND_STAGE(2, RESULTARG, D3DTA_TEMP);
            BLEND_STAGE(3, COLOROP, D3DTOP_SUBTRACT);
            BLEND_STAGE(3, COLORARG1, D3DTA_TEMP);
            BLEND_STAGE(3, COLORARG2, D3DTA_TEMP);
            BLEND_STAGE(3, ALPHAOP, D3DTOP_SELECTARG1);
            BLEND_STAGE(3, ALPHAARG1, D3DTA_CURRENT);
            BLEND_STAGE(4, COLOROP, D3DTOP_SELECTARG1);
            BLEND_STAGE(4, COLORARG1, D3DTA_CURRENT | D3DTA_COMPLEMENT);
            BLEND_STAGE(4, ALPHAOP, D3DTOP_SELECTARG1);
            BLEND_STAGE(4, ALPHAARG1, D3DTA_CURRENT);
            BLEND_STAGE(5, COLOROP, D3DTOP_LERP);
            BLEND_STAGE(5, COLORARG0, D3DTA_TEMP | replicate);
            BLEND_STAGE(5, COLORARG1, D3DTA_CURRENT | D3DTA_COMPLEMENT);
            BLEND_STAGE(5, COLORARG2, D3DTA_CURRENT);
            BLEND_STAGE(5, ALPHAOP, D3DTOP_SELECTARG1);
            BLEND_STAGE(5, ALPHAARG1, D3DTA_TEMP);
        }
        for (unsigned col = 0; col < 9; ++col) {
            DWORD color = blend_op[col], alpha = blend_op[(col+2)%5];
            BOOL sample;
            if (premod_test) {
                unsigned mask = 1 + col % 3;
                BLEND_STAGE(first, COLOROP, (mask & 1) ? D3DTOP_PREMODULATE : D3DTOP_SELECTARG1);
                BLEND_STAGE(first, ALPHAOP, (mask & 2) ? D3DTOP_PREMODULATE : D3DTOP_SELECTARG1);
                color = alpha = (col >= 3 && col < 6) ? D3DTOP_SELECTARG2 : D3DTOP_SELECTARG1;
                sample = col < 6;
            } else if (texargs_test) {
                unsigned rgb0 = col / 2, alpha0 = (rgb0 + 1) % 5;
                BLEND_STAGE(1, COLORARG0, blend_selector(rgb0, source));
                BLEND_STAGE(1, ALPHAARG0, blend_selector(alpha0, source));
                color = (col & 1) ? D3DTOP_LERP : D3DTOP_MULTIPLYADD;
                alpha = (col & 1) ? D3DTOP_MULTIPLYADD : D3DTOP_LERP;
                sample = rgb0 == 1 || alpha0 == 1;
            } else {
                // Only the implicit texture alpha can require a bind.
                sample = blend_uses_texel(color) || blend_uses_texel(alpha);
            }
            BlendBase *input = sample ? (BlendBase *)tex : NULL;
            TRY("Bind blend", dev->lpVtbl->SetTexture(dev, first+1, input));
            BLEND_STAGE(first+1, COLOROP, color);
            BLEND_STAGE(first+1, ALPHAOP, alpha);
            struct { float x, y, z, rhw; DWORD color; float u, v; } vertices[4];
            for (unsigned i = 0; i < 4; ++i) {
                vertices[i].x = 10 + 12*(col+(i&1)) - .5f;
                vertices[i].y = 8 + 28*(row+(i>>1)) - .5f;
                vertices[i].z = vertices[i].u = vertices[i].v = .5f;
                vertices[i].rhw = 1;
                vertices[i].color = blend_diffuse[row/2];
            }
            TRY("Blend strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2,
                                                            vertices, sizeof *vertices));
        }
    }
    TRY("End blend", dev->lpVtbl->EndScene(dev));
    ZSurface *target;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Blend target", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#else
    TRY("Blend target", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#endif
    BOOL ok = blend_read(target);
    target->lpVtbl->Release(target);
    if (!ok) return FALSE;
    for (unsigned i = 0; i < (texargs_test || premod_test ? 6 : 3); ++i) {
        BLEND_STAGE(i, COLOROP, i ? D3DTOP_DISABLE : D3DTOP_MODULATE);
        BLEND_STAGE(i, ALPHAOP, i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1);
        BLEND_STAGE(i, COLORARG1, D3DTA_TEXTURE);
        BLEND_STAGE(i, ALPHAARG1, D3DTA_TEXTURE);
    }
    if (texargs_test) {
        BLEND_STAGE(0, RESULTARG, D3DTA_CURRENT);
        BLEND_STAGE(2, RESULTARG, D3DTA_CURRENT);
        BLEND_STAGE(3, COLORARG2, D3DTA_CURRENT);
        BLEND_STAGE(5, COLORARG0, D3DTA_CURRENT);
        BLEND_STAGE(1, COLORARG0, D3DTA_CURRENT);
        BLEND_STAGE(1, ALPHAARG0, D3DTA_CURRENT);
        BLEND_STAGE(1, COLORARG2, D3DTA_CURRENT);
    }
    if (premod_test) {
        BLEND_STAGE(1, COLORARG2, D3DTA_CURRENT);
        BLEND_STAGE(4, COLORARG2, D3DTA_CURRENT);
        BLEND_STAGE(4, ALPHAARG2, D3DTA_CURRENT);
        BLEND_STAGE(4, TEXCOORDINDEX, 4);
    }
    BLEND_STAGE(1, ALPHAARG2, D3DTA_CURRENT);
    BLEND_STAGE(1, TEXCOORDINDEX, 1);
#undef BLEND_STAGE
    TRY("Reset blend factor", dev->lpVtbl->SetRenderState(dev, D3DRS_TEXTUREFACTOR, 0xffffffff));
    return TRUE;
}

static BOOL check_texblend(void)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 caps;
#else
    D3DCAPS8 caps;
#endif
    TRY("Texture blend caps", dev->lpVtbl->GetDeviceCaps(dev, &caps));
    DWORD need = 0;
    for (unsigned j = 0; j < 9; ++j) need |= 1u << (blend_op[j] - 1);
    if (texargs_test) {
        need = D3DTEXOPCAPS_MULTIPLYADD | D3DTEXOPCAPS_LERP;
        if (!(caps.PrimitiveMiscCaps & D3DPMISCCAPS_TSSARGTEMP)) {
            expected = D3DPMISCCAPS_TSSARGTEMP;
            actual = caps.PrimitiveMiscCaps;
            hr = D3DERR_NOTAVAILABLE;
            return FALSE;
        }
#if DIRECT3D_VERSION >= 0x0900
        stage_constants = !!(caps.PrimitiveMiscCaps & D3DPMISCCAPS_PERSTAGECONSTANT);
#endif
    }
    // With PREMODULATE the RS-GPU path now exposes DISABLE through LERP.
    if (premod_test) need = 0x03ffffff;
    if ((caps.TextureOpCaps & need) != need ||
        caps.MaxTextureBlendStages < (texargs_test || premod_test ? 6u : 3u)) {
        expected = need;
        actual = caps.TextureOpCaps;
        hr = D3DERR_NOTAVAILABLE;
        return FALSE;
    }
    BlendTexture *tex;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Create blend", IDirect3DDevice9_CreateTexture(dev, 1, 1, 1, 0, D3DFMT_A8R8G8B8,
                                                        D3DPOOL_MANAGED, &tex, NULL));
#else
    TRY("Create blend", IDirect3DDevice8_CreateTexture(dev, 1, 1, 1, 0, D3DFMT_A8R8G8B8,
                                                        D3DPOOL_MANAGED, &tex));
#endif
    BOOL ok = blend_scene(tex);
    HRESULT cleared = dev->lpVtbl->SetTexture(dev, 1, NULL);
    if (premod_test && SUCCEEDED(cleared)) cleared = dev->lpVtbl->SetTexture(dev, 4, NULL);
    tex->lpVtbl->Release(tex);
    if (!ok) return FALSE;
    TRY("Unbind blend", cleared);
    return TRUE;
}
