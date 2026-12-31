/* Two independent TMUs and perspective-correct filtering. Only the
 * level-zero texture patches and six projected faces go into the WDM
 * command stream. No bitmap of the final scene is embedded in the test.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_TEXTURE_SCENE_H
#define RS_V2_TEXTURE_SCENE_H
#include "scene.h"

static unsigned face_ink(unsigned unit, int x, int y)
{
    /* V2 and RS in a small original block alphabet. */
    static const unsigned mask[4][7] = {
        {17,17,17,17,17,10,4}, {30,1,1,14,16,16,31},
        {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}
    };
    if (x < 0 || y < 0 || x >= 66 || y >= 42) return 0;
    int i = x/6;
    if (i == 5) return 0;
    return (mask[2*unit + (i >= 6)][y/6] >> (4-i%6)) & 1;
}

static unsigned face_texel(unsigned unit, unsigned x, unsigned y)
{
    unsigned hue = unit ? 0xff712e : 0x00d8ff;
    unsigned trim = unit ? 0xffbc73 : 0x99ffff;
    unsigned navy = unit ? 0x45152e : 0x072745;
    unsigned u = x % 96, v = y % 96;
    unsigned edge = u < 48 ? u : 95-u;
    if ((v < 48 ? v : 95-v) < edge) edge = v < 48 ? v : 95-v;
    if (edge < 1) return trim;
    if (edge < 3) return navy;
    if (edge == 3) return hue;
    double light = 1.1 - (v + u*.25)/152;
    if (y >= 96) {
        /* Top lid. */
        if (edge == 7 || edge == 9) return trim;
        if (edge < 7) return v2_tint(hue, 1, 95);
        if (v > 27 && v < 68 && u > 23 && u < 72 && (u+v/2) % 13 < 6)
            return v2_tint(navy, 1, 20);
        return v2_tint(hue, .65 + light*.28, 68);
    }
    if (x >= 96) {
        /* Cooling slots along the side. */
        if ((v < 22 || v > 73) && u > 18 && u < 78 && (u+1)%9 < 5) return navy;
        if ((u == 17 || u == 78) && v > 28 && v < 67) return trim;
        if (v >= 34 && v < 62 && u >= 24 && u < 72) {
            if (v < 59 && v >= 37 && ((u/4) ^ u) % 3) return 0x111830;
            return v2_tint(trim, .72, 0);
        }
        return v2_tint(hue, .15 + .25*light, 5);
    }
    if (edge == 8 || edge == 9) return trim;
    if ((u < 15 || u > 80) && (v < 15 || v > 80)) return navy;
    if (face_ink(unit, (int)u-15, (int)v-26)) return 0xfffceb;
    if (face_ink(unit, (int)u-17, (int)v-29)) return navy;
    if (u > 20 && u < 75 && v > 74 && v < 78 && (u+v)%9 < 6) return trim;
    if (u >= 18 && u < 26 && v >= 16 && v < 19) return trim;
    if (u >= 30 && u < 78 && v == 17) return navy;
    return v2_tint(hue, .28 + .68*light, 8);
}

typedef struct { V2Point p; int32_t s, t, w; } TexCorner;

static TexCorner project_corner(unsigned unit, double a, double b, double d, double s, double t)
{
    double sign = unit ? -1 : 1;
    double turn = sign * .39, pitch = .48, roll = sign * -.15;
    double x = a*cos(turn) + d*sin(turn), z = d*cos(turn) - a*sin(turn);
    double y = b*cos(pitch) - z*sin(pitch);
    z = b*sin(pitch) + z*cos(pitch) + (unit ? 6.25 : 6);
    double u = x*cos(roll) - y*sin(roll) - sign * 1.58;
    double v = y*cos(roll) + x*sin(roll) + (unit ? .08 : -.20);
    double w = 4 / z;
    TexCorner c = {{(int)lround(16*(512 + u*812/z)), (int)lround(16*(363 + v*812/z))},
                   (int32_t)lround(s*w*262144), (int32_t)lround(t*w*262144),
                   (int32_t)lround(w*1073741824)};
    return c;
}

static void textured_tri(V2Stream *s, TexCorner a, TexCorner b, TexCorner c)
{
    double area = (b.p.x-a.p.x)*(c.p.y-a.p.y) - (c.p.x-a.p.x)*(b.p.y-a.p.y);
    if (!area) abort();
    const double p[3][3] = {{a.s,b.s,c.s}, {a.t,b.t,c.t}, {a.w,b.w,c.w}};
    for (int j = 0; j < 3; ++j) {
        double m = p[j][1] - p[j][0], n = p[j][2] - p[j][0];
        double dx = (m*(c.p.y-a.p.y) - n*(b.p.y-a.p.y))*16/area;
        double dy = (n*(b.p.x-a.p.x) - m*(c.p.x-a.p.x))*16/area;
        if (fabs(dx) > INT32_MAX || fabs(dy) > INT32_MAX) abort();
        v2_push(s, V2_S + j*4, (uint32_t)(int32_t)p[j][0]);
        v2_push(s, V2_S + j*4 + 32, (uint32_t)lround(dx));
        v2_push(s, V2_S + j*4 + 64, (uint32_t)lround(dy));
    }
    v2_face(s, a.p, b.p, c.p);
}

static void textured_cube(V2Stream *s, unsigned unit)
{
    unsigned chip = 0x800u << unit;
    v2_push(s, V2_TEX_MODE + chip, V2_565 | V2_REPLACE | V2_PERSPECTIVE | V2_LINEAR);
    v2_push(s, V2_TEX_BASE + chip, unit << 14);
    for (unsigned y = 0; y < 192; ++y) {
        for (unsigned x = 0; x < (y < 96 ? 192u : 96u); x += 2) {
            uint32_t a = v2_rgb(face_texel(unit,x,y)), b = v2_rgb(face_texel(unit,x+1,y));
            v2_push(s, V2_TEX + unit * V2_TMU_APERTURE + 512*y + 2*x, a | b << 16);
        }
    }
    if (unit) v2_push(s, V2_TEX_MODE + 0x800, V2_565);
    v2_push(s, V2_COLOR_PATH, V2_TEX_COLOR);
    for (unsigned face = 0; face < 3; ++face) {
        TexCorner c[4];
        for (int i = 0; i < 4; ++i) {
            int u = 2*(i&1)-1, v = (i&2)-1;
            int x = face == 1 ? (unit ? -1 : 1) : u;
            int y = face == 2 ? -1 : v;
            int z = face == 1 ? u : face == 2 ? -v : -1;
            c[i] = project_corner(unit,x,y,z,48 + 47*u + 96*(face == 1),48 + 47*v + 96*(face == 2));
        }
        textured_tri(s,c[0],c[1],c[3]);
        textured_tri(s,c[0],c[3],c[2]);
    }
}

static void texture_scene(V2Stream *s)
{
    s->n = 0;
    v2_push(s, V2_FBZ, V2_BACK | V2_RGB | 1);
    v2_push(s, V2_LFB_MODE, 16);
    v2_push(s, V2_COLOR_PATH, 2);
    for (unsigned y = 0; y < 768; ++y) {
        double f = y / 418.;
        unsigned color = y < 418 ? v2_tint(0x7141ad, f*f+.08, 8+10*f) :
                                  v2_tint(0x173558, 1.06-(y-418)/535., 0);
        v2_rect(s,0,y,1024,1,color);
    }
    /* Sun and stars, followed by a vanishing grid. */
    for (int i = -102; i <= 102; ++i) {
        if (i > 0 && i % 12 < i/12) continue;
        unsigned r = (unsigned)sqrt(102.*102 - i*i);
        if (r) v2_rect(s,512-r,289+i,r*2,1,0xff404f + ((unsigned)(97-.86*i) << 8));
    }
    unsigned seed = 21;
    for (unsigned i = 0; i < 162; i++) {
        seed = 1664525*seed + 1013904223;
        unsigned x = 8 + seed % 1008, y = 8 + (seed>>16)%285;
        if (y > 174 && x > 400 && x < 624) continue;
        v2_rect(s,x,y,1+(i%4==1),1+(i%4==1), i%4 ? 0x967ccc : 0xfffaff);
        if (i%17 == 0) {
            v2_rect(s,x-3,y,7,1,0xb6bfe2);
            v2_rect(s,x,y-3,1,7,0xb6bfe2);
        }
    }
    for (unsigned j = 0; j < 25; ++j) {
        unsigned y = 397 + 9180 / (24 + 10*j);
        if (y < 768) v2_rect(s,0,y,1024,1 + !j,0x276286);
    }
    v2_push(s, V2_CLIP_X, 1024);
    v2_push(s, V2_CLIP_Y, 768);
    v2_push(s, V2_COLOR1, 0x307296);
    for (int i = -10; i <= 10; ++i) {
        int height = abs(i) < 4 ? 371 : 1344 / abs(i);
        int left = 8192 + 206*i;
        int right = 8192 + 3600*i*height/371;
        V2Point a = {left-8,418*16}, b = {right-15,(397+height)*16};
        V2Point c = {right+15,b.y}, d = {left+8,a.y};
        v2_face(s,a,b,c);
        v2_face(s,a,c,d);
    }
    for (unsigned i = 0; i < 2; ++i) {
        unsigned center = i ? 720 : 300;
        for (unsigned k = 0; k < 6; ++k) {
            int height = 42 - 4*k;
            for (int j = 1-height; j < height; ++j) {
                unsigned x = (unsigned)((186-14*k)*sqrt(1-j*j/(double)(height*height)));
                unsigned shadow = v2_tint(0x14294a, .89-.115*k, 0);
                if (x) v2_rect(s,center-x,637+j-14*(!i),2*x,1,shadow);
            }
        }
    }
    v2_push(s, V2_CLIP_X, 1024);
    v2_push(s, V2_CLIP_Y, 768);
    textured_cube(s,0);
    textured_cube(s,1);
    v2_push(s,V2_SWAP,1);
}
#endif
