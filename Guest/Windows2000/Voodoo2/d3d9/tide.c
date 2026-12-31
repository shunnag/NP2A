/* Tide: interactive Direct3D 9.0c test for the Windows 2000 HAL.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include "coast.inc"

int _fltused;
static HWND window;
static IDirect3D9 *api;
static IDirect3DDevice9 *dev;
static IDirect3DVertexDeclaration9 *layout;
static IDirect3DVertexBuffer9 *grid;
static IDirect3DIndexBuffer9 *faces;
static IDirect3DTexture9 *wave, *slope, *coastline;
static IDirect3DVertexShader9 *vertex[2];
static IDirect3DPixelShader9 *pixel[5];
static __typeof__(&D3DXCompileShader) compile;
static const char *stage;
static HRESULT hr;
static BOOL software, paused, dirty = TRUE, done, reset;
static unsigned mode = 1, ticks;

#define TRY(label, call) do { stage = label; hr = call; if (FAILED(hr)) return FALSE; } while (0)
#define SET(method, ...) TRY(#method, IDirect3DDevice9_##method(dev,__VA_ARGS__))

static HMODULE library(const char *name)
{
    char path[MAX_PATH + 32];
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (!len || len >= MAX_PATH) return NULL;
    lstrcatA(path, name);
    return LoadLibraryA(path);
}

static BOOL shader(const char *entry, unsigned slot, BOOL vs)
{
    static const char source[] = {
#embed "tide.hlsl"
    };
    ID3DXBuffer *code = NULL, *errors = NULL;
    stage = entry;
    hr = compile(source, sizeof(source), NULL, NULL, entry, vs ? "vs_3_0" : "ps_3_0",
                 0, &code, &errors, NULL);
    if (errors) {
        if (FAILED(hr)) MessageBoxA(window, ID3DXBuffer_GetBufferPointer(errors), entry, MB_ICONERROR);
        ID3DXBuffer_Release(errors);
    }
    if (SUCCEEDED(hr) && code) {
        const DWORD *tokens = ID3DXBuffer_GetBufferPointer(code);
        hr = vs ? IDirect3DDevice9_CreateVertexShader(dev, tokens, vertex + slot) :
                  IDirect3DDevice9_CreatePixelShader(dev, tokens, pixel + slot);
    } else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (code) ID3DXBuffer_Release(code);
    return SUCCEEDED(hr);
}

static BOOL texture(IDirect3DTexture9 **out, int w, int h, D3DPOOL pool)
{
    D3DLOCKED_RECT lock;
    SET(CreateTexture, w,h,1,0,D3DFMT_A8R8G8B8,pool,out,NULL);
    TRY("Lock texture", IDirect3DTexture9_LockRect(*out,0,&lock,NULL,0));
    for (int y=0; y<h; ++y) {
        DWORD *line = (DWORD *)((BYTE *)lock.pBits + y*lock.Pitch);
        for (int x=0; x<w; ++x)
            line[x] = w == TILE ? texel(x,y) : coast(x,y);
    }
    TRY("Unlock texture", IDirect3DTexture9_UnlockRect(*out,0));
    return TRUE;
}

enum { W = 640, H = 480, NX = 48, NY = 36, COUNT = (NX+1)*(NY+1), TRIS = NX*NY*2 };
typedef struct { float x, z; } Point;
static BOOL mesh(void)
{
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    DWORD usage = D3DUSAGE_WRITEONLY | (software ? D3DUSAGE_SOFTWAREPROCESSING : 0);
    SET(CreateVertexDeclaration, elements, &layout);
    SET(CreateVertexBuffer, COUNT*sizeof(Point),usage,0,D3DPOOL_MANAGED,&grid,NULL);
    SET(CreateIndexBuffer, TRIS*3*sizeof(WORD),usage,D3DFMT_INDEX16,D3DPOOL_MANAGED,&faces,NULL);
    Point *p;
    TRY("Lock grid", IDirect3DVertexBuffer9_Lock(grid,0,0,(void **)&p,0));
    for (int y=0; y<=NY; ++y) {
        // Equal steps in reciprocal depth keep the foreground well sampled.
        float z = 1.0f / (1.14f - y*(1.13f/NY));
        for (int x=0; x<=NX; ++x)
            *p++ = (Point){(x*(2.04f/NX)-1.02f)*z,z};
    }
    TRY("Unlock grid", IDirect3DVertexBuffer9_Unlock(grid));
    WORD *i;
    TRY("Lock indices", IDirect3DIndexBuffer9_Lock(faces,0,0,(void **)&i,0));
    for (int y=0; y<NY; ++y)
        for (int x=0; x<NX; ++x) {
            unsigned k = y*(NX+1) + x;
            *i++ = k; *i++ = k+NX+1; *i++ = k+1;
            *i++ = k+1; *i++ = k+NX+1; *i++ = k+NX+2;
        }
    TRY("Unlock indices", IDirect3DIndexBuffer9_Unlock(faces));
    return TRUE;
}

// Reset writes back to these fields. Supply the original window size
// on every attempt, even if a previous reset was interrupted.
static D3DPRESENT_PARAMETERS *presentation(void)
{
    static D3DPRESENT_PARAMETERS params;
    params.BackBufferWidth = W;
    params.BackBufferHeight = H;
    params.BackBufferFormat = D3DFMT_UNKNOWN;
    params.BackBufferCount = 1;
    params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    params.hDeviceWindow = window;
    params.Windowed = TRUE;
    params.EnableAutoDepthStencil = TRUE;
    params.AutoDepthStencilFormat = D3DFMT_D16;
    params.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    return &params;
}

static BOOL setup(void)
{
    HMODULE runtime = library("\\d3d9.dll"), d3dx = library("\\d3dx9_42.dll");
    __typeof__(&Direct3DCreate9) create = runtime ?
        (__typeof__(&Direct3DCreate9))(void *)GetProcAddress(runtime,"Direct3DCreate9") : NULL;
    compile = d3dx ? (__typeof__(compile))(void *)GetProcAddress(d3dx,"D3DXCompileShader") : NULL;
    if (!create || !(api = create(D3D_SDK_VERSION))) TRY("System d3d9.dll", D3DERR_NOTAVAILABLE);
    if (!compile) TRY("System d3dx9_42.dll", D3DERR_NOTAVAILABLE);

    D3DCAPS9 caps;
    D3DDISPLAYMODE display;
    TRY("Get caps", IDirect3D9_GetDeviceCaps(api,0,D3DDEVTYPE_HAL,&caps));
    TRY("Display", IDirect3D9_GetAdapterDisplayMode(api,0,&display));
    if (caps.PixelShaderVersion < D3DPS_VERSION(3,0)) TRY("ps_3_0", D3DERR_NOTAVAILABLE);
    if (!software) {
        if (caps.VertexShaderVersion < D3DVS_VERSION(3,0)) TRY("vs_3_0", D3DERR_NOTAVAILABLE);
        TRY("Vertex textures", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,display.Format,
            D3DUSAGE_QUERY_VERTEXTEXTURE,D3DRTYPE_TEXTURE,D3DFMT_A8R8G8B8));
    }
    TRY("Create HAL", IDirect3D9_CreateDevice(api,0,D3DDEVTYPE_HAL,window,
        software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING,
        presentation(),&dev));
    make_field();
    return shader("skyVS",0,TRUE) && shader("seaVS",1,TRUE) && shader("skyPS",0,FALSE) &&
           shader("seaPS",1,FALSE) && shader("heightPS",2,FALSE) &&
           shader("normalPS",3,FALSE) && shader("meshPS",4,FALSE) &&
           texture(&wave,TILE,TILE,software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED) &&
           texture(&slope,TILE,TILE,D3DPOOL_MANAGED) &&
           texture(&coastline,SKY_W,SKY_H,D3DPOOL_MANAGED) && mesh();
}

static BOOL bind(DWORD unit, IDirect3DTexture9 *image, DWORD filter, DWORD address)
{
    SET(SetTexture,unit,(IDirect3DBaseTexture9 *)image);
    SET(SetSamplerState,unit,D3DSAMP_MINFILTER,filter);
    SET(SetSamplerState,unit,D3DSAMP_MAGFILTER,filter);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSU,address);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSV,address);
    return TRUE;
}

static BOOL paint(void)
{
    static const Point quad[] = {{-1,1},{1,1},{-1,-1},{1,-1}};
    float t = (ticks & 65535) * (1.0f/65536);
    const float phase[] = {t, 3*t, -2*t, 5*t};
    SET(SetRenderState,D3DRS_CULLMODE,D3DCULL_NONE);
    SET(SetRenderState,D3DRS_FILLMODE,D3DFILL_SOLID);
    SET(SetRenderState,D3DRS_ZENABLE,D3DZB_TRUE);
    SET(SetRenderState,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    SET(SetVertexDeclaration,layout);
    if (!bind(1,coastline,D3DTEXF_LINEAR,D3DTADDRESS_CLAMP) ||
        !bind(0,slope,D3DTEXF_LINEAR,D3DTADDRESS_WRAP) ||
        !bind(D3DVERTEXTEXTURESAMPLER0,wave,D3DTEXF_LINEAR,D3DTADDRESS_WRAP)) return FALSE;
    SET(Clear,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,0xff132637,1,0);
    SET(SetVertexShader,vertex[0]);
    SET(SetPixelShader,pixel[0]);
    SET(DrawPrimitiveUP,D3DPT_TRIANGLESTRIP,2,quad,sizeof(Point));
    // DrawPrimitiveUP clears stream 0 on return.
    SET(SetStreamSource,0,grid,0,sizeof(Point));
    SET(SetIndices,faces);
    SET(SetVertexShader,vertex[1]);
    SET(SetVertexShaderConstantF,0,phase,1);
    SET(SetPixelShader,pixel[mode]);
    if (mode == 4) SET(SetRenderState,D3DRS_FILLMODE,D3DFILL_WIREFRAME);
    SET(DrawIndexedPrimitive,D3DPT_TRIANGLELIST,0,0,COUNT,0,TRIS);
    return TRUE;
}

static BOOL frame(void)
{
    HRESULT state = IDirect3DDevice9_TestCooperativeLevel(dev);
    if (state == D3DERR_DEVICENOTRESET || (SUCCEEDED(state) && reset)) {
        SET(Reset,presentation());
        reset = FALSE;
    } else if (FAILED(state)) TRY("Display",state);
    TRY("Begin",IDirect3DDevice9_BeginScene(dev));
    BOOL ok = paint();
    HRESULT end = IDirect3DDevice9_EndScene(dev);
    if (!ok) return FALSE;
    TRY("End",end);
    SET(Present,NULL,NULL,NULL,NULL);
    return TRUE;
}

static void title(void)
{
    static const char *const labels[] = {"","Sea","Height","Normals","Wire"};
    char text[128];
    wsprintfA(text, "Tide   /   DX9.0c   /   %s   /   %s   -   1-4 View   Space %s   Arrows Step   R Reset   Esc Exit",
              software ? "SW VP" : "SM 3.0", labels[mode], paused ? "Play" : "Pause");
    SetWindowTextA(window,text);
}

static LRESULT CALLBACK events(HWND hwnd, UINT msg, WPARAM key, LPARAM arg)
{
    if (msg == WM_CLOSE) { done = TRUE; return 0; }
    if (msg == WM_PAINT) {
        PAINTSTRUCT p;
        BeginPaint(hwnd,&p);
        EndPaint(hwnd,&p);
        dirty = TRUE;
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (key == VK_ESCAPE) { done = TRUE; return 0; }
        if (key == VK_SPACE && !(arg & (1<<30))) paused = !paused;
        else if (key == 'R' && !(arg & (1<<30))) reset = TRUE;
        else if (key == VK_HOME) { ticks = 0; paused = TRUE; }
        else if (key >= '1' && key <= '4') mode = (unsigned)key-'0';
        else if (key == VK_LEFT || key == VK_RIGHT) {
            ticks += key == VK_LEFT ? -64 : 64;
            paused = TRUE;
        } else return 0;
        title();
        dirty = TRUE;
        return 0;
    }
    return DefWindowProcA(hwnd,msg,key,arg);
}

static BOOL run(void)
{
    static WNDCLASSA wc;
    wc.lpfnWndProc = events;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL,IDC_ARROW);
    wc.lpszClassName = "RSTide";
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0,0,W,H};
    if (!RegisterClassA(&wc) || !AdjustWindowRect(&r,style,FALSE)) TRY("Window setup",E_FAIL);
    int w = r.right-r.left, h = r.bottom-r.top;
    window = CreateWindowExA(0,wc.lpszClassName,"Tide  /  Compiling shaders...",style|WS_VISIBLE,
        (GetSystemMetrics(SM_CXSCREEN)-w)/2,(GetSystemMetrics(SM_CYSCREEN)-h)/2,w,h,
        NULL,NULL,wc.hInstance,NULL);
    if (!window) TRY("Window",E_FAIL);
    if (!setup()) return FALSE;
    title();
    DWORD last = GetTickCount();
    while (!done) {
        MSG msg;
        while (PeekMessageA(&msg,NULL,0,0,PM_REMOVE)) {
            if (msg.message == WM_QUIT) done = TRUE;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (done) break;
        DWORD now = GetTickCount();
        if (IsIconic(window) || (paused && !dirty)) {
            WaitMessage();
            last = GetTickCount();
            continue;
        }
        DWORD elapsed = now-last;
        if (!dirty && elapsed < 33) { Sleep(33-elapsed); continue; }
        if (!paused) ticks += elapsed;
        last = now;
        if (!frame()) {
            if (hr != D3DERR_DEVICELOST) return FALSE;
            Sleep(100);
            dirty = TRUE;
        } else dirty = FALSE;
    }
    return TRUE;
}

void start(void)
{
    for (const char *p=GetCommandLineA(); *p; ++p) if (*p == ' ') {
        if (!lstrcmpiA(p+1,"/stillsw")) paused = software = TRUE;
        if (!lstrcmpiA(p+1,"/still")) paused = TRUE;
        if (!lstrcmpiA(p+1,"/sw")) software = TRUE;
    }
    BOOL ok = run();
    if (faces) IDirect3DIndexBuffer9_Release(faces);
    if (grid) IDirect3DVertexBuffer9_Release(grid);
    if (layout) IDirect3DVertexDeclaration9_Release(layout);
    if (wave) IDirect3DTexture9_Release(wave);
    if (slope) IDirect3DTexture9_Release(slope);
    if (coastline) IDirect3DTexture9_Release(coastline);
    for (unsigned i=0; i<5; ++i) if (pixel[i]) IDirect3DPixelShader9_Release(pixel[i]);
    for (unsigned i=0; i<2; ++i) if (vertex[i]) IDirect3DVertexShader9_Release(vertex[i]);
    if (dev) IDirect3DDevice9_Release(dev);
    if (api) IDirect3D9_Release(api);
    if (!ok) {
        char error[160];
        wsprintfA(error,"Direct3D 9.0c (SM 3.0)\r\n%s failed (0x%08lx)",stage,(DWORD)hr);
        MessageBoxA(window,error,"Tide",MB_ICONERROR);
    }
    if (window) DestroyWindow(window);
    ExitProcess(ok ? 0 : 1);
}
