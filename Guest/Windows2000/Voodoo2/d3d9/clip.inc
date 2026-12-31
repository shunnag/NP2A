// Six simultaneous user clip planes in world and shader output space.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *clip_vs;
static IDirect3DPixelShader9 *clip_ps;

static DWORD clip_color(unsigned pass, unsigned x, unsigned y)
{
    // D3D9 pixel centres have integer coordinates. Every cut falls
    // halfway between centres, independent of resolution or format.
    if (pass != CLIP_OFF && (x < 20 || x >= 110 || y < 24 || y >= 100 ||
                             x + y < 64 || x + y >= 192)) return 0x203040;
    return pass == CLIP_WORLD ? 0xffff : pass == CLIP_SHADER ? 0xff00ff : 0xffff00;
}

static BOOL draw_clip(unsigned pass)
{
    static const D3DMATRIX identity = {.m = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    static const DWORD vertex[] = {
        D3DVS_VERSION(1, 1),
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_POSITION, 0x900f0000,
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_COLOR,    0x900f0001,
        // vs_1_1 can read only one distinct constant register per instruction.
        D3DSIO_MUL, 0x800f0000, 0x90e40000, 0xa0e40000,             // mul r0, v0, c0
        D3DSIO_ADD, 0xc00f0000, 0x80e40000, 0xa0e40001,             // add oPos, r0, c1
        D3DSIO_MOV, 0xd00f0000, 0x90e40001,                         // mov oD0, v1
        D3DVS_END()
    };
    static const DWORD pixel[] = {
        D3DPS_VERSION(1, 1), D3DSIO_MOV, 0x800f0000, 0x90e40000, D3DPS_END()
    };
    static const float constants[] = {2, 2, 2, 2, .5f, 0, 0, 0};
    BOOL shader = pass == CLIP_SHADER;
    D3DVIEWPORT9 full = {0, 0, width, height, 0, 1};
    D3DVIEWPORT9 area = {(width-SIDE)/2, (height-SIDE)/2, SIDE, SIDE, 0, 1};
    TRY("Clip viewport", IDirect3DDevice9_SetViewport(dev, &area));
    TRY("Clip FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZ | D3DFVF_DIFFUSE));
    TRY("Clip untextured", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    // Fixed T&L translates the model in world space and undoes that
    // translation in the view. The shader emits a different w (=2)
    // and maps a shifted input quad onto the same viewport.
    float dx = shader ? 0 : .5f, dy = shader ? 0 : -.25f;
    D3DMATRIX world = identity, view = identity;
    world.m[3][0] = dx;
    world.m[3][1] = dy;
    view.m[3][0] = -dx;
    view.m[3][1] = -dy;
    TRY("Clip world", IDirect3DDevice9_SetTransform(dev, D3DTS_WORLD, &world));
    TRY("Clip view", IDirect3DDevice9_SetTransform(dev, D3DTS_VIEW, &view));
    if (shader) {
        if (!clip_vs) TRY("Clip VS", IDirect3DDevice9_CreateVertexShader(dev, vertex, &clip_vs));
        if (!clip_ps) TRY("Clip PS", IDirect3DDevice9_CreatePixelShader(dev, pixel, &clip_ps));
        TRY("Bind clip VS", IDirect3DDevice9_SetVertexShader(dev, clip_vs));
        TRY("Bind clip PS", IDirect3DDevice9_SetPixelShader(dev, clip_ps));
        TRY("Clip constants", IDirect3DDevice9_SetVertexShaderConstantF(dev, 0, constants, 2));
    }
    const float plane[6][4] = {
        {1,0,0,44.5f/64-dx}, {-1,0,0,45.5f/64+dx},
        {0,-1,0,40.5f/64+dy}, {0,1,0,35.5f/64-dy},
        {1,-1,0,64.5f/64-dx+dy}, {-1,1,1,63.5f/64+dx-dy-.5f}
    };
    if (pass == CLIP_WORLD) TRY("Record planes", IDirect3DDevice9_BeginStateBlock(dev));
    for (unsigned i = 0; i < 6; ++i)
        TRY("Set plane", IDirect3DDevice9_SetClipPlane(dev, i, plane[i]));
    TRY("Enable planes", IDirect3DDevice9_SetRenderState(dev, D3DRS_CLIPPLANEENABLE, 63));
    if (pass == CLIP_WORLD) {
        static const float reject[] = {1, 0, 0, -4};
        TRY("End planes", IDirect3DDevice9_EndStateBlock(dev, &clip));
        TRY("Change plane", IDirect3DDevice9_SetClipPlane(dev, 0, reject));
        TRY("Apply planes", IDirect3DStateBlock9_Apply(clip));
    }
    TRY("Clip switch", IDirect3DDevice9_SetRenderState(dev, D3DRS_CLIPPING, pass != CLIP_OFF));
    struct { float x, y, z; DWORD color; } v[4];
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = (i & 1 ? 1.f : -1.f) - (shader ? .25f : 0);
        v[i].y = i & 2 ? -1.f : 1.f;
        v[i].z = .5f;
        v[i].color = 0xff000000 | clip_color(pass, 64, 64);
    }
    TRY("Draw clip strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]));
    TRY("Disable planes", IDirect3DDevice9_SetRenderState(dev, D3DRS_CLIPPLANEENABLE, 0));
    TRY("Restore clipping", IDirect3DDevice9_SetRenderState(dev, D3DRS_CLIPPING, TRUE));
    TRY("Unbind clip VS", IDirect3DDevice9_SetVertexShader(dev, NULL));
    TRY("Unbind clip PS", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Restore world", IDirect3DDevice9_SetTransform(dev, D3DTS_WORLD, &identity));
    TRY("Restore view", IDirect3DDevice9_SetTransform(dev, D3DTS_VIEW, &identity));
    TRY("Restore viewport", IDirect3DDevice9_SetViewport(dev, &full));
    return TRUE;
}
