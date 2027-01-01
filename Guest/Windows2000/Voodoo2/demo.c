/* RS3D Windows 2000 demonstration. A lit, rotating torus around a second
 * independently rotating solid, submitted as screen-space triangles.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "client.h"

int _fltused = 0;
enum { RINGS = 24, SIDES = 10 };
typedef struct { float x, y, z; } Point;
typedef struct { float x, y, z; DWORD rgb; } Screen;
static Screen surface[RINGS][SIDES];
static RS3DScene mesh;
static unsigned width, height;

static void rotate(float *x, float *y, float c, float s)
{
    float u = *x;
    *x = u*c - *y*s;
    *y = u*s + *y*c;
}

static Screen project(Point p, DWORD color)
{
    float q = (float)height / (3.6f+p.z);
    Screen v = {width*.5f + p.x*q, height*.5f - p.y*q, .5f + p.z*.23f, color};
    return v;
}

static int byte_color(float f)
{
    return f > 255 ? 255 : (f < 0 ? 0 : (int)f);
}

static DWORD shade(Point n, float band)
{
    float key = -.45f*n.x + .65f*n.y - .62f*n.z;
    float edge = .86f*n.x - .5f*n.y;
    float spec = -.25f*n.x + .36f*n.y - .90f*n.z;
    if (key < 0) key = 0;
    if (edge < 0) edge = 0;
    if (spec < 0) spec = 0;
    spec *= spec; spec *= spec; spec *= spec; spec *= spec;
    float light = .18f + .87f*key;
    int r = byte_color((34 + 102*band)*light + 144*edge + 255*spec);
    int g = byte_color((207 - 126*band)*light + 80*edge + 246*spec);
    int b = byte_color(247*light + 150*edge + 220*spec);
    return 0xff000000u | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
}

static void triangle(Screen a, Screen b, Screen c)
{
    float area = (b.x-a.x)*(c.y-a.y) - (b.y-a.y)*(c.x-a.x);
    if (area > -6 && area < 6) return;
    RS3DVertex *v = mesh.v + mesh.triangles++ * 3;
    v[0] = rs3d_vertex(a.x,a.y,a.z,a.rgb);
    v[1] = rs3d_vertex(b.x,b.y,b.z,b.rgb);
    v[2] = rs3d_vertex(c.x,c.y,c.z,c.rgb);
}

static void scene(float c, float s)
{
    _Static_assert(2*RINGS*SIDES + 8 <= RS3D_MAX_TRIANGLES, "scene exceeds the driver limit");
    mesh.background = 0x0a1024;
    mesh.triangles = 0;
    float u = c, v = s;
    for (unsigned j = 0; j < RINGS; ++j) {
        float a = 1, b = 0;
        for (unsigned i = 0; i < SIDES; ++i) {
            float radius = .98f + .32f*a;
            Point p = {u*radius, v*radius, .32f*b};
            Point n = {u*a, v*a, b};
            rotate(&p.y,&p.z, .8f,.6f);
            rotate(&n.y,&n.z, .8f,.6f);
            rotate(&p.x,&p.z, c,s);
            rotate(&n.x,&n.z, c,s);
            surface[j][i] = project(p, shade(n, .5f + .5f*v));
            rotate(&a,&b,.80901699f,.58778525f);
        }
        rotate(&u,&v,.96592583f,.25881905f);
    }
    for (unsigned j = 0; j < RINGS; ++j) {
        Screen *a = surface[j], *b = surface[(j+1)%RINGS];
        for (unsigned i = 0; i < SIDES; ++i) {
            unsigned k = (i+1)%SIDES;
            triangle(a[i], a[k], b[k]);
            triangle(a[i], b[k], b[i]);
        }
    }
    // Depth testing, not submission order, decides which faces are visible.
    Point a = { .47f,0,0 }, top = {0,.54f,0}, bottom = {0,-.54f,0};
    rotate(&a.x, &a.z, c*c-s*s, -2*c*s);
    for (int i = 0; i < 4; ++i) {
        Point b = {-a.z,0,a.x};
        Point p = a, q = b, t = top, d = bottom;
        rotate(&p.x,&p.y,c,s); rotate(&q.x,&q.y,c,s);
        rotate(&t.x,&t.y,c,s); rotate(&d.x,&d.y,c,s);
        DWORD gold = 0xffdb4a13u + (DWORD)i * 0x093511u;
        triangle(project(t,0xfffff1a8u),project(p,gold),project(q,gold));
        triangle(project(d,0xff902638u),project(q,gold),project(p,gold));
        a = b;
    }
}

void start(void)
{
    RS3D d = {0};
    if (!rs3d_open(&d)) {
        MessageBoxA(NULL, "Install RS3D.INF for every NP2A-RS Voodoo2 board first.",
                    "RS3D", MB_ICONINFORMATION);
        ExitProcess(1);
    }
    width = d.count > 1 ? 1024 : 800;
    height = d.count > 1 ? 768 : 600;
    BOOL ok = rs3d_mode(&d, width, height);
    DWORD begin = GetTickCount();
    float c = 1, s = 0;
    for (unsigned i = 0; i < 420 && ok; ++i) {
        if (GetTickCount() - begin > 20000 || (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) break;
        scene(c, s);
        ok = rs3d_draw(&d, &mesh);
        // Two revolutions in 421 steps keep all 420 poses distinct.
        rotate(&c, &s, .99955456f, .02984443f);
    }
    // An idle FIFO means the flip latched. Let the final front buffer
    // scan out before switching the monitor back to the desktop.
    if (ok) Sleep(40);
    rs3d_close(&d);
    if (!ok) MessageBoxA(NULL, "The board did not complete the frame.", "RS3D", MB_ICONERROR);
    ExitProcess(ok ? 0 : 2);
}
