/* Verify both Glide 3 coordinate spaces independently of Win32.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "vertex3.h"

static uint32_t state = 12511;
static float coord(void)
{
    state = state * 1664525u + 1013904223u;
    return ((int)(state >> 16) - 32768) / 1024.f;
}

static void clipping(void)
{
    unsigned visible = 0;
    for (unsigned i = 0; i < 16000; ++i) {
        Vertex3 p[MAX_CLIP3];
        for (unsigned j = 0; j < 3; ++j) {
            float x = coord(), y = coord();
            p[j] = (Vertex3){.x=x, .y=y, .z=coord(), .w=coord(), .r=128+x, .s=y*2,
                             .s1=x*4, .t1=-y*2, .tq1=y};
        }
        Vertex3 a = p[0], b = p[1];
        if (clip_line3(&a, &b)) {
            for (unsigned k = 0; k < 6; ++k)
                assert(distance3(&a, k) > -.0001f && distance3(&b, k) > -.0001f);
        }
        unsigned n = clip_triangle3(p);
        assert(!n || (n >= 3 && n <= MAX_CLIP3));
        if (n) ++visible;
        for (unsigned j = 0; j < n; ++j) {
            for (unsigned k = 0; k < 6; ++k) assert(distance3(p+j, k) > -.0001f);
            assert(fabsf(p[j].r - 128.f - p[j].x) < .0001f && p[j].s == p[j].y * 2);
            assert(p[j].s1 == p[j].x*4 && p[j].t1 == -p[j].y*2 && p[j].tq1 == p[j].y);
        }
    }
    assert(visible > 1000 && visible < 15000);
    printf("Glide 3: 16,000 homogeneous clipping cases, %u visible\n", visible);
}

// The first vertex lies outside each of the six clip planes in turn.
// Check all edge selections, including when CA and AB are shortened,
// and then place B on the cut so only one extra vertex is generated.
static void boundaries(void)
{
    for (unsigned k=0; k<6; ++k) for (unsigned on=0; on<2; ++on)
        for (unsigned flags=0; flags<8; ++flags) {
            Vertex3 p[MAX_CLIP3] = {{.w=1}, {.w=1}, {.w=1}};
            float d = k&1 ? 1.f : -1.f;
            if (k<2) {
                p[0].x=2*d; p[1].x=on*d; p[1].y=-.5f; p[2].y=.5f;
            } else if (k<4) {
                p[0].y=2*d; p[1].y=on*d; p[1].x=-.5f; p[2].x=.5f;
            } else {
                p[0].z=2*d; p[1].z=on*d; p[1].x=-.5f; p[2].y=.5f;
            }
            unsigned edges = flags;
            unsigned n = clip_edges3(p,&edges);
            assert(n == (on ? 3 : 4));
            assert(edges == (on ? flags & 6u : flags << 1));
            assert(distance3(p,k)==0 && distance3(p+1,k)==0);
        }

    // A face spanning the frustum must not attribute the clip plane to
    // a real edge. Mark each original vertex with its own colour basis.
    for (unsigned j=0; j<4096; ++j) {
        Vertex3 p[MAX_CLIP3];
        for (unsigned i=0; i<3; ++i) {
            float x=coord(), y=coord(), z=coord();
            p[i]=(Vertex3){.x=x,.y=y,.z=z,.w=8,.r=i==0,.g=i==1,.b=i==2};
        }
        Vertex3 a[MAX_CLIP3];
        memcpy(a,p,3*sizeof *p);
        unsigned edges=j&7, n=clip_edges3(p,&edges);
        assert(n==clip_triangle3(a) && !memcmp(a,p,n*sizeof *p));
        for (unsigned i=0; i<n; ++i) {
            Vertex3 u=p[i],v=p[(i+1)%n];
            if (edges & (1u<<i)) {
                assert(((j&1) && u.b==0 && v.b==0) || ((j&2) && u.r==0 && v.r==0) ||
                       ((j&4) && u.g==0 && v.g==0));
            }
        }
    }
}

int main(void)
{
    Transform3 tr = {.x=10, .y=20, .width=320, .height=200, .near_z=.25f, .far_z=.75f};
    Layout3 *l = &tr.layout;
    assert(!set_layout3(l, 0x123, 0, 1) && !set_layout3(l, 1, -1, 1));
    assert(!set_layout3(l, 0x40, 65529, 1) && !set_layout3(l, 0x40, 0, 2));
    assert(!l->enabled && layout_fits3(l, 0));
    assert(set_layout3(l, 0x30, 0, 1) && set_layout3(l, 1, 4, 1));
    assert(set_layout3(l, 0x40, 12, 1) && set_layout3(l, 4, 20, 1));
    assert(set_layout3(l, 2, 24, 1) && set_layout3(l, 3, 28, 1));
    assert(!layout_fits3(l, 31) && layout_fits3(l, 32));
    struct { uint32_t argb; float xy[2], st[2], q, z, w, rgb[3], a; } r =
        {0x7fc04a05, {1,-1}, {.25f, .75f}, .5f, 1, 2, {.2f, .4f, 1}, .6f};
    unsigned char data[1 + sizeof r];
    memcpy(data + 1, &r, sizeof r);
    Vertex3 v = decode3(&tr, data+1);
    Vertex2 p;
    assert(window3(&tr, 3, 3, &v, &p));
    assert(p.r == 192 && p.g == 74 && p.b == 5 && p.a == 127);
    assert(p.x == 1 && p.y == -1 && p.ooz == 1 && p.oow == .5f && p.uv[0].q == .5f);
    assert(p.uv[1].q == .5f && p.uv[1].s == .25f && p.uv[1].t == .75f);
    assert(!set_layout3(l, 0x41, 65529, 1) && !set_layout3(l, 0x51, 65533, 1));
    assert(set_layout3(l, 0x41, 4, 1) && set_layout3(l, 0x51, 12, 1));
    assert(set_layout3(l, 0x20, 32, 1) && set_layout3(l, 0x10, 44, 1));
    assert(!(l->enabled & (1u << P_ARGB)));
    tr.clip = 1;
    v = decode3(&tr, data+1);
    assert(window3(&tr, 5, 1, &v, &p));
    assert(p.x == 250 && p.y == 70 && p.ooz == 65535 * .625f);
    assert(p.r == 51 && p.g == 102 && p.b == 255 && p.a == 153);
    assert(p.uv[0].s == 8 && p.uv[0].t == 96 && p.uv[0].q == .5f && p.oow == .25f);
    assert(p.uv[1].s == 128 && p.uv[1].t == -32 && p.uv[1].q == .125f);
    assert(set_layout3(l, 0x50, 20, 1) && set_layout3(l, 0x30, 0, 1));
    v = decode3(&tr, data+1);
    assert(window3(&tr, 0, 3, &v, &p) && p.uv[0].q == .25f && p.uv[0].t == 12 && p.r == 192);
    v.w = 0;
    assert(!window3(&tr, 0, 3, &v, &p));
    clipping();
    boundaries();
    puts("Glide 3: ordered AA clipping, unaligned records, RGB/packed transitions, viewport, depth and both TMU Q values OK");
}
