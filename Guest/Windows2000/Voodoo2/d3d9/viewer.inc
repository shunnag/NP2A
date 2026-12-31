/* Shared window and D3D9 device for the interactive shader tests.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>

int _fltused;
static HWND window;
static IDirect3D9 *api;
static IDirect3DDevice9 *dev;
static const char *stage;
static HRESULT hr;
static BOOL software, paused, dirty = TRUE, done, reset;
static unsigned mode = 1, ticks;
enum { W = 640, H = 480 };

static BOOL setup_scene(HMODULE d3dx);
static BOOL reset_device(void);
static BOOL paint(void);
static void release_scene(void);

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
    if (!create || !(api = create(D3D_SDK_VERSION))) TRY("System d3d9.dll", D3DERR_NOTAVAILABLE);
    if (!d3dx) TRY("System d3dx9_42.dll", D3DERR_NOTAVAILABLE);

    D3DCAPS9 caps;
    D3DDISPLAYMODE display;
    TRY("Get caps", IDirect3D9_GetDeviceCaps(api,0,D3DDEVTYPE_HAL,&caps));
    TRY("Display", IDirect3D9_GetAdapterDisplayMode(api,0,&display));
    if (caps.PixelShaderVersion < D3DPS_VERSION(3,0)) TRY("ps_3_0", D3DERR_NOTAVAILABLE);
    if (!software) {
        if (caps.VertexShaderVersion < D3DVS_VERSION(3,0)) TRY("vs_3_0", D3DERR_NOTAVAILABLE);
        if (needs_vertex_texture) {
            TRY("Vertex textures", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,display.Format,
                D3DUSAGE_QUERY_VERTEXTEXTURE,D3DRTYPE_TEXTURE,D3DFMT_A8R8G8B8));
        }
    }
    TRY("Create HAL", IDirect3D9_CreateDevice(api,0,D3DDEVTYPE_HAL,window,
        software ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING,
        presentation(),&dev));
    return setup_scene(d3dx);
}

static BOOL frame(void)
{
    HRESULT state = IDirect3DDevice9_TestCooperativeLevel(dev);
    if (state == D3DERR_DEVICENOTRESET || (SUCCEEDED(state) && reset)) {
        if (!reset_device()) return FALSE;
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
    char text[128];
    wsprintfA(text, "%s   /   DX9.0c   /   %s   /   %s   -   1-4 View   Space %s   Arrows Step   R Reset   Esc Exit",
              demo_name, software ? "SW VP" : "SM 3.0", labels[mode], paused ? "Play" : "Pause");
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
            ticks += key == VK_LEFT ? -step : step;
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
    wc.lpszClassName = demo_name;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0,0,W,H};
    if (!RegisterClassA(&wc) || !AdjustWindowRect(&r,style,FALSE)) TRY("Window setup",E_FAIL);
    int w = r.right-r.left, h = r.bottom-r.top;
    window = CreateWindowExA(0,wc.lpszClassName,"Direct3D 9.0c  /  Compiling shaders...",style|WS_VISIBLE,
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
    release_scene();
    if (dev) IDirect3DDevice9_Release(dev);
    if (api) IDirect3D9_Release(api);
    if (!ok) {
        char error[160];
        wsprintfA(error,"Direct3D 9.0c (SM 3.0)\r\n%s failed (0x%08lx)",stage,(DWORD)hr);
        MessageBoxA(window,error,demo_name,MB_ICONERROR);
    }
    if (window) DestroyWindow(window);
    ExitProcess(ok ? 0 : 1);
}
