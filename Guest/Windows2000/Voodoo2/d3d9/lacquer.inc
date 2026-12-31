/* Relief. The badge, inlay and engraved waves are drawn at startup.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum { side = 512 };
static DWORD pigment[side][side];
static BYTE height[side][side];

static int magnitude(int n) { return n < 0 ? -n : n; }
static int square(int x) { return x*x; }

static DWORD material(int x, int y, BYTE *z)
{
    const DWORD gold = 0xc9da9844, pale = 0xbef9cd73, edge = 0x7c925326;
    const DWORD deep = 0x47112938, blue = 0x4423617a, jade = 0x4443a5a3;
    int u = magnitude(x), v = magnitude(y), radius = x*x + y*y;
    if (radius > 174*174) {
        // Slotted fasteners and doubled rules on textured lacquer.
        int a = u-225, b = v-161, d = a*a+b*b;
        if (d < 12*12) {
            if (d >= 10*10) { *z = 35; return deep; }
            if (d < 8*8 && magnitude(a+b) < 3) { *z = 86; return edge; }
            *z = 164 - d/2;
            return gold;
        }
        int rim = (240-u < 176-v) ? 240-u : 176-v;
        if (rim >= 0 && (rim <= 2 || rim == 6)) { *z = 105; return gold; }
        if (rim > 7 && (u+v == 362 || u+v == 363 || u+v == 369)) {
            *z = 114; return gold;
        }
        if (u <= 227 && ((v==25 && u<202) || (v==20 && u<207) || (v==15 && u<212))) {
            *z = 105; return gold;
        }
        if (magnitude(u-201)+v <= 10) { *z = 165-v*5; return pale; }
        if (magnitude(u-222)+v <= 4) { *z = 128; return gold; }
        int weave = ((x+y)&15)*2 + ((x-y)&15);
        *z = 67 + (weave>>4);
        return 0x30102332 + 0x010101*(weave>>2);
    }
    // Concentric rounded brass rims. Squared distances are bounded by 174^2.
    if (radius >= 150*150) {
        int t = (radius-150*150)/324;
        if (t < 2 || t == 7 || t >= 23) { *z = 64; return deep; }
        if (t <= 6) { *z = 206-24*magnitude(t-4); return pale; }
        if (t >= 18) { *z = 192-30*magnitude(t-20); return gold; }
        int line = (x+y+1024)%9;
        *z = 105 + (line <= 1 ? 24 : 0);
        return line <= 1 ? gold : edge;
    }
    // A staggered row of semicircles in front of the mountain.
    if (y >= 42) {
        int row = (y-42)/16;
        int a = ((x+512+16*row)&31)-16, b = 16-((y-42)&15);
        int d = a*a+b*b;
        if (d > 256) {
            if (!row) {
                if (y <= 44) { *z = 161; return pale; }
                *z = 113;
                return jade;
            }
            d = square(16-magnitude(a))+square(16-b);
            row--;
        }
        if (d >= 213) { *z = 193; return gold; }
        if ((d>=105 && d<=131) || (d>=28 && d<=44)) { *z = 150; return 0x6b90d5c4; }
        *z = 117 + d/8;
        return row%2 ? blue : 0x44198289;
    }
    // Two overlapping ridges and the snow cap. Keep the gold cloisonne
    // boundaries proud of both adjoining colours.
    int m = magnitude(x+23);
    int ridge = -61 + (m > 10 ? (m-10)*7/8 : 0) - (m>52 ? (m-52)/3 : 0);
    int foothill = 45 - u/5 + ((x+160)&31)/6;
    if (y >= foothill) {
        *z = y < foothill+2 ? 181 : 148;
        return y < foothill+2 ? gold : 0x45256d71;
    }
    if (y >= ridge) {
        if (y < ridge+3) { *z = 208; return pale; }
        int cap = -42 + (m*3/8) + magnitude(((x+167)&31)-16) - (m>46 ? m : 0);
        int crease = magnitude((m*8 - (y+74)*3 + 512)%101-51);
        *z = 148 + (y < cap ? 32 : 0) + (crease>24 ? 8 : 0);
        if (y < cap) return x < -24 ? 0x67dcf3db : 0x62a9d8d3;
        if (x < -24) return crease > 26 ? jade : blue;
        return crease > 30 ? 0x39204465 : 0x41163450;
    }
    // Raised sun, cloud streamers and a scatter of tiny stars.
    int sun = square(x-58) + square(y+68);
    if (sun < 50*50) {
        if (sun > 47*47) { *z = 196; return pale; }
        *z = 176 - sun/56;
        return 0x72ec6239 + (DWORD)(-y/3)*0x0100;
    }
    if (y < -20) {
        int dx = magnitude(x+57), dy = magnitude(y+84);
        if ((dy<3 && dx<52) || (dy>=6 && dy<=8 && dx<28) ||
            (y>=-96 && y<=-95 && magnitude(x+20)<30) ||
            (magnitude(y+40)<2 && magnitude(x-113)<20)) {
            *z = 141; return gold;
        }
        int px = (x+160)/32, py = (y+160)/32;
        if (magnitude((x+160)%32 - (px*13+py*5)%21-6) +
            magnitude((y+160)%32 - (px*3+py*7)%21-6) < 2) {
            *z = 152; return pale;
        }
    }
    *z = 79;
    return 0x470c3048 + (DWORD)((y+151)/3)*0x0101;
}

static void make_badge(void)
{
    unsigned noise = 98;
    for (int y=0; y<side; ++y) {
        for (int x=0; x<side; ++x) {
            DWORD colour = material(x-side/2,y-side/2,&height[y][x]);
            noise = noise * 1664525u + 1013904223u;
            pigment[y][x] = colour + (noise>>30)*0x010101;
        }
    }
}

static DWORD profile_texel(int x, int y)
{
    int l = x ? x-1 : x, r = x+1<side ? x+1 : x;
    int t = y ? y-1 : y, b = y+1<side ? y+1 : y;
    int dx = height[y][l]-height[y][r], dy = height[t][x]-height[b][x];
    int scale = magnitude(dx) > magnitude(dy) ? magnitude(dx) : magnitude(dy);
    if (scale < 32) scale = 32;
    int h = (height[y][x]*4 + height[t][x] + height[b][x] + height[y][l] + height[y][r] + 4)/8;
    // 16 texels at full height. Normalize in the shader after filtering.
    return ((DWORD)h<<24) | ((128 + dx*127/scale)<<16) | ((128 + dy*127/scale)<<8) | (128 + 32*127/scale);
}
