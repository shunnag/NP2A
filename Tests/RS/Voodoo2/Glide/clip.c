/* Glide window clipping and the utility API's 12.4 rounding.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "clip.h"

static void rounding(void)
{
    const int modes[] = {FE_TONEAREST,FE_TOWARDZERO,FE_DOWNWARD,FE_UPWARD};
    int original = fegetround();
    unsigned checked = 0;
    for (unsigned mode = 0; mode < 4; ++mode) {
        assert(fesetround(modes[mode]) == 0);
        for (int n = -8; n < 4096 * 16; ++n) {
            float low = n * (1.f/16.f), high = (n+1) * (1.f/16.f);
            float tie = (low+high) * .5f;
            assert(snap_window(low) == low);
            assert(snap_window(nextafterf(tie,low)) == low);
            assert(snap_window(tie) == (n%2 ? high : low));
            assert(snap_window(nextafterf(tie,high)) == high);
            checked += 4;
        }
    }
    assert(fesetround(original) == 0);
    printf("Glide: %u window coordinates including ties in four rounding modes OK\n",checked);
}

static const GlideWindow window = {{63.5f,31.5f,-.5f,-.5f},1,1};

static GlideVertex vertex(float x, float y)
{
    return (GlideVertex){{x, y, .5f, 1, 0xff806020, 0xa0400000, .25f, .5f}, {.75f,.5f,1}, 32};
}

static void winding(void)
{
    // Screen-space winding must remain available to the AA strips.
    // Change the origin without changing the triangle on the monitor.
    const GlideVertex v[] = {vertex(8,4),vertex(24,4),vertex(8,12)};
    for (unsigned lower = 0; lower < 2; ++lower) {
        for (unsigned i = 0; i < 3; ++i) {
            const GlideVertex *a = v+i, *b = v+(i+1)%3, *c = v+(i+2)%3;
            assert(visible_area(a,b,c,lower,0) == 128);
            assert(visible_area(a,c,b,lower,0) == -128);
            assert(visible_area(a,b,c,lower,1) == (lower ? 0 : 128));
            assert(visible_area(a,c,b,lower,1) == (lower ? -128 : 0));
            assert(visible_area(a,b,c,lower,2) == (lower ? 128 : 0));
            assert(visible_area(a,c,b,lower,2) == (lower ? 0 : -128));
        }
        const GlideVertex degenerate[] = {vertex(16,4),vertex(NAN,4),vertex(1,INFINITY)};
        for (unsigned cull = 0; cull < 3; ++cull)
            for (unsigned i = 0; i < 3; ++i)
                assert(!visible_area(v,v+1,degenerate+i,lower,cull));
    }
    puts("Glide: both origins, all cull modes and physical AA winding OK");
}

static void varyings(void)
{
    // The first edge crosses the left plane at t=1/4. Texture 0
    // is divided by Q, but the second TMU still carries S/W and T/W.
    GlideVertex src[7], work[7], *p = src;
    src[0] = vertex(-4.5f,4);
    src[1] = vertex(11.5f,8);
    src[2] = vertex(11.5f,24);
    src[1].v = (TL){11.5f,8,1,5,0x7fc02080,0x20800000,1,2};
    src[1].second = (Projected){1.75f,2.5f,3};
    src[1].fog = 64;
    assert(clip_convex(&p,work,3,7,&window) == 4 && p == work);
    assert(p[0].v.x == -.5f && p[0].v.y == 9);
    assert(p[0].v.color == src[0].v.color && p[0].v.specular == src[0].v.specular);
    TL v = p[1].v;
    assert(v.x == -.5f && v.y == 5 && v.z == .625f && v.rhw == 2);
    assert(v.color == 0xdf905038 && v.specular == 0x80500000);
    assert(v.u == .71875f && v.v == 1.4375f);
    assert(p[1].second.s == 1 && p[1].second.t == 1 && p[1].second.q == 1.5f);
    assert(p[1].fog == 40);
    GlideVertex cut = p[1];
    src[0] = src[2];
    src[2] = vertex(-4.5f,4);
    p = src;
    assert(clip_convex(&p,work,3,7,&window) == 4);
    assert(!memcmp(&cut,p+3,sizeof cut));
    GlideWindow no_extra = window;
    no_extra.second = no_extra.fog = 0;
    p = src;
    assert(clip_convex(&p,work,3,7,&no_extra) == 4);
    assert(!memcmp(&cut.v,&p[3].v,sizeof cut.v));
    assert(!p[3].second.q && !p[3].fog);
    p = src;
    assert(!clip_convex(&p,work,3,3,&window));
    assert(!clip_convex(&p,work,3,2,&window));
    src[2].v.x = NAN;
    assert(!clip_convex(&p,work,3,7,&window));
    src[2].v.x = INFINITY;
    assert(!clip_convex(&p,work,3,7,&window));
    src[2].v.x = -FLT_MAX;
    assert(clip_convex(&p,work,3,7,&window) == 4);
    assert(p[0].v.x == -.5f && p[3].v.x == -.5f);
}

// The left crossing lies halfway down each edge. The first TMU
// carries (u,v), the second (u*q,v*q,q). Both must see the same
// position even when the first endpoint has a small reciprocal W.
static void texture_crossing(void)
{
    const float weights[] = {1.f, 0x1p-4f, 0x1p-12f, 0x1p-20f, 0x1p-26f, 0x1p-36f};
    for (unsigned i = 0; i < sizeof weights / sizeof *weights; ++i) {
        float q = weights[i];
        GlideVertex src[7] = {vertex(-4.5f, 4), vertex(3.5f, 8), vertex(3.5f, 24)};
        GlideVertex work[7], *p = src;
        src[0].v.rhw = q;
        src[0].v.u = 61440;
        src[0].v.v = -24576;
        for (unsigned j = 0; j < 3; ++j) {
            TL v = src[j].v;
            src[j].second = (Projected){v.u*v.rhw, v.v*v.rhw, v.rhw};
        }
        assert(clip_convex(&p, work, 3, 7, &window) == 4);
        double u = (61440.*q + .25)/(q + 1.);
        double v = (-24576.*q + .5)/(q + 1.);
        for (unsigned j = 0; j < 2; ++j) {
            TL t = p[j].v;
            Projected s = p[j].second;
            assert(t.x == -.5f && t.rhw == s.q);
            assert(fabs(t.u - u) <= FLT_EPSILON*fabs(u));
            assert(fabs(t.v - v) <= FLT_EPSILON*fabs(v));
            assert(fabs(t.u*t.rhw - s.s) <= 2.f*FLT_EPSILON*fabs(s.s));
            assert(fabs(t.v*t.rhw - s.t) <= 2.f*FLT_EPSILON*fabs(s.t));
        }
    }
}

static void rectangles(void)
{
    // Each axis can be completely before, overlapping either side,
    // contained, enclosing, touching, or completely after the window.
    unsigned checked = 0, planes = 0;
    for (int x = -32; x <= 96; x += 8)
    for (int y = -32; y <= 64; y += 8)
    for (int w = 8; w <= 112; w += 8)
    for (int h = 8; h <= 80; h += 8) {
        GlideVertex input[8], work[8], *p = input;
        input[0] = vertex(x-.5f,y-.5f);
        input[1] = vertex(x+w-.5f,y-.5f);
        input[2] = vertex(x+w-.5f,y+h-.5f);
        input[3] = vertex(x-.5f,y+h-.5f);
        unsigned n = clip_convex(&p,work,4,8,&window);
        ++checked;
        int left = x < 0 ? 0 : x, top = y < 0 ? 0 : y;
        int right = x+w < 64 ? x+w : 64, bottom = y+h < 32 ? y+h : 32;
        if (left >= right || top >= bottom) {
            assert(n < 3);
            continue;
        }
        unsigned mask = (right < x+w) | ((bottom < y+h)<<1) | ((left>x)<<2) | ((top>y)<<3);
        planes |= 1u << mask;
        assert(n == 4);
        assert(p == (__builtin_parity(mask) ? work : input));
        unsigned seen = 0;
        float twice_area = 0;
        for (unsigned i = 0; i < 4; ++i) {
            TL a = p[i].v, b = p[(i+1)&3].v;
            assert(a.x == left-.5f || a.x == right-.5f);
            assert(a.y == top-.5f || a.y == bottom-.5f);
            seen |= 1u << ((a.x == right-.5f) | ((a.y == bottom-.5f)<<1));
            twice_area += a.x*b.y - a.y*b.x;
            assert(a.color == 0xff806020 && a.specular == 0xa0400000);
            assert(a.z == .5f && a.rhw == 1 && a.u == .25f && a.v == .5f);
            assert(p[i].second.s == .75f && p[i].second.t == .5f && p[i].second.q == 1);
            assert(p[i].fog == 32);
        }
        assert(seen == 15 && twice_area == 2*(right-left)*(bottom-top));
    }
    assert(planes == 65535);
    printf("Glide: %u rectangles, all 16 plane masks, varying Q, fog, TMU and color OK\n",checked);
}

int main(void)
{
    rounding();
    winding();
    varyings();
    texture_crossing();
    rectangles();
    return 0;
}
