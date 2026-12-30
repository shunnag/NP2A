/* RSDX7: Windows 2000 DirectX 7 vertex buffers, lit by the system RGB
 * device, rasterised on the virtual Voodoo2 through the RS3D driver.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "dx7.h"

int _fltused = 0;
enum { MERIDIANS = 16, LATITUDES = 12, ROCKS = 18,
       N = (LATITUDES + 1) * MERIDIANS + 6*ROCKS,
       FACES = (LATITUDES - 1) * MERIDIANS * 2 + 8*ROCKS };
_Static_assert(FACES <= RS3D_MAX_TRIANGLES, "command limit");
static RSObjectVertex vertices[N];
static WORD index_list[3*FACES];
static unsigned index_count;
static RS3DScene frame;

static void face(WORD a, WORD b, WORD c)
{
    index_list[index_count++] = a;
    index_list[index_count++] = b;
    index_list[index_count++] = c;
}

static void rotate(float *x, float *y, float c, float s)
{
    float old = *x;
    *x = old*c - *y*s;
    *y = old*s + *y*c;
}

static void build(void)
{
    static const DWORD bands[LATITUDES+1] = {
        0xfffff3c6,0xffffd47c,0xffff8f44,0xffffbc76,0xfffff0a0,0xffe66b42,
        0xffff9356,0xffffd883,0xfffff1bd,0xffe66642,0xffd24c54,0xffef964a,0xffffce84
    };
    float r = 0, y = -1;
    for (unsigned i = 0; i <= LATITUDES; ++i) {
        float x = r, z = 0;
        if (i == LATITUDES) x = 0;
        for (unsigned j = 0; j < MERIDIANS; ++j) {
            unsigned a = i*MERIDIANS+j, b = i*MERIDIANS+(j+1)%MERIDIANS;
            vertices[a] = (RSObjectVertex){x,y,z, x,y,z, bands[i]};
            if (i < LATITUDES) {
                if (i) face(a,b,b+MERIDIANS);
                if (i+1 < LATITUDES) face(a,b+MERIDIANS,a+MERIDIANS);
            }
            rotate(&x,&z,.92387953f,.38268343f);
        }
        rotate(&r,&y,.96592583f,.25881905f);
    }
    float x = 1, z = 0;
    for (unsigned j = 0; j < ROCKS; ++j) {
        unsigned a = MERIDIANS*(LATITUDES+1) + j*6;
        static const float points[6][3] = {{0,1,0},{0,-1,0},{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
        DWORD color = j%3 == 2 ? 0xffbba6ff : j%3 ? 0xff5acaff : 0xff93fff0;
        for (unsigned i = 0; i < 6; ++i) {
            float u = points[i][0], v = points[i][1], w = points[i][2];
            vertices[a+i] = (RSObjectVertex){1.94f*x + .19f*u, .25f*v, 1.94f*z + .19f*w,
                                            u,v,w, color};
        }
        for (unsigned i = 0; i < 4; ++i) {
            unsigned p = a+2+i, q = a+2+(i+1)%4;
            face(a,p,q);
            face(a+1,q,p);
        }
        rotate(&x,&z,.93969262f,.34202014f);
    }
    frame.background = 0x081023;
}

#define TRY_DX(expr) do { HRESULT hr = (expr); if (FAILED(hr)) return hr; } while (0)
static HRESULT camera(IDirect3DDevice7 *device)
{
    D3DMATRIX view = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,5.8f,1};
    D3DMATRIX proj = {1.725f,0,0,0, 0,2.3f,0,0, 0,0,1.1f,1, 0,0,-1.1f,0};
    TRY_DX(IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_VIEW, &view));
    TRY_DX(IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &proj));
    D3DMATERIAL7 m = {0};
    m.diffuse = m.ambient = (D3DCOLORVALUE){{1},{1},{1},{1}};
    TRY_DX(IDirect3DDevice7_SetMaterial(device,&m));
    TRY_DX(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, TRUE));
    TRY_DX(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_COLORVERTEX, TRUE));
    TRY_DX(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_AMBIENT, 0x00302c44));
    TRY_DX(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_AMBIENTMATERIALSOURCE, D3DMCS_COLOR1));
    TRY_DX(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1));
    D3DLIGHT7 light = {0};
    light.dltType = D3DLIGHT_DIRECTIONAL;
    light.dcvDiffuse = (D3DCOLORVALUE){{1},{.97f},{.9f},{1}};
    light.dvDirection.x = .50f;
    light.dvDirection.y = -.65f;
    light.dvDirection.z = .57f;
    TRY_DX(IDirect3DDevice7_SetLight(device, 0, &light));
    TRY_DX(IDirect3DDevice7_LightEnable(device, 0, TRUE));
    light.dcvDiffuse = (D3DCOLORVALUE){{.4f},{.6f},{1},{1}};
    light.dvDirection.x = -.86f;
    light.dvDirection.y = .14f;
    light.dvDirection.z = -.49f;
    TRY_DX(IDirect3DDevice7_SetLight(device, 1, &light));
    TRY_DX(IDirect3DDevice7_LightEnable(device, 1, TRUE));
    return D3D_OK;
}

static HRESULT animate(RSDirect3D *dx, RS3D *display)
{
    build();
    if (index_count != 3*FACES) return E_FAIL;
    TRY_DX(camera(dx->device));
    DWORD start = GetTickCount();
    float c = 1, s = 0, u = 1, v = 0;
    for (unsigned i = 0; i < 240; ++i) {
        if (GetTickCount() - start > 18000 || (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) break;
        D3DMATRIX world = {c,0,-s,0, 0,1,0,0, s,0,c,0, 0,0,0,1};
        // Precess the orbit, retaining unit length for the normals.
        float tilt = .40f + .23f*u;
        float h = 1 - .5f*tilt*tilt - .125f*tilt*tilt*tilt*tilt;
        float roll = -.38f + .24f*v;
        float k = 1 - .5f*roll*roll - .125f*roll*roll*roll*roll;
        rotate(&world._12, &world._13, h, tilt);
        rotate(&world._22, &world._23, h, tilt);
        rotate(&world._32, &world._33, h, tilt);
        rotate(&world._11, &world._12, k, roll);
        rotate(&world._21, &world._22, k, roll);
        rotate(&world._31, &world._32, k, roll);
        TRY_DX(IDirect3DDevice7_SetTransform(dx->device, D3DTRANSFORMSTATE_WORLD, &world));
        TRY_DX(rs_dx7_transform(dx, vertices, N, index_list, FACES, &frame));
        if (!rs3d_draw(display,&frame)) {
            DWORD error = GetLastError();
            return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
        }
        rotate(&c,&s,.99965732f,.02617695f);
        rotate(&u,&v,.99950656f,.03141076f);
    }
    return D3D_OK;
}

void start(void)
{
    RS3D d = {0};
    RSDirect3D dx = {0};
    if (!rs3d_open(&d)) {
        MessageBoxA(NULL, "Install RS3D.INF for every NP2A-RS Voodoo2 board first.",
                    "RS3D + DirectX 7", MB_ICONINFORMATION);
        ExitProcess(1);
    }
    unsigned w = d.count > 1 ? 1024 : 800, h = d.count > 1 ? 768 : 600;
    HRESULT hr = rs_dx7_open(&dx, w, h, N);
    if (SUCCEEDED(hr)) hr = rs3d_mode(&d,w,h) ? animate(&dx,&d) : E_FAIL;
    if (SUCCEEDED(hr)) Sleep(40); // allow scanout of the last flip
    rs3d_close(&d);
    rs_dx7_close(&dx);
    if (FAILED(hr)) {
        char text[112];
        wsprintfA(text, "Could not complete the Direct3D 7 / RS3D demonstration (0x%08lX).", (DWORD)hr);
        MessageBoxA(NULL, text, "RS3D + DirectX 7", MB_ICONERROR);
    }
    ExitProcess(hr);
}
