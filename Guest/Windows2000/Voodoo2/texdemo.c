/* RSTEX, a perspective-correct, independently turning 3x3x3 puzzle.
 * Each piece follows a rigid transform. One procedural RGB565 atlas is
 * uploaded to the board before the first frame. No images or 3D DLLs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "client.h"

int _fltused = 0;
enum { MOVES = 4, STEP = 60, FRAMES = STEP * MOVES };
static RS3DTexScene mesh;
static RS3DTexture atlas;
static unsigned width, height;

static int limit(int n)
{
    return n < 0 ? 0 : n > 255 ? 255 : n;
}

static unsigned rgb(int r, int g, int b)
{
    return ((limit(r) >> 3) << 11) | ((limit(g) >> 2) << 5) | (limit(b) >> 3);
}

static int length1(int n)
{
    return n < 0 ? -n : n;
}

// The lower 192x64 area forms the backdrop. The grid lines converge
// towards a horizon behind the puzzle, with a soft contact shadow.
static unsigned backdrop(int x, int y, int line)
{
    int h = y - 39, u = length1(2*x-191);
    int glow = 200 - (u*u/180 + (y-32)*(y-32)/6);
    if (glow < 0) glow = 0;
    int grid = line ? 22 + h*2 : 0;
    if (h > 0) {
        int shadow = 145 - (u*u / 50 + (h-15)*(h-15)*4);
        if (shadow > 0) {
            glow = glow*(160 - shadow)/160;
            grid = grid*(160 - shadow)/160;
        }
    }
    return rgb(5 + glow/10 + grid/4, 7 + glow/5 + grid/2, 21 + 2*glow/5 + grid);
}

static unsigned tile(int i, int x, int y)
{
    static const unsigned char colors[][3] = {
        {10,200,221}, {252,100,32}, {243,238,210},
        {228,40,92}, {117,95,242}, {251,184,23}
    };
    static const unsigned short mark[] = {0x7c3f,0x6660,0x6660,0x7c3e,0x6c03,0x6603,0x637e};
    int a = x < 32 ? x : 63-x, b = y < 32 ? y : 63-y;
    int edge = a < b ? a : b;
    int dx = a < 11 ? 11 - a : 0, dy = b < 11 ? 11 - b : 0;
    int d = dx*dx + dy*dy;
    if (edge < 4 || d > 49) {
        int rim = (edge == 1 && (x == 1 || y == 1)) ? 45 : 0;
        if (edge == 2) rim += 10;
        return rgb(8+rim,12+rim,25+rim);
    }
    const unsigned char *c = colors[i%6];
    int light = 271 - (y*3 + x)/4;
    int shine = 0;
    if (edge == 4 || d > 36) light = 153;
    if (y == 5 || x == 5 || (d > 22 && d <= 36 && x+y < 62)) shine = 84;
    if (y == 58 || x == 58) light = 190;
    if (y+x/3 < 23) shine += 20;
    if (i >= 6 && x >= 8 && x < 56 && y >= 21 && y < 42) {
        int col = (x-8)/3, row = (y-21)/3;
        if ((mark[row] >> (15-col)) & 1) return rgb(8,17,38);
    }
    return rgb(c[0]*light/256 + shine, c[1]*light/256 + shine, c[2]*light/256 + shine);
}

static void make_atlas(void)
{
    for (int y = 0; y < 256; ++y) {
        unsigned low = 0;
        for (int x = 0; x < 256; ++x) {
            unsigned color = y < 192 ? tile((y/64)*4 + x/64, x%64, y%64)
                           : x >= 64 ? backdrop(x-64, y-192, 0)
                           : y == 192 ? rgb(9,13,26) : backdrop(3*x+1, 41 + (y-193)*22/62, 1);
            if (x & 1) atlas.pair[y*128 + x/2] = low | (color << 16);
            else low = color;
        }
    }
}

typedef struct { float v[3]; } Vector;
typedef struct { float c, s; } Spin;
typedef struct { float x, y, z, rw; } Point;

// sin and cos of a quarter turn via tan(angle/2). Smooth the ends
// of each turn, and finish exactly on the next integer lattice.
static Spin turn(float u)
{
    float a = u*u*(3.f - 2.f*u), f = 1.f/(1.f + a*a);
    return (Spin){(1.f-a*a)*f, 2.f*a*f};
}

static void rotate(float *x, float *y, Spin r)
{
    float a = *x;
    *x = a*r.c - *y*r.s;
    *y = a*r.s + *y*r.c;
}

static void spin(Vector *p, int axis, Spin r)
{
    rotate(p->v+(axis+1)%3, p->v+(axis+2)%3, r);
}

static Point project(Vector p, Spin view)
{
    rotate(p.v, p.v+2, view);
    rotate(p.v+1, p.v+2, (Spin){.9f,-.4358899f});
    rotate(p.v, p.v+1, (Spin){.99756405f,.06975647f});
    float rw = 3.3f/(6.f + p.v[2]);
    return (Point){width*.5f + height*(.426f*rw*p.v[0]),
                   height*(.468f - .426f*rw*p.v[1]), 1.f-rw, rw};
}

static void quad(Point p[4], float u, float v, float span)
{
    static const unsigned order[] = {0,1,2,2,1,3};
    RS3DTexVertex *dst = mesh.v + 3*mesh.triangles;
    for (unsigned k = 0; k < 6; ++k) {
        unsigned index = order[k];
        const Point *q = p + index;
        dst[k] = rs3d_texvertex(q->x, q->y, q->z, q->rw, u + span*(index & 1), v + (span ? 63 : 0)*(index >> 1));
    }
    mesh.triangles += 2;
}

// Entries are signed, one-based axes for normal, right and down.
// Derive the sticker number from its original face, so it stays on
// the same piece through every move, including the centre glyph.
static void cube(int x, int y, int z, unsigned step, Spin current, Spin view)
{
    static const int faces[6][3] = {
        {-3,1,-2}, {-1,-3,-2}, {2,1,-3}, {3,-1,-2}, {1,3,-2}, {-2,1,3}
    };
    static const int moves[MOVES] = {2,-1,-3,2};
    Vector center = {{(float)x,(float)y,(float)z}};
    Vector corners[8];
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 3; ++j)
            corners[i].v[j] = .7f*center.v[j] + ((i >> j) & 1 ? .344f : -.344f);
    for (unsigned m = 0; m <= step; ++m) {
        int axis = length1(moves[m]) - 1;
        if (center.v[axis] != (moves[m] > 0 ? 1.f : -1.f)) continue;
        Spin angle = m == step ? current : (Spin){0,1};
        if (m == 1 || m == 3) angle.s = -angle.s;
        spin(&center, axis, angle);
        for (unsigned j = 0; j < 8; ++j) spin(corners+j, axis, angle);
    }
    Point projected[8];
    for (unsigned i = 0; i < 8; ++i) projected[i] = project(corners[i], view);
    int home[] = {x,y,z};
    for (unsigned face = 0; face < 6; ++face) {
        const int *basis = faces[face];
        int axis = length1(basis[0]) - 1;
        unsigned sticker = home[axis] == (basis[0] > 0 ? 1 : -1)
                         ? face + (x*x+y*y+z*z == 1 ? 6 : 0) : 12;
        Point q[4];
        for (int k = 0; k < 4; ++k) {
            int index = basis[0] > 0 ? 1 << axis : 0;
            for (int j = 1; j < 3; ++j)
                if (((k >> (j-1)) & 1) == (basis[j] > 0))
                    index |= 1 << (length1(basis[j]) - 1);
            q[k] = projected[index];
        }
        float area = (q[1].x-q[0].x)*(q[2].y-q[0].y) - (q[2].x-q[0].x)*(q[1].y-q[0].y);
        if (area > .1f)
            quad(q, (sticker & 3)*64 + .5f, (sticker >> 2)*64 + .5f, sticker == 12 ? 0 : 63.f);
    }
}

// The floor is made of thin quads. Sample the same continuous lighting
// at every intersection, independently of the underlying atlas resolution.
static void stripe(float left, float top, float right, float bottom, float dx, float dy)
{
    static const unsigned order[] = {0,1,2,2,1,3};
    RS3DTexVertex *dst = mesh.v + mesh.triangles*3;
    for (int i = 0; i < 6; ++i) {
        unsigned k = order[i];
        float x = (k & 2 ? right : left) + (k & 1 ? dx : 0);
        float y = (k & 2 ? bottom : top) + (k & 1 ? dy : 0);
        dst[i] = rs3d_texvertex(width*x, height*(.65f + .35f*y), .97f, .5f, .5f+63*x, 193.5f+62*y);
    }
    mesh.triangles += 2;
}

static void floor_grid(void)
{
    for (int i = -18; i <= 18; ++i) {
        float s = i*.16f, end = length1(i) > 2 ? .486f/(length1(i)*.16f)-.14f : 1.f;
        stripe(.499f+s*.14f,0, .499f+s*(end+.14f),end, .0014f + length1(i)*.00055f,0);
    }
    for (int i = 1; i <= 7; ++i) {
        float v = 1.1f/(8-i) - .14f;
        stripe(0,v,1,v,0,.005f);
    }
}

static void scene(unsigned frame)
{
    _Static_assert(27*6*2 + (37+7)*2 + 2 <= RS3D_MAX_TRIANGLES, "scene exceeds the driver limit");
    mesh.triangles = 0;
    mesh.background = 0x080e28;
    Spin current = turn((float)(frame%STEP)/(STEP-1));
    Spin view = turn(.385f + .35f * frame/FRAMES);
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
                cube(x,y,z,frame/STEP,current,view);
    floor_grid();
    // Send the background last. A failed depth test would cover the puzzle.
    Point bg[] = {{0,0,.999f,.5f}, {width,0,.999f,.5f},
                  {0,height,.999f,.5f}, {width,height,.999f,.5f}};
    quad(bg,64.5f,192.5f,191.f);
}

void start(void)
{
    RS3D d = {0};
    if (!rs3d_open(&d)) {
        MessageBoxA(NULL, "Install RS3D.INF for every NP2A-RS Voodoo2 board first.",
                    "RSTEX", MB_ICONINFORMATION);
        ExitProcess(1);
    }
    width = d.count == 2 ? 1024 : 800;
    height = d.count == 2 ? 768 : 600;
    make_atlas();
    BOOL ok = rs3d_mode(&d, width, height) && rs3d_texture(&d, &atlas);
    DWORD begin = GetTickCount();
    for (unsigned i = 0; i < FRAMES && ok; ++i) {
        if (GetTickCount() - begin > 20000 || (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) break;
        scene(i);
        ok = rs3d_texdraw(&d, &mesh);
    }
    if (ok) Sleep(40);
    rs3d_close(&d);
    if (!ok) MessageBoxA(NULL, "Check that all boards use RS3D 0.2 or later.",
                         "RSTEX", MB_ICONERROR);
    ExitProcess(ok ? 0 : 2);
}
