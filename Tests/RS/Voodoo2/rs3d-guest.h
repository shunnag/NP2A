/* Compare one set of transformed vertices through RS3D and Direct3D 7.
 * Test only, on a temporary guest. Copyright (c) 2026 shunnag. MIT. */
#include "client.h"
#ifndef V2_RS3D_REOPEN
#include "rs3d-install.h"
#endif
int _fltused = 0;

static void rs3d_test(unsigned boards)
{
    RS3D d = {0};
    static RS3DScene s;
    static RS3DTexScene textured;
    static RS3DTexture image;
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION proc;
    DWORD result = ~0u;
#define EXPECT_RS(x) do { if (!(x)) { DWORD e = GetLastError(); report(79,__LINE__); \
    report(1, e ? e : ~0u); rs3d_close(&d); ExitProcess(1); } } while (0)
    EXPECT_RS(boards == 1 || boards == 2);
#ifdef V2_RS3D_REOPEN
    /* No installer and no INF on this verification disk. */
    report(77, boards);
#else
    install_rs3d(boards);
#endif
    for (unsigned i = 0; i < boards; ++i) EXPECT_RS(statuses[i] & DN_STARTED);
    EXPECT_RS(rs3d_open(&d) && d.count == boards);
    RS3DMode invalid = {1280, 960};
    EXPECT_RS(!rs3d_call(d.board[0], RS3D_MODE, &invalid, sizeof invalid, NULL, 0));
    EXPECT_RS(rs3d_mode(&d, 640, 480));
    s.background = 0x0000ff;
    s.triangles = 2;
    for (unsigned k = 0; k < 3; ++k) {
        const DXVertex *p = dx_vertices+k;
        s.v[k] = rs3d_vertex(p->x, p->y, p->z, p->color);
        s.v[k+3] = rs3d_vertex(p->x, p->y, .75f, 0xff00ff00);
    }
    EXPECT_RS(!rs3d_call(d.board[0], RS3D_DRAW, &s, RS3D_BYTES(1), NULL, 0));
    s.v[3].x = 0x7fc00000u;
    EXPECT_RS(!rs3d_draw(&d, &s));
    s.v[3].x = s.v[0].x;
    EXPECT_RS(rs3d_draw(&d, &s));
    for (unsigned i = 0; i < 2; ++i) {
        ULONG center, corner;
        EXPECT_RS(rs3d_pixel(&d, 64, 48+i, &center) && rs3d_pixel(&d, 2, 2+i, &corner));
        report(72+i, (center << 16) | corner);
        EXPECT_RS(center == 0xf800 && corner == 0x001f);
    }
    ULONG pixel;
    EXPECT_RS(!rs3d_pixel(&d, 640, 0, &pixel));
    // Neither a short upload nor a malformed last vertex may partially
    // change a frame. The device must also reject stale textures on open.
    textured.background = s.background;
    textured.triangles = 1;
    for (unsigned k = 0; k < 3; ++k) {
        const DXVertex *p = dx_vertices+k;
        textured.v[k] = rs3d_texvertex(p->x, p->y, p->z, .5f, -12.f, 15.f);
    }
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    EXPECT_RS(!rs3d_call(d.board[0], RS3D_TEXTURE, &image, sizeof image - 4, NULL, 0));
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    for (unsigned i = 0; i < 32768; ++i) image.pair[i] = 0x07ff07ff;
    if (boards == 2) EXPECT_RS(!rs3d_call(d.board[1], RS3D_TEXTURE, &image, sizeof image, NULL, 0));
    EXPECT_RS(rs3d_texture(&d, &image));
    EXPECT_RS(!rs3d_call(d.board[0], RS3D_TEXDRAW, &textured, sizeof textured, NULL, 0));
    RS3DTexVertex last = textured.v[2];
    textured.v[2].rw = 0;
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    textured.v[2].rw = last.rw;
    textured.v[2].s = 0x44800001u;
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    textured.v[2].s = last.s;
    textured.v[2].t = 0xffc00000u;
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    EXPECT_RS(rs3d_pixel(&d, 64, 48, &pixel) && pixel == 0xf800);
    textured.v[2].t = last.t;
    EXPECT_RS(rs3d_texdraw(&d, &textured));
    for (unsigned i = 0; i < 2; ++i)
        EXPECT_RS(rs3d_pixel(&d, 64, 48+i, &pixel) && pixel == 0x07ff);
    for (unsigned i = 0; i < 32768; ++i) image.pair[i] = 0xffe0ffe0;
    EXPECT_RS(rs3d_texture(&d, &image) && rs3d_texdraw(&d, &textured));
    EXPECT_RS(rs3d_pixel(&d, 64, 49, &pixel) && pixel == 0xffe0);
    EXPECT_RS(rs3d_draw(&d, &s) && rs3d_pixel(&d, 64, 49, &pixel) && pixel == 0xf800);
    rs3d_close(&d);
    EXPECT_RS(rs3d_open(&d) && rs3d_mode(&d, 640, 480));
    EXPECT_RS(!rs3d_texdraw(&d, &textured));
    rs3d_close(&d);
    si.cb = sizeof si;
    static const char *const programs[] = {"A:\\RSDEMO.EXE", "A:\\RSDX7.EXE", "A:\\RSTEX.EXE"};
    for (unsigned i = 0; i < sizeof programs/sizeof *programs; ++i) {
        DWORD begin = GetTickCount();
        report(74, boards | (i << 8));
        EXPECT_RS(CreateProcessA(programs[i], NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &proc));
        EXPECT_RS(WaitForSingleObject(proc.hProcess, 60000) == WAIT_OBJECT_0);
        EXPECT_RS(GetExitCodeProcess(proc.hProcess, &result));
        CloseHandle(proc.hThread);
        CloseHandle(proc.hProcess);
        report(76, GetTickCount() - begin);
        report(75, result);
        EXPECT_RS(!result);
    }
#undef EXPECT_RS
}
