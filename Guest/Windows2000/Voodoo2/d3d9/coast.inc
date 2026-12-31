// A small, periodic height field and a coastal environment for Tide.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { TILE = 128, SKY_W = 512, SKY_H = 256 };
static BYTE field[TILE][TILE];

static int clamp8(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

// Integer parabolas with a period of 128 and amplitude of 256.
static int swell(int a)
{
    int t = a & 63;
    int v = (t * (64 - t)) >> 2;
    return a & 64 ? -v : v;
}

static void make_field(void)
{
    for (int y=0; y<TILE; ++y)
        for (int x=0; x<TILE; ++x) {
            int h = 7*swell(2*x + 3*y) + 4*swell(3*x - 5*y + 17)
                    + 2*swell(7*x + 9*y) + swell(5*x - 13*y + 7)
                    + swell(17*x + 12*y) / 2;
            field[y][x] = (BYTE)(128 + h/30);
        }
}

static DWORD texel(int x, int y)
{
    int dx = field[y][(x+1)&127] - field[y][(x+127)&127];
    int dy = field[(y+1)&127][x] - field[(y+127)&127][x];
    return 0xff000000u | (unsigned)field[y][x]<<16 | clamp8(128+4*dx)<<8 | clamp8(128+4*dy);
}

static unsigned noise(unsigned x)
{
    x = (x ^ (x>>13)) * 0x9e3779b1u;
    return (x ^ (x>>21)) >> 24;
}

static int ridge(int x, int step)
{
    int i = x / step;
    return ((step - x%step) * noise(i) + (x%step) * noise(i+1)) >> 8;
}

// The alpha channel holds light emitted by the sun and the lantern.
// The skyline and its reflected image always use the same map.
static DWORD coast(int x, int y)
{
    // Map 512 by 256 texels onto 640 by 182 screen pixels.
    int dx = x-335, dy = y-155, sun = (dx*dx*49)/16 + dy*dy;
    int glow = 900000 / (4100 + sun);
    int haze = y<176 ? y : 176;
    int r = 28 + haze*11/10 + glow, g = 53 + y*5/9 + glow/3, b = 110 + y/10 + glow/5;
    int emit = 0;
    int line = y + swell((x+y)/6)/30 + swell(x/2)/100;
    if (line>42 && (line%41)<4 && y<165) {
        int cloud = (4-line%41) * clamp8(swell(x/3+line/41*13))/47;
        r+=cloud*2; g+=cloud; b+=cloud/3;
    }
    if (sun<960) {
        r=255; g=250; b=200; emit=clamp8((960-sun)*3);
    }
    int ax = x>120 ? x-120 : 120-x;
    int lamp = ax*ax*3 + (y-159)*(y-159);
    if (lamp<512) { r+=170-lamp/3; g+=100-lamp/6; b+=39-lamp/16; }
    DWORD rgb = clamp8(r)<<16 | clamp8(g)<<8 | clamp8(b);
    if (y > 220 + (swell(x/2) + swell(x/3))/29 - ridge(x+35,24) - ridge(x,8))
        rgb=0xb2707e;
    if (y > 244 - (dx*dx)/1550 - ridge(x+8,35) - ridge(x+45,14) - ridge(x,4))
        rgb=0x684c69;
    if (y > 250 - (dx*dx)/1540 - ridge(x+77,18) - ridge(x+16,6))
        rgb=0x343456;
    int cliff = 216 + ax/2 - ridge(x+20,7) + noise(x)/54;
    if (y >= cliff || y > 304 - (x-356)/2 - ridge(x,9))
        rgb=0x18233b;
    if (y>244 && y<248 && x>420 && noise(x*29)>224) {
        rgb=0xffc585; emit=120;
    }
    if (y>=168 && y<221 && ax<=4+(y-168)/18) {
        rgb = x < 120 ? 0x553952 : 0xffce94;
        if (y>=186 && y<197) rgb = x<120 ? 0x431f3e : 0xbc4041;
        if (y%15<4 && x==122) rgb=0x292039;
    }
    if ((y>=164 && y<167 && ax<=7) || (y>=149 && y<155 && ax<=y-149) ||
        (y>=155 && y<165 && ax<=5) || (y>=166 && y<169 && ax<=6))
        rgb=0x1b2139;
    if (y>155 && y<163 && ax<=4) { rgb=0xfff2ac; emit=255; }
    if ((y==155 || y==164) && ax<7) rgb=0x382039;
    if (y==148 && ax<=1) rgb=0xff8560;
    return (unsigned)emit<<24 | rgb;
}
