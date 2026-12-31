// Optional runtime shader compiler probe. No D3DX import in the PE,
// no system changes, and no compiler dependency on the other paths.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexDeclaration9 *hlsl_decl;
static IDirect3DVertexShader9 *hlsl_vs;
static IDirect3DPixelShader9 *hlsl_ps[4];
static HMODULE hlsl_module;

static void release_hlsl(void)
{
    if (hlsl_decl) IDirect3DVertexDeclaration9_Release(hlsl_decl);
    if (hlsl_vs) IDirect3DVertexShader9_Release(hlsl_vs);
    for (unsigned i=0; i<4; ++i) if (hlsl_ps[i]) IDirect3DPixelShader9_Release(hlsl_ps[i]);
    if (hlsl_module) FreeLibrary(hlsl_module);
}

static DWORD hlsl_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned u = x >= SIDE/2, v = y >= SIDE/2;
    if (pass == HLSL_TEXTURE) {
        static const DWORD rgb[4] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
        return rgb[2*v+u];
    }
    if (pass == HLSL_LOOP) return (!v << 16 | !u << 8 | 1) * 255;
    int dx = 2*(int)x+1-SIDE, dy = 2*(int)y+1-SIDE;
    // A unit normal made from (dx,dy,128) has N.L > .8 inside r=96.
    unsigned blue = pass == HLSL_LIGHT ? dx*dx+dy*dy < 96*96 : pass == HLSL_POS;
    return (u << 16 | v << 8 | blue) * 255;
}

static BOOL hlsl_build(const char *source, unsigned index)
{
    // D3DX9_42 is available on the February 2010 runtime for Windows 2000.
    if (!hlsl_module) {
        char path[MAX_PATH+20];
        unsigned len = GetSystemDirectoryA(path, MAX_PATH);
        if (!len || len >= MAX_PATH) return fail("D3DX system directory");
        lstrcatA(path,"\\d3dx9_42.dll");
        hlsl_module = LoadLibraryA(path);
    }
    __typeof__(&D3DXCompileShader) compile = hlsl_module ?
        (__typeof__(&D3DXCompileShader))(void *)GetProcAddress(hlsl_module,"D3DXCompileShader") : NULL;
    if (!compile) return fail("D3DX9_42 compiler unavailable");
    ID3DXBuffer *code = NULL;
    BOOL vs = index == 4;
    operation = vs ? "Compile vs_3_0" : "Compile ps_3_0";
    hr = compile(source, lstrlenA(source), NULL, NULL, "main", vs ? "vs_3_0" : "ps_3_0",
                 0, &code, NULL, NULL);
    if (SUCCEEDED(hr) && code) {
        const DWORD *tokens = ID3DXBuffer_GetBufferPointer(code);
        operation = vs ? "Create HLSL VS" : "Create HLSL PS";
        hr = vs ? IDirect3DDevice9_CreateVertexShader(dev,tokens,&hlsl_vs) :
                  IDirect3DDevice9_CreatePixelShader(dev,tokens,&hlsl_ps[index]);
    } else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (code) ID3DXBuffer_Release(code);
    return SUCCEEDED(hr);
}

static BOOL draw_hlsl(unsigned pass)
{
    static const char vertex[] =
        "float4x4 clipMatrix : register(c170);\n"
        "void main(float4 pos:POSITION,float2 t:TEXCOORD0,out float4 hp:POSITION,"
        " out float2 tex:TEXCOORD3,out float3 dir:TEXCOORD6){\n"
        " hp=mul(pos,clipMatrix);tex=t;dir=float3(t*2-1,1);}\n";
    static const char *const pixel[] = {
        "float4 light:register(c223);\n"
        "float4 main(float3 dir:TEXCOORD6):COLOR{float3 n=normalize(dir);\n"
        " return float4(n.x>0,n.y>0,dot(n,light.xyz)>light.w,1);}\n",
        "sampler2D image:register(s11);\n"
        "float4 main(float2 t:TEXCOORD3):COLOR{return tex2Dgrad(image,t,ddx(t),ddy(t));}\n",
        "float4 mid:register(c223);\n"
        "float4 main(float2 pos:VPOS,float face:VFACE):COLOR{\n"
        " return float4(pos.x>=mid.x,pos.y>=mid.y,face>0,1);}\n",
        "float4 limit:register(c223);\n"
        "float4 main(float2 t:TEXCOORD3):COLOR{\n"
        " [loop]for(int j=0;j<limit.x;++j) t=1-t.yx;\n"
        " return float4(t.x>.5,t.y>.5,1,1);}\n"
    };
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        {0,16,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},
        D3DDECL_END()
    };
    unsigned k = pass == HLSL_LOOP ? 3 : pass == HLSL_REVERSE ? 2 : pass-HLSL_LIGHT;
    if (!hlsl_decl) TRY("HLSL layout", IDirect3DDevice9_CreateVertexDeclaration(dev,elements,&hlsl_decl));
    if (!hlsl_vs && !hlsl_build(vertex,4)) return FALSE;
    if (!hlsl_ps[k] && !hlsl_build(pixel[k],k)) return FALSE;
    TRY("HLSL input", IDirect3DDevice9_SetVertexDeclaration(dev,hlsl_decl));
    TRY("HLSL vertex", IDirect3DDevice9_SetVertexShader(dev,hlsl_vs));
    TRY("HLSL pixel", IDirect3DDevice9_SetPixelShader(dev,hlsl_ps[k]));
    const float matrix[] = {1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float param[] = {k == 3 ? 5.f : k == 2 ? width*.5f : 0,k == 2 ? height*.5f : 0,1,.8f};
    TRY("HLSL matrix", IDirect3DDevice9_SetVertexShaderConstantF(dev,170,matrix,4));
    TRY("HLSL parameters", IDirect3DDevice9_SetPixelShaderConstantF(dev,223,param,1));
    if (k == 1) TRY("HLSL image", IDirect3DDevice9_SetTexture(dev,11,(IDirect3DBaseTexture9 *)texture));
    float quad[4][6];
    for (unsigned i=0; i<4; ++i) {
        unsigned j = pass == HLSL_REVERSE ? i ^ 1 : i;
        quad[i][0] = ((j & 1 ? SIDE : -SIDE) - 1.f) / width;
        quad[i][1] = ((j & 2 ? -SIDE : SIDE) + 1.f) / height;
        quad[i][2] = .25f;
        quad[i][3] = 1.f;
        quad[i][4] = (float)(j & 1);
        quad[i][5] = (float)(j >> 1);
    }
    TRY("HLSL draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,quad,24));
    if (k == 1) TRY("HLSL detach", IDirect3DDevice9_SetTexture(dev,11,NULL));
    TRY("HLSL reset VS", IDirect3DDevice9_SetVertexShader(dev,NULL));
    TRY("HLSL reset PS", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return TRUE;
}
