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
    puts("Glide 3: unaligned records, RGB/packed transitions, viewport, depth and both TMU Q values OK");
}
