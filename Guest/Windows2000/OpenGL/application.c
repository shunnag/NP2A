/* Windows 2000 OpenGL application test. Use ordinary imports and GDI's
 * pixel-format and swap functions. No loader, registry or driver changes.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>
int _fltused;

enum { W = 320, H = 240 };
static BYTE pixels[H][W][4];
static char renderer[128], version[64], report[640];
static const char *step;
static unsigned back, front, screen, checked, wire[2], release, error;
static GLuint display_list, texture;
static unsigned low_texel, low_screen;
static BOOL cancelled;
static const BYTE tex[4][4] = {
    {255, 255, 0, 255}, {0, 255, 255, 255}, {255, 0, 255, 255}, {255, 255, 255, 255}
};

static void wait_window(DWORD duration)
{
    MSG msg;
    DWORD start = GetTickCount();
    do {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) cancelled = TRUE;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            if (cancelled) return;
        }
        Sleep(20);
    } while (GetTickCount() - start < duration);
}

static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CLOSE) {
        cancelled = TRUE;
        return 0;
    }
    return DefWindowProcA(window, msg, wp, lp);
}

enum { NORMAL, RESIZE, DESKTOP, EDGE, DEPTH_FOG, DEPTH_FOG_Z, SLOPE_FOG, SLOPE_FOG_Z };
static unsigned mode;
static LONG initial_w, initial_h, client_w, client_h;
static const DWORD framed = WS_CAPTION | WS_SYSMENU | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;

static BOOL client(HWND window)
{
    RECT area;
    if (!GetClientRect(window, &area)) return FALSE;
    client_w = area.right;
    client_h = area.bottom;
    return client_w >= W && client_h >= H;
}

// Keep a 320 by 240 viewport anchored to the lower left. A stretched
// old back buffer can pass glReadPixels but cannot pass the GDI check.
static BOOL resize(HWND window, BOOL desktop)
{
    int w = desktop ? GetSystemMetrics(SM_CXSCREEN) : 2*W;
    int h = desktop ? GetSystemMetrics(SM_CYSCREEN) : 2*H;
    RECT box = {0, 0, w, h};
    DWORD style = desktop ? WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS : framed;
    if (!AdjustWindowRect(&box, style, FALSE)) return FALSE;
    if (desktop && !SetWindowLongA(window, GWL_STYLE, style | WS_VISIBLE)) return FALSE;
    int pos = desktop ? 0 : 96;
    if (!SetWindowPos(window, desktop ? HWND_TOPMOST : HWND_TOP, pos + box.left, pos + box.top,
                      box.right - box.left, box.bottom - box.top,
                      SWP_FRAMECHANGED | SWP_SHOWWINDOW)) return FALSE;
    UpdateWindow(window);
    wait_window(250);
    return !cancelled && client(window) && client_w == w && client_h == h;
}

// Read all four corners, including the part outside a 1024x768 desktop.
// Use distinct colours so wrapping a large pitch into a smaller buffer fails.
static BOOL edge_pixels(void)
{
    const GLubyte colors[4][3] = {{255,0,0}, {0,255,0}, {0,0,255}, {255,255,255}};
    if (client_w != 1280 || client_h != 1024) return FALSE;
    glDrawBuffer(GL_BACK);
    glReadBuffer(GL_BACK);
    glDisable(GL_DITHER);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    for (unsigned i = 0; i < 4; ++i) {
        glScissor(i & 1 ? client_w - 4 : 0, i & 2 ? client_h - 4 : 0, 4, 4);
        glClearColor(colors[i][0] != 0, colors[i][1] != 0, colors[i][2] != 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    for (unsigned i = 0; i < 4; ++i) {
        static BYTE block[5][5][4];
        glReadPixels(i & 1 ? client_w - 5 : 0, i & 2 ? client_h - 5 : 0,
                     5, 5, GL_RGBA, GL_UNSIGNED_BYTE, block);
        for (unsigned y = 0; y < 5; ++y)
            for (unsigned x = 0; x < 5; ++x) {
                BOOL inside = x != ((i & 1) ? 0 : 4) && y != ((i & 2) ? 0 : 4);
                for (unsigned c = 0; c < 3; ++c)
                    if (block[y][x][c] != (inside ? colors[i][c] : 0)) ++back;
            }
    }
    error = glGetError();
    return !back && !error;
}

static BOOL create_scene(void)
{
    step = "Projection and display list";
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(90.0, (double) W / H, 1.0, 9.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0, 0, -3);
    glDisable(GL_DITHER);
    glShadeModel(GL_FLAT);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    display_list = glGenLists(1);
    if (!display_list || !texture) return FALSE;
    glNewList(display_list, GL_COMPILE);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex3f(-1, -1, 0);
    glTexCoord2f(1, 0); glVertex3f( 1, -1, 0);
    glTexCoord2f(1, 1); glVertex3f( 1,  1, 0);
    glTexCoord2f(0, 1); glVertex3f(-1,  1, 0);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glEndList();
    error = glGetError();
    return !error;
}

static void draw(unsigned frame)
{
    static const GLfloat panel[4][3] = {{-1,-2,0},{1,-2,0},{1,2,0},{-1,2,0}};
    static const GLubyte colors[2][4][3] = {
        {{255,0,0},{255,0,0},{255,0,0},{255,0,0}},
        {{0,255,0},{0,255,0},{0,255,0},{0,255,0}}
    };
    glDrawBuffer(GL_BACK);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, panel);
    for (unsigned i = 0; i < 2; ++i) {
        glPushMatrix();
        glTranslatef(i ? 2 : -2, 0, 0);
        glColorPointer(3, GL_UNSIGNED_BYTE, 0, colors[i ^ frame]);
        glBegin(GL_QUADS);
        for (int j = 0; j < 4; ++j) glArrayElement(j);
        glEnd();
        glPopMatrix();
    }
    glPopClientAttrib();
    glCallList(display_list);
    // A last, more distant quad must not obscure any of the three panels.
    glColor3f(0, 0, 1);
    glBegin(GL_QUADS);
    glVertex3f(-8, -6, -3); glVertex3f(8, -6, -3);
    glVertex3f( 8,  6, -3); glVertex3f(-8, 6, -3);
    glEnd();
    glDisable(GL_DEPTH_TEST);
    glColor3f(1, 1, 1);
    glBegin(GL_LINE_LOOP);
    glVertex3f(-3.5f, -2.5f, 0); glVertex3f(3.5f, -2.5f, 0);
    glVertex3f( 3.5f,  2.5f, 0); glVertex3f(-3.5f, 2.5f, 0);
    glEnd();
    glFlush();
}

static COLORREF expected(unsigned frame, int x, int y)
{
    if (x >= 120 && x < 200 && y >= 80 && y < 160) {
        const BYTE *c = tex[2 * (y >= 120) + (x >= 160)];
        return RGB(c[0], c[1], c[2]);
    }
    if (y >= 40 && y < 200 && ((x >= 40 && x < 120) || (x >= 200 && x < 280)))
        return (frame ^ (x >= 200)) ? RGB(0, 255, 0) : RGB(255, 0, 0);
    return RGB(0, 0, 255);
}

// Retain every mismatch. Track the specific Windows 2000 GDI Generic
// texture quantisation separately from geometry or other colour errors.
static BOOL texel254(int x, int y, COLORREF value, COLORREF reference)
{
    return x >= 120 && x < 200 && y >= 80 && y < 160 &&
           value == (reference & RGB(254, 254, 254));
}

static unsigned compare(unsigned frame, GLenum buffer)
{
    glReadBuffer(buffer);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    unsigned wrong = 0, lines = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const BYTE *c = pixels[y][x];
            COLORREF actual = RGB(c[0], c[1], c[2]);
            if (x >= 22 && x < 298 && y >= 18 && y < 22 && actual == RGB(255, 255, 255))
                ++lines;
            // Compare the interiors, away from primitive and texel edges.
            if (x % 20 < 2 || x % 20 >= 18 || y % 20 < 2 || y % 20 >= 18) continue;
            COLORREF ref = expected(frame, x, y);
            if (actual != ref) {
                ++wrong;
                low_texel += texel254(x, y, actual, ref);
            }
            ++checked;
        }
    }
    if (buffer == GL_FRONT) wire[frame] = lines;
    return wrong;
}

static unsigned binding(HDC dc, HGLRC rc)
{
    return (wglGetCurrentContext() != rc) | ((wglGetCurrentDC() != dc) << 1);
}

// The application has not made its GL context current on this thread.
// A release here must leave the device thread's binding alone.
static DWORD WINAPI other_thread(void *unused)
{
    (void)unused;
    unsigned result = binding(NULL, NULL);
    if (!wglMakeCurrent(NULL, NULL)) result |= 4;
    return result | (binding(NULL, NULL) << 3);
}

static BOOL check_thread(HDC dc, HGLRC rc)
{
    DWORD status = 0;
    HANDLE t = CreateThread(NULL, 0, other_thread, NULL, 0, NULL);
    if (!t) return FALSE;
    BOOL done = WaitForSingleObject(t, INFINITE) == WAIT_OBJECT_0 &&
                GetExitCodeThread(t, &status);
    CloseHandle(t);
    if (!done || status > 31) return FALSE;
    release |= (status << 10) | (binding(dc, rc) << 15);
    return TRUE;
}

// Compare ordinary perspective depth with fixed eye-space distances.
// Each quad has a constant W, even if the driver uses per-vertex fog.
// Reverse the rows on the second swap to expose a stale buffer or range.
enum { FOG_COLS = 20, FOG_ROWS = 8, FW = W / FOG_COLS, FH = H / FOG_ROWS };
static const GLfloat distance[FOG_COLS] = {
    6, 10, 16, 25, 32, 50, 75, 110, 128, 192, 250, 384, 500, 512, 750, 920, 1024, 1280, 1500, 1580
};
static const GLfloat span[FOG_ROWS][2] = {
    {0, 10}, {50, 167}, {125, 402.5f}, {250, 795}, {500, 1580}, {500, 1570}, {0, 1600}, {0, 0}
};
static COLORREF samples[FOG_ROWS][FOG_COLS];
static unsigned worst[2], different[2], control;

static COLORREF pixel(int x, int y)
{
    const BYTE *p = pixels[y][x];
    return RGB(p[0], p[1], p[2]);
}

static void fog_quads(unsigned swap, BOOL tint)
{
    glColor3f(tint, !tint, 0);
    if (tint) glEnable(GL_FOG);
    for (int j = 0; j < FOG_ROWS; ++j) {
        int row = swap ? FOG_ROWS-1-j : j;
        float y = row * (2.f / FOG_ROWS) - 1.f;
        if (tint && span[j][1]) {
            glFogf(GL_FOG_START, span[j][0]);
            glFogf(GL_FOG_END, span[j][1]);
        } else glDisable(GL_FOG);
        glBegin(GL_QUADS);
        for (int i = 0; i < FOG_COLS; ++i) {
            float d = distance[i], x = i * (2.f / FOG_COLS) - 1.f;
            float a = x*d, b = (x + 2.f/FOG_COLS)*d;
            float c = y*d, e = (y + 2.f/FOG_ROWS)*d;
            glVertex3f(a,c,-d); glVertex3f(b,c,-d);
            glVertex3f(b,e,-d); glVertex3f(a,e,-d);
        }
        glEnd();
    }
}

static void fog_view(void)
{
    static const GLfloat blue[4] = {0, 0, 1, 1};
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-5, 5, -5, 5, 5, 1600);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DITHER);
    glDrawBuffer(GL_BACK);
    glDepthFunc(GL_LESS);
    if (mode == DEPTH_FOG_Z || mode == SLOPE_FOG_Z) glEnable(GL_DEPTH_TEST);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, blue);
}

static BOOL read_fog(HDC dc, BOOL pass)
{
    if (pass) {
        if (!SwapBuffers(dc)) return FALSE;
        wait_window(4000);
        if (cancelled) return FALSE;
    }
    glReadBuffer(pass ? GL_FRONT : GL_BACK);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    error = glGetError();
    return !error;
}

static BOOL depth_fog(HDC dc)
{
    step = "Perspective depth fog";
    fog_view();
    for (unsigned frame = 0; frame < 2; ++frame) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glHint(GL_FOG_HINT, frame ? GL_NICEST : GL_FASTEST);
        fog_quads(frame, TRUE);
        // The last row disabled fog. Green at the same Z must fail LESS.
        if (mode == DEPTH_FOG_Z) fog_quads(frame, FALSE);
        glFlush();
        for (int pass = 0; pass < 2; ++pass) {
            if (!read_fog(dc, pass)) return FALSE;
            for (int j = 0; j < FOG_ROWS; ++j) {
                int y = (frame ? FOG_ROWS-1-j : j)*FH;
                for (int i = 0; i < FOG_COLS; ++i) {
                    int x = i*FW;
                    COLORREF c = pixel(x+FW/2, y+FH/2);
                    if (!pass) {
                        samples[j][i] = c;
                        // A stale, uniformly black back/front pair must fail.
                        control += !!GetGValue(c);
                        if (!span[j][1]) control += c != RGB(255,0,0);
                        else if (i == FOG_COLS-1)
                            control += GetBValue(c) <= GetBValue(samples[j][0]);
                        float a = span[j][0], b = span[j][1];
                        float f = !b || distance[i] <= a ? 0 : distance[i] >= b ? 1 : (distance[i]-a)/(b-a);
                        unsigned k = (unsigned)(255.f*f + .5f);
                        unsigned actual[] = {GetRValue(c), GetGValue(c), GetBValue(c)};
                        unsigned ideal[] = {255-k, 0, k};
                        unsigned delta = 0;
                        for (int ch = 0; ch < 3; ++ch) {
                            unsigned l = ideal[ch], r = actual[ch], d = l < r ? r-l : l-r;
                            if (d > delta) delta = d;
                        }
                        different[frame] += !!delta;
                        if (delta > worst[frame]) worst[frame] = delta;
                    } else screen += GetPixel(dc, x+FW/2, H-1-y-FH/2) != samples[j][i];
                    for (int v = y; v < y+FH; ++v) {
                        for (int u = x; u < x+FW; ++u) {
                            if (pixel(u,v) != samples[j][i]) {
                                if (pass) ++front;
                                else ++back;
                            }
                            ++checked;
                        }
                    }
                }
            }
        }
    }
    return !back && !front && !screen && !control && !release && checked == 4 * W * H;
}

// One plane, six strips. The texture boundary falls at x=256, even
// though the red and green texels occupy equal space in the image.
static BOOL slope_fog(HDC dc, HGLRC rc)
{
    static const GLubyte texels[] = {255,0,0,255, 0,255,0,255, 255,0,0,255, 0,255,0,255};
    static COLORREF saved[H][W];
    step = "Perspective fog with texture";
    fog_view();
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glHint(GL_FOG_HINT, GL_NICEST);
    glFogf(GL_FOG_START, 16);
    glFogf(GL_FOG_END, 64);
    glEnable(GL_FOG);
    glColor3f(1, 0, 0);
    for (unsigned frame = 0; frame < 2; ++frame) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (unsigned j = 0; j < 6; ++j) {
            if (j == 0) glDisable(GL_TEXTURE_2D);
            if (j == 1) glEnable(GL_TEXTURE_2D);
            if (j == 2) {
                // Keep clip coordinates unchanged while breaking W = -eye.z.
                glMatrixMode(GL_PROJECTION);
                glPushMatrix();
                glTranslatef(0, 0, -4);
            }
            if (j == 3) {
                glPopMatrix();
                glMatrixMode(GL_MODELVIEW);
            }
            if (j == 4) glDisable(GL_FOG);
            if (j == 5) glEnable(GL_FOG);
            glBegin(GL_QUADS);
            for (unsigned k = 0; k < 4; ++k) {
                unsigned right = k == 1 || k == 2;
                float u = right ^ frame;
                float d = u ? 64 : 16;
                float h = (float)(j + (k >= 2))/3 - 1;
                glTexCoord2f(u, .25f);
                glVertex3f(right ? d : -d, h*d, (j == 2 ? 4 : 0) - d);
            }
            glEnd();
        }
        glFlush();
        for (int pass = 0; pass < 2; ++pass) {
            if (!read_fog(dc, pass)) return FALSE;
            int x0 = frame ? W-1 : 0, x1 = W-1-x0;
            control += GetRValue(pixel(x0, 180)) < 250 || GetGValue(pixel(x1, 180)) < 250;
            control += GetRValue(pixel(x0, 20)) < 240 || GetBValue(pixel(x1, 20)) < 240;
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    COLORREF c = pixel(x,y);
                    if (pass) {
                        front += saved[y][x] != c;
                        if (y%40 == 20 && x%16 == 8) screen += GetPixel(dc, x, H-1-y) != c;
                    } else {
                        saved[y][x] = c;
                        if (y >= 40 && y < 80) {
                            back += c != pixel(x, y+80);
                            back += c != pixel(x, y+160);
                        }
                    }
                    ++checked;
                }
            }
        }
        if (!frame) {
            if (!wglMakeCurrent(NULL, NULL)) return FALSE;
            release |= binding(NULL, NULL) << 2;
            if (!wglMakeCurrent(dc, rc) || binding(dc, rc)) return FALSE;
            if (!glIsEnabled(GL_FOG) || !glIsTexture(texture)) return FALSE;
        }
    }
    glDeleteTextures(1, &texture);
    if ((error = glGetError()) != 0) return FALSE;
    return !back && !front && !screen && !control && !release && checked == 4 * W * H;
}

static BOOL render(HDC dc, HGLRC rc)
{
    step = "Make current";
    release = binding(NULL, NULL);
    if (!wglMakeCurrent(dc, rc) || binding(dc, rc))
        return FALSE;
    step = "Thread binding";
    if (!check_thread(dc, rc)) return FALSE;
    const char *r = (const char *)glGetString(GL_RENDERER);
    const char *v = (const char *)glGetString(GL_VERSION);
    if (!r || !v) return FALSE;
    lstrcpynA(renderer, r, sizeof renderer);
    lstrcpynA(version, v, sizeof version);
    GLboolean dbl = GL_FALSE;
    glGetBooleanv(GL_DOUBLEBUFFER, &dbl);
    step = "Double buffering";
    if (!dbl) return FALSE;
    if (mode == DEPTH_FOG || mode == DEPTH_FOG_Z) return depth_fog(dc);
    if (mode == SLOPE_FOG || mode == SLOPE_FOG_Z) return slope_fog(dc, rc);
    if (mode == EDGE) {
        step = "Large client corners";
        if (!edge_pixels()) return FALSE;
        if (!create_scene()) return FALSE;
    }
    step = "Full desktop";
    if ((mode == DESKTOP || mode == EDGE) && !resize(WindowFromDC(dc), TRUE)) return FALSE;
    if (mode == EDGE) {
        // GLUT can keep the current context and its resources across the switch.
        glViewport(0, 0, W, H);
    } else if (!create_scene()) return FALSE;
    for (unsigned frame = 0; frame < 2; ++frame) {
        step = "Render and read back";
        draw(frame);
        back += compare(frame, GL_BACK);
        error = glGetError();
        if (error) return FALSE;
        step = "GDI SwapBuffers";
        if (!SwapBuffers(dc)) return FALSE;
        // Allow a Mac-side capture of each swap at the ordinary refresh rate.
        wait_window(frame ? 350 : 4000);
        if (cancelled) return FALSE;
        front += compare(frame, GL_FRONT);
        error = glGetError();
        if (error) return FALSE;
        // GDI uses a top-left origin. Probe the actual window after the swap.
        for (int y = 90; y < 160; y += 60)
            for (int x = 50; x < 280; x += 40) {
                COLORREF value = GetPixel(dc, x, client_h - 1 - y);
                COLORREF ref = expected(frame, x, y);
                if (value != ref) {
                    ++screen;
                    low_screen += texel254(x, y, value, ref);
                }
            }
        if (client_w > W && client_h > H)
            screen += GetPixel(dc, client_w - 8, 8) != RGB(0, 0, 0);
        if (!frame) {
            step = "Release and rebind";
            if (!wglMakeCurrent(NULL, NULL)) return FALSE;
            release |= binding(NULL, NULL) << 2;
            if (mode == RESIZE) {
                step = "Resize";
                if (!resize(WindowFromDC(dc), FALSE)) return FALSE;
            }
            step = "Rebind";
            if (!wglMakeCurrent(dc, rc) || binding(dc, rc)) return FALSE;
            GLint active = 0;
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &active);
            if ((GLuint)active != texture || !glIsTexture(texture) || !glIsList(display_list))
                return FALSE;
        }
    }
    step = "Read-back comparison";
    glDeleteTextures(1, &texture);
    glDeleteLists(display_list, 1);
    error = glGetError();
    wait_window(8000);
    return !error && !back && !front && !screen && !release &&
           checked == 196608 && wire[0] == 276 && wire[1] == 276;
}

static BOOL run(HWND window)
{
    if (!client(window)) return FALSE;
    initial_w = client_w;
    initial_h = client_h;
    HDC dc = GetDC(window);
    if (!dc) return FALSE;
    PIXELFORMATDESCRIPTOR want = {.nSize = sizeof want, .nVersion = 1,
        .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
        .iPixelType = PFD_TYPE_RGBA, .cColorBits = (BYTE)GetDeviceCaps(dc, BITSPIXEL),
        .cDepthBits = 24, .cStencilBits = 8,
        .iLayerType = PFD_MAIN_PLANE};
    PIXELFORMATDESCRIPTOR actual;
    BOOL ok = FALSE;
    step = "ChoosePixelFormat";
    int index = ChoosePixelFormat(dc, &want);
    if (!index || !DescribePixelFormat(dc, index, sizeof actual, &actual)) goto finish;
    step = "SetPixelFormat";
    if ((actual.dwFlags & want.dwFlags) != want.dwFlags ||
        actual.iPixelType != PFD_TYPE_RGBA || !actual.cDepthBits) goto finish;
    if (!SetPixelFormat(dc, index, &want) || GetPixelFormat(dc) != index) goto finish;
    step = "Create context";
    HGLRC rc = wglCreateContext(dc);
    if (!rc) goto finish;
    ok = render(dc, rc);
    if (ok) step = "Delete context";
    // A NULL context ignores the supplied DC. Releasing twice must be safe.
    if (!wglMakeCurrent(dc, NULL)) { release |= 1u << 17; ok = FALSE; }
    release |= binding(NULL, NULL) << 4;
    if (!wglMakeCurrent(NULL, NULL)) { release |= 1u << 18; ok = FALSE; }
    release |= binding(NULL, NULL) << 6;
    if (!wglDeleteContext(rc)) ok = FALSE;
    release |= binding(NULL, NULL) << 8;
    if (release) {
        step = "Context binding";
        ok = FALSE;
    }
finish:
    ReleaseDC(window, dc);
    return ok;
}

void __cdecl start(void)
{
    static const char name[] = "RS WGL test";
    WNDCLASSA cls = {.style = CS_OWNDC, .lpfnWndProc = proc,
                     .hInstance = GetModuleHandleA(NULL), .lpszClassName = name};
    const char *args = GetCommandLineA();
    BOOL quoted = FALSE;
    while (*args && (quoted || *args > ' ')) {
        if (*args == '"') quoted = !quoted;
        ++args;
    }
    while (*args && *args <= ' ') ++args;
    if (!lstrcmpiA(args, "/resize")) mode = RESIZE;
    else if (!lstrcmpiA(args, "/desktop")) mode = DESKTOP;
    else if (!lstrcmpiA(args, "/edge")) mode = EDGE;
    else if (!lstrcmpiA(args, "/depthfog")) mode = DEPTH_FOG;
    else if (!lstrcmpiA(args, "/depthfogz")) mode = DEPTH_FOG_Z;
    else if (!lstrcmpiA(args, "/slopefog")) mode = SLOPE_FOG;
    else if (!lstrcmpiA(args, "/slopefogz")) mode = SLOPE_FOG_Z;
    else if (*args) ExitProcess(3);
    int pos = mode == DESKTOP ? 30 : mode == EDGE ? 0 : 96;
    DWORD style = mode == EDGE ? WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS : framed;
    RECT size = {0, 0, mode == DESKTOP || mode == EDGE ? 1280 : W,
                 mode == EDGE ? 1024 : mode == DESKTOP ? 960 : H};
    step = "Create window";
    HWND window = NULL;
    if (RegisterClassA(&cls) && AdjustWindowRect(&size, style, FALSE))
        window = CreateWindowExA(0, name, name, style | WS_VISIBLE, pos + size.left, pos + size.top,
                                 size.right - size.left, size.bottom - size.top,
                                 NULL, NULL, cls.hInstance, NULL);
    BOOL ok = FALSE;
    if (window) {
        UpdateWindow(window);
        wait_window(250);
        if (!cancelled) ok = run(window);
        DestroyWindow(window);
    }
    if (cancelled) ExitProcess(2);
    if (mode == SLOPE_FOG || mode == SLOPE_FOG_Z) {
        wsprintfA(report, "%s   %s   %s\r\nRGB %u   strips %u   front %u   GDI %u\r\n"
                  "Z %u   controls %u   binding %x   GL %x", ok ? "Buffers match" : step, renderer, version,
                  checked, back, front, screen, mode == SLOPE_FOG_Z, control, release, error);
    } else if (mode == DEPTH_FOG || mode == DEPTH_FOG_Z) {
        wsprintfA(report, "%s   %s   %s\r\nRGB %u   back %u   front %u   GDI %u\r\n"
                  "Linear fog vs ideal (tiles, max)   fast %u, %u   nice %u, %u\r\n"
                  "Z %u   controls %u   binding %x   GL %x", ok ? "Buffers match" : step, renderer, version, checked,
                  back, front, screen, different[0], worst[0], different[1], worst[1],
                  mode == DEPTH_FOG_Z, control, release, error);
    } else wsprintfA(report, "%s   %ldx%ld to %ldx%ld\r\n%s   %s\r\nRGB %u   back %u   front %u   GDI %u\r\n"
              "Texture 254 in errors   GL %u   GDI %u\r\n"
              "Lines %u / %u   binding %x   GL %x", ok ? "PASS" : step, initial_w, initial_h, client_w, client_h,
              renderer, version, checked, back, front, screen, low_texel, low_screen, wire[0], wire[1], release, error);
    MessageBoxA(NULL, report, name, MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(!ok);
}
