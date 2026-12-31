/* Wireframe, point and solid fill in one scene. The values tested
 * here are independent of the Mac triangle and line rasterizers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL polygon_test;
static BOOL polygon_scene(void)
{
    // The closer counter-clockwise copy must be culled before expansion.
    static const LineVertex triangle[] = {
        {20,20,.50f,1,0xffff0000}, {52,20,.50f,1,0xffff0000}, {20,52,.50f,1,0xffff0000},
        {20,20,.25f,1,0xff00ff00}, {20,52,.25f,1,0xff00ff00}, {52,20,.25f,1,0xff00ff00}
    };
    static const LineVertex square[] = {
        {60,20,.25f,1,0xff00ffff}, {92,20,.25f,1,0xff00ffff},
        {60,52,.25f,1,0xff00ffff}, {92,52,.25f,1,0xff00ffff}
    };
    static const WORD indices[] = {0,1,2,3};
    static const LineVertex fan[] = {
        {104,20,.25f,1,0xffffff00}, {132,20,.25f,1,0xffffff00},
        {132,44,.25f,1,0xffffff00}, {104,44,.25f,1,0xffffff00}
    };
    static const LineVertex solid[] = {
        {20,61,.25f,1,0xffffffff}, {136,61,.25f,1,0xffffffff},
        {20,73,.25f,1,0xffffffff}, {136,73,.25f,1,0xffffffff}
    };
    TRY("Polygon cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_CCW));
    TRY("Wireframe", dev->lpVtbl->SetRenderState(dev, D3DRS_FILLMODE, D3DFILL_WIREFRAME));
    TRY("Wireframe list", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLELIST, 2, triangle, sizeof *triangle));
    TRY("Indexed wire strip", dev->lpVtbl->DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 0, 4, 2,
        indices, D3DFMT_INDEX16, square, sizeof *square));
    TRY("Point fill", dev->lpVtbl->SetRenderState(dev, D3DRS_FILLMODE, D3DFILL_POINT));
    TRY("Three pixel points", dev->lpVtbl->SetRenderState(dev, D3DRS_POINTSIZE, 0x40400000));
    TRY("Point fan", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLEFAN, 2, fan, sizeof *fan));
    TRY("Restore point size", dev->lpVtbl->SetRenderState(dev, D3DRS_POINTSIZE, 0x3f800000));
    TRY("Solid fill", dev->lpVtbl->SetRenderState(dev, D3DRS_FILLMODE, D3DFILL_SOLID));
    TRY("Solid strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, solid, sizeof *solid));
#if DIRECT3D_VERSION >= 0x0900
    // VFACE is evaluated on the original triangle. Neither the wire
    // strip nor a point's two generated triangles may change the sign.
    TRY("Both faces", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    for (unsigned dots=0; dots<2; ++dots) {
        static const unsigned x[] = {106,116,106, 130,120,130};
        float v[6][4];
        for (unsigned i=0; i<6; ++i) {
            unsigned y = dots ? (i%3 == 2 ? 58 : 53) : (i%3 == 2 ? 38 : 28);
            v[i][0] = (2.f*x[i] - width) / width;
            v[i][1] = (height - 2.f*y) / height;
            v[i][2] = .25f;
            v[i][3] = 1.f;
        }
        TRY("VFACE fill", IDirect3DDevice9_SetRenderState(dev,D3DRS_FILLMODE,
            dots ? D3DFILL_POINT : D3DFILL_WIREFRAME));
        if (!draw_ps30(PS30_FACE, v)) return FALSE;
    }
    TRY("Restore solid", IDirect3DDevice9_SetRenderState(dev,D3DRS_FILLMODE,D3DFILL_SOLID));
    TRY("Restore FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE));
#endif
    return TRUE;
}

static DWORD polygon_rgb(unsigned x, unsigned y)
{
    if (x>=20 && x<=52 && y>=20 && y<=52 && (x==20 || y==20 || x+y==72)) return 0xff0000;
    if (x>=60 && x<=92 && y>=20 && y<=52 &&
        (x==60 || x==92 || y==20 || y==52 || x+y==112)) return 0x00ffff;
    if (((x>=103 && x<=105) || (x>=131 && x<=133)) &&
        ((y>=19 && y<=21) || (y>=43 && y<=45))) return 0xffff00;
    if (x>=20 && x<136 && y>=61 && y<73) return 0xffffff;
#if DIRECT3D_VERSION >= 0x0900
    if (y>=28 && y<=38) {
        if (x>=106 && x<=116 && (x==106 || y==28 || x+y==144)) return 0xffffff;
        if (x>=120 && x<=130 && (x==130 || y==28 || x-y==92)) return 0xff0000;
    }
    if ((x==106 && (y==53 || y==58)) || (x==116 && y==53)) return 0xffffff;
    if ((x==130 && (y==53 || y==58)) || (x==120 && y==53)) return 0xff0000;
#endif
    return 0;
}
