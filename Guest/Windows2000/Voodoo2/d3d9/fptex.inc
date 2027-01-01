// Read signed and floating-point textures without saturating the sample.
// The shader maps [-1, 1.5] into [1/8, 3/4] before the colour write.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *fp_reader[6];

static BOOL fp_formats(IDirect3D9 *api, D3DFORMAT desktop)
{
    for (unsigned i = 0; i < 6; ++i) {
        D3DFORMAT f = D3DFMT_R16F + i;
        if (fprt) {
            TRY("FP RT format", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,desktop,
                                                            D3DUSAGE_RENDERTARGET,D3DRTYPE_TEXTURE,f));
            TRY("FP depth match", IDirect3D9_CheckDepthStencilMatch(api,0,D3DDEVTYPE_HAL,desktop,f,D3DFMT_D16));
        }
        TRY("FP filter", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                                                       D3DUSAGE_QUERY_FILTER, D3DRTYPE_TEXTURE, f));
        TRY("FP dynamic", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                                                        D3DUSAGE_DYNAMIC, D3DRTYPE_TEXTURE, f));
        TRY("FP cube", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                                                     0, D3DRTYPE_CUBETEXTURE, f));
        TRY("FP volume", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                                                       0, D3DRTYPE_VOLUMETEXTURE, f));
        TRY("FP vertex texture", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                                                               D3DUSAGE_QUERY_VERTEXTEXTURE, D3DRTYPE_TEXTURE, f));
    }
    return TRUE;
}

static unsigned fp_color(unsigned pass, unsigned x, unsigned y)
{
    // Left half shows RGB, right half replicates alpha.
    unsigned col = x >> 5 & 1;
    unsigned a = 159, r, g, b = 159;
    if (pass == FP_SIGNED) {
        r = col ? 159 : 32;
        g = col ? 32 : 159;
    } else {
        unsigned channels = 1u << ((y * 6 / SIDE) % 3);
        BOOL linear = pass == FP_LINEAR;
        r = linear ? 128 : col ? 191 : 64;
        g = channels == 1 ? 159 : linear ? 128 : col ? 64 : 191;
        if (channels == 4) {
            b = linear ? 128 : col ? 143 : 112;
            a = linear ? 112 : col ? 80 : 143;
        }
    }
    return x < 64 ? (r << 16) | (g << 8) | b : 0x010101 * a;
}

static IDirect3DBaseTexture9 *fp_image;
static void fp_release(void)
{
    if (fp_image) IDirect3DBaseTexture9_Release(fp_image);
    fp_image = NULL;
}

static BOOL fp_rows(D3DFORMAT format, BYTE *base, int pitch, unsigned columns, unsigned rows, BOOL active, BOOL limits)
{
    static const WORD fp16[2][4] = {{0xb800, 0x3e00, 0x3400, 0x3a00}, {0x3e00, 0xb800, 0x3a00, 0xb400}};
    static const float fp32[2][4] = {{-.5f, 1.5f, .25f, .75f}, {1.5f, -.5f, .75f, -.25f}};
    static const WORD uv8[] = {0x7f80, 0x817f};
    static const DWORD uv16[] = {0x7fff8000, 0x80017fff};
    BOOL cx = format == D3DFMT_CxV8U8;
    BOOL signed_norm = format == D3DFMT_A2W10V10U10 || format == D3DFMT_Q16W16V16U16;
    BOOL unsigned_norm = format == D3DFMT_A2B10G10R10 || format == D3DFMT_A2R10G10B10 ||
                         format == D3DFMT_G16R16 || format == D3DFMT_A16B16G16R16;
    unsigned n = cx ? 2 : signed_norm ? (format == D3DFMT_Q16W16V16U16 ? 8 : 4) :
                 unsigned_norm ? (format == D3DFMT_A16B16G16R16 ? 8 : 4) :
                 format == D3DFMT_V8U8 ? 2 : format == D3DFMT_V16U16 ? 4 :
                 format >= D3DFMT_R32F ? 4u << (format - D3DFMT_R32F) : 2u << (format - D3DFMT_R16F);
    if (!base || pitch < (int)(columns*n) || pitch > 0x1fffffff) return FALSE;
    if (!rows || rows > 2 || (active && columns < 2)) return FALSE;
    for (unsigned y = 0; y < rows; ++y)
        for (unsigned j = 0; j < columns*n; ++j) base[y*pitch+j] = 0;
    if (active) for (unsigned x = 0; x < 2; ++x) {
        unsigned long long pair = cx ? (limits ? (x ? 0x30c0 : 0x8000) : (x ? 0x007f : norm_vs ? 0x0000 : 0x0081)) :
                                  signed_norm ? snorm_pair(format, x, limits) : unsigned_norm ? unorm_pair(format, x) : 0;
        const BYTE *src = unsigned_norm || signed_norm || cx ? (const BYTE *)&pair :
                          format == D3DFMT_V8U8 ? (const BYTE *)&uv8[x] :
                          format == D3DFMT_V16U16 ? (const BYTE *)&uv16[x] :
                          format >= D3DFMT_R32F ? (const BYTE *)fp32[x] : (const BYTE *)fp16[x];
        BYTE *dst = base + (rows-1)*pitch + (columns - 2 + x)*n;
        for (unsigned j = 0; j < n; ++j) dst[j] = src[j];
    }
    return TRUE;
}

static BOOL fp_fill(D3DFORMAT format, BYTE *base, int pitch, unsigned columns, BOOL active)
{
    return fp_rows(format, base, pitch, columns, 2, active, FALSE);
}

static BOOL fp_upload(D3DFORMAT format, unsigned pass, unsigned face)
{
    D3DLOCKED_RECT rect;
    if (fprt && (pass == FP_POINT || pass == FP_LINEAR)) {
        fp_image = (IDirect3DBaseTexture9 *)fp_rendered[format-D3DFMT_R16F];
        IDirect3DBaseTexture9_AddRef(fp_image);
        return TRUE;
    }
    if (pass == FP_VOLUME || bump_volume) {
        D3DPOOL pool = pass == FP_VERTEX && software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED;
        IDirect3DVolumeTexture9 *tex;
        TRY("Create FP volume", IDirect3DDevice9_CreateVolumeTexture(dev, 2, 2, 2, 1, 0,
                                                                   format, pool, &tex, NULL));
        fp_image = (IDirect3DBaseTexture9 *)tex;
        D3DLOCKED_BOX box;
        TRY("Lock FP volume", IDirect3DVolumeTexture9_LockBox(tex, 0, &box, NULL, 0));
        BOOL ok = box.RowPitch > 0 && box.RowPitch <= 0x1fffffff && box.SlicePitch >= 2*box.RowPitch &&
                  box.SlicePitch < 0x40000000;
        if (ok) ok = bump_volume ? bump_volume_rows(face, &box) :
                     fp_fill(format, box.pBits, box.RowPitch, 2, FALSE) &&
                     fp_fill(format, (BYTE *)box.pBits + box.SlicePitch, box.RowPitch, 2, TRUE);
        TRY("Unlock FP volume", IDirect3DVolumeTexture9_UnlockBox(tex, 0));
        return ok || fail("FP volume pitch");
    }
    if (pass == FP_CUBE || (bump_cube && pass == FP_VERTEX)) {
        D3DPOOL pool = pass == FP_VERTEX && software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED;
        IDirect3DCubeTexture9 *tex;
        TRY("Create FP cube", IDirect3DDevice9_CreateCubeTexture(dev, 2, 1, 0, format, pool, &tex, NULL));
        fp_image = (IDirect3DBaseTexture9 *)tex;
        for (unsigned i = 0; i < 6; ++i) {
            TRY("Lock FP cube", IDirect3DCubeTexture9_LockRect(tex, i, 0, &rect, NULL, 0));
            BOOL ok = bump_cube ? vertex_channel_rows(face, &rect, i == face % 6) :
                                   fp_fill(format, rect.pBits, rect.Pitch, 2, i == face);
            TRY("Unlock FP cube", IDirect3DCubeTexture9_UnlockRect(tex, i, 0));
            if (!ok) return fail("FP cube pitch");
        }
        return TRUE;
    }
    BOOL discard = pass == FP_DYNAMIC;
    unsigned columns = pass == FP_WIDE || pass == FP_MIP ? 4096 : 2;
    D3DPOOL pool = pass == FP_VERTEX && software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED;
    IDirect3DTexture9 *tex;
    TRY("Create FP texture", IDirect3DDevice9_CreateTexture(dev, columns, 2, pass == FP_MIP ? 0 : 1,
          discard ? D3DUSAGE_DYNAMIC : 0,
          format, discard ? D3DPOOL_DEFAULT : pool, &tex, NULL));
    fp_image = (IDirect3DBaseTexture9 *)tex;
    if (pass == FP_MIP) {
        // The last two-texel level has a different address, row length
        // and height from the top level. Leave all other levels black.
        if (IDirect3DTexture9_GetLevelCount(tex) != 13) return fail("FP mip count");
        for (unsigned k = 0; k < 13; ++k) {
            TRY("Lock FP mip", IDirect3DTexture9_LockRect(tex, k, &rect, NULL, 0));
            BOOL ok = fp_rows(format, rect.pBits, rect.Pitch, columns >> k, k ? 1 : 2, k == 11, FALSE);
            TRY("Unlock FP mip", IDirect3DTexture9_UnlockRect(tex, k));
            if (!ok) return fail("FP mip pitch");
        }
        return TRUE;
    }
    TRY("Lock FP texture", IDirect3DTexture9_LockRect(tex, 0, &rect, NULL, discard ? D3DLOCK_DISCARD : 0));
    BOOL ok = (channel_vs || bump_vs) ? vertex_channel_rows(face, &rect, TRUE) :
                          fp_rows(format, rect.pBits, rect.Pitch, columns, 2, TRUE, pass == FP_SIGNED);
    TRY("Unlock FP texture", IDirect3DTexture9_UnlockRect(tex, 0));
    return ok || fail("FP texture pitch");
}

// Use the same scale and offset in both shader stages. Preserve the
// full two-bit alpha and magnify the low bits of the other channels.
static void fp_gain(D3DFORMAT format, unsigned pass, BOOL alpha, float *gain)
{
    if (channel_vs) {
        gain[0] = format == D3DFMT_L16 && !alpha ? 16384.f : 1.f;
        gain[1] = 0;
        return;
    }
    gain[0] = .25f;
    gain[1] = .375f;
    switch (format) {
    case D3DFMT_CxV8U8:
        gain[0] = gain[1] = .5f;
        break;
    case D3DFMT_A2W10V10U10: case D3DFMT_Q16W16V16U16:
        if (pass == FP_SIGNED) break;
        gain[0] = format == D3DFMT_A2W10V10U10 ? (alpha ? 1.f : 128.f) : 8192.f;
        gain[1] = format == D3DFMT_A2W10V10U10 && alpha ? 0.f : .5f;
        break;
    case D3DFMT_A2B10G10R10: case D3DFMT_A2R10G10B10:
        gain[0] = alpha ? 1.f : 256.f;
        gain[1] = 0;
        break;
    case D3DFMT_G16R16: case D3DFMT_A16B16G16R16:
        gain[0] = 16384.f;
        gain[1] = 0;
        break;
    default: break;
    }
}

// Coordinates on the lower row of a face, in D3D's +X to -Z order.
static void cube_direction(float *uvw, unsigned face, float u)
{
    float s = 2*u - 1, sign = face&1 ? -1.f : 1.f;
    uvw[0] = face < 2 ? sign : face < 4 ? s : sign*s;
    uvw[1] = face/2 == 1 ? sign : -.5f;
    uvw[2] = face < 2 ? -sign*s : face < 4 ? sign*.5f : sign;
}

// Sample the same two texels with vs_3_0 at each corner. In software VP
// the Direct3D runtime reads scratch textures and supplies the colours.
static IDirect3DVertexShader9 *fp_vs[2];
static BOOL fp_vertex(unsigned pass)
{
    const DWORD sampler = D3DVERTEXTEXTURESAMPLER0;
    if (!vs30_bind_color()) return FALSE;
    BOOL linear = pass == FP_VERTEX_LINEAR;
    unsigned rows = norm_vs ? lookup_rows() : 6;
    if (norm_vs) {
        DWORD mode = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        TRY("VS min filter", IDirect3DDevice9_SetSamplerState(dev, sampler, D3DSAMP_MINFILTER, mode));
        TRY("VS mag filter", IDirect3DDevice9_SetSamplerState(dev, sampler, D3DSAMP_MAGFILTER, mode));
    }
    for (unsigned i = 0; i < rows; ++i) {
        D3DFORMAT format = norm_vs ? normalized_channel(i)->format : D3DFMT_R16F + i;
        if (!fp_upload(format, FP_VERTEX, i)) return FALSE;
        TRY("FP VS texture", IDirect3DDevice9_SetTexture(dev, sampler, fp_image));
        for (unsigned col = 0; col < 4; ++col) {
            unsigned alpha = col >> 1;
            if (!fp_vs[alpha]) {
                const DWORD code[] = {
                    D3DVS_VERSION(3,0),
                    0x0200001f,0x80000000,0x900f0000,
                    0x0200001f,0x80000000,0xe00f0009,
                    0x0200001f,0x8000000a,0xe00f0007,
                    0x0200001f,bump_volume ? 0xa0000000 : bump_cube ? 0x98000000 : 0x90000000,0xa00f0800,
                    0x02000001,0xe00f0009,0x90e40000,
                    0x0300005f,0x800f0000,0xa0e4000a,0xa0e40800, // texldl r0, c10, s0
                    0x04000004,0xe00f0007,alpha ? 0x80ff0000 : 0x80e40000,0xa000000b,0xa055000b,
                    D3DVS_END()
                };
                TRY("FP VS create", IDirect3DDevice9_CreateVertexShader(dev, code, &fp_vs[alpha]));
            }
            float constants[8] = {linear ? .5f : col & 1 ? .75f : .25f, .75f};
            if (bump_cube) cube_direction(constants, i % 6, constants[0]);
            if (bump_volume) {
                constants[2] = constants[0];
                constants[0] = .75f;
            }
            fp_gain(format, pass, alpha, constants + 4);
            TRY("FP VS bind", IDirect3DDevice9_SetVertexShader(dev, fp_vs[alpha]));
            TRY("FP VS parameters", IDirect3DDevice9_SetVertexShaderConstantF(dev, 10, constants, 2));
            float quad[4][4];
            for (unsigned j = 0; j < 4; ++j) {
                unsigned row = ((i + (j >> 1))*SIDE + rows-1) / rows;
                quad[j][0] = (64.f*(col + (j&1)) - SIDE - 1.f) / width;
                quad[j][1] = (SIDE + 1.f - 2.f*row) / height;
                quad[j][2] = .25f;
                quad[j][3] = 1;
            }
            TRY("FP VS draw", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, 16));
        }
        TRY("FP VS detach", IDirect3DDevice9_SetTexture(dev, sampler, NULL));
        fp_release();
    }
    TRY("FP VS reset", IDirect3DDevice9_SetVertexShader(dev, NULL));
    TRY("FP PS reset", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}

static BOOL draw_fp(unsigned pass)
{
    if (pass == FP_VERTEX || pass == FP_VERTEX_LINEAR) return fp_vertex(pass);
    BOOL linear = pass == FP_LINEAR;
    unsigned filter = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    unsigned rows = (bump_cube || bump_volume) ? lookup_rows() : unorm || snorm || cxv8u8 ? channel_count() : pass == FP_SIGNED ? 2 : 6;
    unsigned kind = pass == FP_CUBE ? 1 : (pass == FP_VOLUME || bump_volume) ? 2 : 0;
    typedef struct { float x, y, z, rhw, uvw[3]; } Vertex;
    TRY("FP layout", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0)));
    if (pass == FP_MIP) {
        TRY("FP mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
        TRY("FP finest", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, 11));
    }
    TRY("FP mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, filter));
    TRY("FP min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, filter));
    for (unsigned i = 0; i < rows; ++i) {
        D3DFORMAT format = (bump_cube || bump_volume) ? normalized_channel(i)->format :
                           unorm || snorm || cxv8u8 ? selected_channels()[i].format :
                           pass == FP_SIGNED ? (i ? D3DFMT_V16U16 : D3DFMT_V8U8) : D3DFMT_R16F + i;
        if (!fp_upload(format, pass, i)) return FALSE;
        TRY("FP sampler", IDirect3DDevice9_SetTexture(dev, 0, fp_image));
        for (unsigned alpha = 0; alpha < 2; ++alpha) {
            if (cxv8u8 || snorm || unorm) {
                float gain[4] = {0};
                fp_gain(format, pass, alpha, gain);
                TRY("Normalized gain", IDirect3DDevice9_SetPixelShaderConstantF(dev, 1, gain, 1));
            }
            if (!fp_reader[2*kind+alpha]) {
                // c0 maps signed/float samples to the display range.
                // c1 magnifies the low bits. The 2-bit alpha bypasses this gain.
                const DWORD scale = unorm || snorm || cxv8u8 ? 1u : 0u;
                const DWORD code[] = {
                    D3DPS_VERSION(2, 0),
                    0x0200001f, 0x80000000, 0xb00f0000, // dcl t0
                    0x0200001f, kind == 1 ? 0x98000000 : kind == 2 ? 0xa0000000 : 0x90000000, 0xa00f0800,
                    0x05000051, 0xa00f0000, 0x3e800000, 0x3ec00000, 0, 0,
                    0x03000042, 0x800f0000, 0xb0e40000, 0xa0e40800, // texld r0, t0, s0
                    // ps_2_0 requires an unmodified source on the final MOV to oC0.
                    0x04000004, 0x800f0001, alpha ? 0x80ff0000 : 0x80e40000,
                    0xa0000000 + scale, 0xa0550000 + scale,
                    0x02000001, 0x800f0800, 0x80e40001, D3DPS_END()
                };
                TRY("Create FP reader", IDirect3DDevice9_CreatePixelShader(dev, code, &fp_reader[2*kind+alpha]));
            }
            TRY("FP reader", IDirect3DDevice9_SetPixelShader(dev, fp_reader[2*kind+alpha]));
            Vertex v[4];
            for (unsigned j = 0; j < 4; ++j) {
                unsigned row = ((i + (j >> 1))*SIDE + rows - 1) / rows;
                float x = (width-SIDE)/2.f + 64*(alpha + (j&1)) - .5f;
                float y = (height-SIDE)/2.f + row - .5f;
                float u = linear ? .5f : (float)(j&1);
                if (pass == FP_WIDE) u = (4094.f + 2.f*u) / 4096.f;
                v[j] = (Vertex){x,y,.5f,1,{u,.75f,.75f}};
                if (pass == FP_CUBE) cube_direction(v[j].uvw, i % 6, u);
                if (bump_volume) {
                    v[j].uvw[0] = .75f;
                    v[j].uvw[2] = u;
                }
            }
            TRY("FP strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
        }
        TRY("FP detach", IDirect3DDevice9_SetTexture(dev, 0, NULL));
        fp_release();
    }
    TRY("FP reset", IDirect3DDevice9_SetPixelShader(dev, NULL));
    if (pass == FP_MIP) {
        TRY("FP finest reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, 0));
        TRY("FP mip reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    }
    TRY("FP mag reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    TRY("FP min reset", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    return TRUE;
}
