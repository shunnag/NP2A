// Standalone vs_1_1 probe for the Windows 2000 DX8 runtime. The exact
// same application can run against the runtime's software pipeline.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL programmable;
static DWORD vs_handle;

static BOOL setup_program(IDirect3D8 *api)
{
    D3DCAPS8 caps;
    TRY("Vertex caps", IDirect3D8_GetDeviceCaps(api, 0, D3DDEVTYPE_HAL, &caps));
    if (!software && (caps.VertexShaderVersion < D3DVS_VERSION(1, 1) ||
                      caps.MaxVertexShaderConst < 6)) {
        operation = "Vertex Shader 1.1 caps";
        hr = D3DERR_NOTAVAILABLE;
        return FALSE;
    }
    static const DWORD decl[] = {
        D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3),
        D3DVSD_REG(1, D3DVSDT_FLOAT3), D3DVSD_REG(2, D3DVSDT_FLOAT2), D3DVSD_END()
    };
    // Position uses a clip matrix, diffuse a normal/light dot product.
    // Only the output of this program yields the expected tiles. The FVF
    // pipeline remains at its default identity transforms.
    static const DWORD code[] = {
        D3DVS_VERSION(1,1),
        D3DSIO_M4x4, 0xc00f0000, 0x90e40000, 0xa0e40000, // m4x4 oPos, v0, c0
        D3DSIO_DP3,  0x800f0000, 0x90e40001, 0xa0e40004, // dp3 r0, v1, c4
        D3DSIO_MUL,  0xd00f0000, 0x80e40000, 0xa0e40005, // mul oD0, r0, c5
        D3DSIO_MOV,  0xe0030000, 0x90e40002,             // mov oT0.xy, v2
        D3DVS_END()
    };
    TRY("CreateVertexShader", IDirect3DDevice8_CreateVertexShader(dev, decl, code, &vs_handle,
        software ? D3DUSAGE_SOFTWAREPROCESSING : 0));
    TRY("SetVertexShader", IDirect3DDevice8_SetVertexShader(dev, vs_handle));
    static float projection[5][4] = {
        {1,0,0,-1}, {0,1,0,1}, {0,0,1,0}, {0,0,0,1}, {0,0,-1,0}
    };
    projection[0][0] = 2.f / (float)width;
    projection[1][1] = -2.f / (float)height;
    TRY("VS projection", IDirect3DDevice8_SetVertexShaderConstant(dev, 0, projection, 5));
    return TRUE;
}

static BOOL set_lamp(unsigned level)
{
    float tint[4] = {1, 1, level == 2 ? 0 : 1, 1};
    TRY("VS light", IDirect3DDevice8_SetVertexShaderConstant(dev, 5, tint, 1));
    return TRUE;
}
