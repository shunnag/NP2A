/* Compare the packet parser, plane setup and both SLI phases to a
 * screen-space floating point oracle. No register or address helper
 * from the rasterizer is used to derive the requested colour.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static unsigned tex_pattern(unsigned unit, unsigned x, unsigned y)
{
    return (x * 31313u + y * 4309u + (x ^ y) * 0xa511u + unit * 2531u) & 65535;
}

static unsigned tex_index(int i, unsigned clamp)
{
    if (i < 0) return clamp ? 0 : (i % 256 + 256) % 256;
    return i > 255 && clamp ? 255 : i % 256;
}

static unsigned tex_reference(unsigned unit, unsigned mode, double x, double y, unsigned combine)
{
    double w = mode & 1 ? .5 + (x + y) / 128 : 1;
    double s = (10.75*x + .25*y - 4) / w, t = (15.5*y - .5*x - 3.25) / w;
    // Point sampling lands exactly at the chosen texel. The same
    // independent weighted sum then covers both filters.
    s = mode & 2 ? s - .5 : floor(s);
    t = mode & 2 ? t - .5 : floor(t);
    double fs = floor((s - floor(s))*256)/256, ft = floor((t - floor(t))*256)/256;
    double r = 0, g = 0, b = 0;
    for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
        unsigned x0 = tex_index((int)floor(s) + i, mode & 64);
        unsigned y0 = tex_index((int)floor(t) + j, mode & 128);
        unsigned p = tex_pattern(unit, x0, y0);
        unsigned red = p / 2048, green = p / 32 % 64, blue = p % 32;
        double area = (i ? fs : 1-fs) * (j ? ft : 1-ft);
        r += area * (red*8 + red/4);
        g += area * (green*4 + green/16);
        b += area * (blue*8 + blue/4);
    }
    if (combine) {
        double rgb[] = {floor(r), floor(g), floor(b)};
        double shade[] = {floor(7*x), floor(245-14*y), floor(11+3*x+5*y)};
        for (unsigned i = 0; i < 3; ++i)
            rgb[i] = floor((rgb[i]*shade[i] + (combine == 1 ? rgb[i] : shade[i]))/256.);
        r = rgb[0]; g = rgb[1]; b = rgb[2];
    }
    return (unsigned)(r/8)*2048 + (unsigned)(g/4)*32 + (unsigned)(b/8);
}

// Use a wrapped base to put the 64x32 level at byte zero. Legacy
// and sequential uploads must place the same four bytes there.
static void byte_maps(V2Card *cards)
{
    for (unsigned unit = 0; unit < 2; ++unit)
    for (unsigned seq = 0; seq < 2; ++seq) {
        configure(cards, 32, 16, true);
        for (unsigned phase = 0; phase < 2; ++phase) {
            V2Card *c = cards + phase;
            V2Surface surface;
            REQUIRE(v2_surface(c, &surface));
            unsigned chip = 0x800u << unit, select = seq << 31;
            unsigned port = V2_TEX + V2_TMU_APERTURE*unit + (2u << 17);
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x300808));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x7ec00));
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_YIQ | select | V2_REPLACE));
            REQUIRE(v2_put(c, port, 0x80d012b6) && v2_put(c, port + (seq ? 4 : 8), 0x1100f0ff));
            REQUIRE(v2_put(c, port + 512, 0x77554433));
            REQUIRE(c->texture[unit][0] == 0x12b6 && c->texture[unit][1] == 0x80d0 &&
                    c->texture[unit][2] == 0xf0ff && c->texture[unit][3] == 0x1100 &&
                    c->texture[unit][32] == 0x4433 && !c->texture[unit^1][0]);
            REQUIRE(!v2_put(c, port + (seq ? 64 : 128), 0));
            REQUIRE(!v2_put(c, port + 512*32, 0));
            REQUIRE(!v2_put(c, port + (7u << 17), 0));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 8, 200u << 24));
            REQUIRE(v2_put(c, chip + V2_NCC1 + 8, 127u << 24));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 4*5, (100 << 18) | (477 << 9) | 257));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 4*10, (500 << 18) | (9 << 9) | 492));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 4*5, 0x80001234));
            REQUIRE(c->palette[unit][1] == 0x1234);
            REQUIRE(!v2_put(c, chip + V2_NCC1 + 4*5, 0x80001234));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR));
            REQUIRE(v2_put(c, V2_FBZ, V2_RGB));
            REQUIRE(v2_put(c, V2_AX + 8, 16*16) && v2_put(c, V2_AX + 20, 16*16));
            REQUIRE(v2_mip_color(c, unit, 0xb6) == 0xffffae00u);
            REQUIRE(v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == 0xfd60);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_YIQ | V2_NCC_SELECT | V2_REPLACE));
            REQUIRE(v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == 0x7bef);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_I8 | V2_REPLACE | V2_LINEAR));
            REQUIRE(v2_put(c, port, 0x00008000) && v2_put(c, port + 512, 0x0000ff40));
            V2Mip m;
            REQUIRE(v2_mip_level(c, unit, 2, &m) && !m.base && m.width == 64 && m.height == 32);
            REQUIRE(v2_mip_sample(c, unit, &m, 1024, 1024) == 0xff6f6f6fu);
            REQUIRE(v2_mip_axis(-1, 32, true) == 0 && v2_mip_axis(-1, 32, false) == 31);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_A8 | V2_REPLACE));
            REQUIRE(v2_mip_color(c, unit, 0x7a) == 0x7a7a7a7a);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AI44 | V2_REPLACE));
            REQUIRE(v2_mip_color(c, unit, 0xd2) == 0xdd222222);
            // For 2x2 and 1x1, writes must preserve the unused lanes.
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x820) && v2_put(c, chip + V2_TEX_BASE, 0));
            unsigned last = V2_TEX + V2_TMU_APERTURE*unit + (8u << 17);
            c->texture[unit][43690] = 0x4321;
            REQUIRE(v2_put(c, last, 0x876543ba) && c->texture[unit][43690] == 0x43ba);
            REQUIRE(v2_put(c, last - (1u << 17), 0xffffffff) && c->texture[unit][43688] == 0xffff);
            REQUIRE(v2_put(c, last - (1u << 17) + 512, 0x1234) && c->texture[unit][43689] == 0x1234);
            REQUIRE(c->texture[unit][43690] == 0x43ba);
            REQUIRE(v2_put(c, chip + V2_TLOD, 1u << 27) && !v2_put(c, last, ~0u));
            REQUIRE(!v2_put(c, V2_TRI, 0) && c->texture[unit][43690] == 0x43ba);
        }
    }
    puts("TMU: byte maps, YIQ, both NCC tables, edge lanes and wrapped base OK");
}

// A distinct literal for each 3-bit code. Check the high byte as
// well: accidentally using its low nibble to index NCC corrupts AYIQ.
static unsigned rgb332_reference(unsigned p)
{
    static const unsigned expand[] = {0, 36, 73, 109, 146, 182, 219, 255};
    return (expand[p >> 5 & 7] << 16) | (expand[p >> 2 & 7] << 8) | (p & 3)*85;
}

static void packed_maps(V2Card *cards)
{
    // Physical footprints, in texels, anchored independently of the
    // address code. The order here is square through 8:1.
    static const unsigned size[4][9] = {
        {65536,16384,4096,1024,256,64,16,4,4},
        {32768,8192,2048,512,128,32,8,4,4},
        {16384,4096,1024,256,64,16,8,4,4},
        {8192,2048,512,128,32,16,8,4,4}
    };
    for (unsigned unit = 0; unit < 2; ++unit) {
        unsigned chip = 0x800u << unit, start = V2_TEX + V2_TMU_APERTURE*unit;
        configure(cards, 32, 16, true);
        for (unsigned phase = 0; phase < 2; ++phase) {
            V2Card *c = cards + phase;
            V2Surface surface;
            REQUIRE(v2_surface(c, &surface));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR) && v2_put(c, V2_FBZ, V2_RGB));
            REQUIRE(v2_put(c, V2_AX + 8, 16*16) && v2_put(c, V2_AX + 20, 16*16));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x7ffff));
            for (unsigned bytes = 1; bytes <= 2; ++bytes) {
                REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | (bytes == 2 ? V2_ARGB8332 : V2_RGB332)));
                for (unsigned j = 0; j < (bytes == 2 ? 65536 : 256); ++j) {
                    unsigned a = bytes == 2 ? j >> 8 : 255;
                    REQUIRE(v2_mip_color(c, unit, j) == ((a << 24) | rgb332_reference(j)));
                }
                for (unsigned aspect = 0; aspect <= 6; ++aspect) {
                    unsigned wide = aspect > 3;
                    unsigned k = wide ? aspect - 3 : 3 - aspect;
                    unsigned before = 0;
                    for (unsigned i = 0; i < 9; ++i) {
                        unsigned port = start + (i << 17);
                        unsigned lod = (wide << 20) | (k << 21) | (i*4) | (32 << 6);
                        REQUIRE(v2_put(c, chip + V2_TLOD, lod));
                        unsigned w = 256 >> i, h = 256 >> i;
                        if (wide) h >>= k;
                        else w >>= k;
                        if (!w) w = 1;
                        if (!h) h = 1;
                        unsigned base = (4194304 - 8 + before*bytes) & 4194303;
                        V2Mip m;
                        REQUIRE(v2_mip_level(c, unit, i, &m));
                        REQUIRE(m.base == base && m.width == w && m.height == h && m.bytes == bytes);
                        unsigned n = w*bytes < 4 ? w*bytes : 4;
                        unsigned char *mem = (unsigned char *)c->texture[unit];
                        uint64_t old = c->downloads;
                        unsigned mark = (base + n) & 4194303;
                        unsigned char guard = mem[mark];
                        REQUIRE(v2_put(c, port, 0x4ab26bf5));
                        REQUIRE(mem[mark] == guard && c->downloads == old + n/bytes);
                        REQUIRE(mem[base] == 0xf5);
                        REQUIRE(v2_host_write(c, port, 0x00000036, 0xff));
                        REQUIRE(mem[base] == 0x36 && mem[mark] == guard);
                        unsigned a = bytes == 2 ? 0x6b : 255;
                        unsigned rgb = rgb332_reference(0x36);
                        REQUIRE(v2_mip_sample(c, unit, &m, 0, 0) == ((a << 24) | rgb));
                        REQUIRE(v2_put(c, V2_TRI, 0));
                        unsigned expected = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
                        REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == expected);
                        if (w < 256) REQUIRE(!v2_put(c, port + (w < 4 ? 8 : 2*w), ~0u));
                        if (h < 256) REQUIRE(!v2_put(c, port + 512*h, ~0u));
                        if (h > 1) {
                            REQUIRE(v2_put(c, port + (h-1)*512, 0xebabef91));
                            unsigned at = (base + (h-1)*w*bytes) & 4194303;
                            REQUIRE(mem[at] == 0x91);
                            int64_t t = (int64_t)(h-1) << (8+i);
                            REQUIRE((v2_mip_sample(c, unit, &m, 0, t) & 0xffffff) == rgb332_reference(0x91));
                        }
                        before += size[k][i];
                    }
                }
            }
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x300808));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x7d800));
            unsigned port = start + (2u << 17);
            V2Mip m;
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AI88 | V2_REPLACE | V2_LINEAR));
            REQUIRE(v2_mip_level(c, unit, 2, &m) && !m.base);
            REQUIRE(v2_put(c, port, 0x40808000) && v2_put(c, port+512, 0xffff0040));
            REQUIRE(v2_mip_sample(c, unit, &m, 1024, 1024) == 0x6f6f6f6f);
            // Conventional word formats can take the same mip path.
            // Check a half-green sample at an edge, then restore AYIQ.
            for (unsigned fmt = V2_565; fmt <= V2_4444; fmt += 1 << 8) {
                REQUIRE(v2_put(c, chip + V2_TEX_MODE, fmt | V2_REPLACE | V2_LINEAR | V2_CLAMP_T | V2_CLAMP_S));
                unsigned green = fmt == V2_565 ? 0x7e0 : fmt == V2_1555 ? 0x83e0 : 0xf0f0;
                REQUIRE(v2_put(c, port, green));
                REQUIRE(v2_mip_sample(c, unit, &m, 1024, 0) ==
                        (fmt == V2_565 ? 0xff007f00u : 0x7f007f00u));
                REQUIRE(v2_put(c, V2_TRI, 0));
                REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == 0x07e0);
            }
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AYIQ | V2_REPLACE));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 8, 200u << 24));
            REQUIRE(v2_put(c, chip + V2_NCC1 + 8, 127u << 24));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 4*5, (100 << 18) | (477 << 9) | 257));
            REQUIRE(v2_put(c, chip + V2_NCC0 + 4*10, (500 << 18) | (9 << 9) | 492));
            REQUIRE(v2_put(c, port, 0x12b6fab6));
            REQUIRE(v2_mip_sample(c, unit, &m, 0, 0) == 0xfaffae00);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AYIQ | V2_REPLACE | V2_NCC_SELECT));
            REQUIRE(v2_mip_sample(c, unit, &m, 1024, 0) == 0x127f7f7f);
            REQUIRE(v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == 0x7bef);
        }
    }
    puts("TMU: RGB332, ARGB8332, AI88, AYIQ, both widths, 7 shapes, 9 levels, 2 TMUs and SLI OK");
}

// A single RGB palette also carries four packed six-bit channels.
// Write every index through each of the four I/Q register pairs.
static void palette_maps(V2Card *cards, V2Stream *s)
{
    configure(cards, 32, 16, true);
    for (unsigned phase = 0; phase < 2; ++phase) {
        V2Card *c = cards+phase;
        V2Surface surface;
        REQUIRE(v2_surface(c, &surface));
        REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR) && v2_put(c, V2_FBZ, V2_RGB));
        REQUIRE(v2_put(c, V2_AX+8, 16*16) && v2_put(c, V2_AX+20, 16*16));
        for (unsigned unit = 0; unit < 2; ++unit) {
            unsigned chip = 0x800u << unit, base = chip + V2_NCC0 + 16;
            REQUIRE(v2_put(c, V2_TEX_MODE, 0));
            REQUIRE(v2_put(c, base, 0x07765544));
            for (unsigned pair = 0; pair < 4; ++pair)
                for (unsigned i = 0; i < 256; ++i) {
                    unsigned rgb = (i*0x120943u + pair*0x2f5741u + unit*0xe0c7e5u) & 0xffffff;
                    unsigned data = 0x80000000u | ((i/2) << 24) | rgb;
                    unsigned other = c->palette[unit^1][i];
                    REQUIRE(v2_put(c, base + 8*pair + 4*(i%2), data));
                    REQUIRE(c->ncc[unit][0][4] == 0x07765544 && c->palette[unit^1][i] == other);
                    REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AP88 | V2_REPLACE));
                    REQUIRE(v2_mip_color(c, unit, (i << 8) | i) == ((i << 24) | rgb));
                    REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_P8 | V2_REPLACE));
                    REQUIRE(v2_mip_color(c, unit, i) == (0xff000000u | rgb));
                    unsigned argb = 0;
                    for (unsigned j = 0; j < 4; ++j) {
                        unsigned v = (rgb >> (6*j)) & 63;
                        argb |= (v*4 + v/16) << (8*j);
                    }
                    REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_P6666 | V2_REPLACE));
                    REQUIRE(v2_mip_color(c, unit, i) == argb);
                }
            // Palette lookup precedes filtering. Reprogram the palette
            // without downloading the index map a second time.
            unsigned tex = V2_TEX + unit*V2_TMU_APERTURE;
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_P8 | V2_REPLACE | V2_LINEAR));
            REQUIRE(v2_put(c, tex, 0x0100) && v2_put(c, tex+512, 0xfffe));
            REQUIRE(v2_put(c, base, 0x80ff0000) && v2_put(c, base+4, 0x8000ff00));
            REQUIRE(v2_put(c, base, 0xff0000ff) && v2_put(c, base+4, 0xff000000));
            V2Mip m;
            REQUIRE(v2_mip_level(c, unit, 0, &m));
            REQUIRE(v2_mip_sample(c, unit, &m, 256, 256) == 0xff3f3f3f);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_P8 | V2_REPLACE));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->frame[v2_index(&surface, 0, 0, phase)] == 0xf800);
            REQUIRE(v2_put(c, base+24, 0x800000ff));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->frame[v2_index(&surface, 0, 0, phase)] == 31);
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_AP88 | V2_REPLACE));
            REQUIRE(v2_put(c, tex, 0xfa010300) && v2_mip_level(c, unit, 0, &m));
            REQUIRE(v2_mip_sample(c, unit, &m, 0, 0) == 0x030000ff);
            REQUIRE(v2_mip_sample(c, unit, &m, 256, 0) == 0xfa00ff00);
        }
    }
    // A type 1 burst may target all eight aliases. Do not publish any
    // colour until the last dword of the packet has arrived.
    configure(cards, 32, 16, false);
    V2Card *c = cards;
    c->pci |= V2_PCI_FIFO;
    v2_fifo_setup(s, true);
    feed(c, s);
    REQUIRE(v2_put(c, V2_CMD, (8u << 16) | 0x8000 | ((V2_NCC0 + 16) << 1) | 1));
    for (unsigned i = 0; i < 8; ++i)
        REQUIRE(v2_put(c, V2_CMD+4*(i+1), 0xfc1234a0u + ((i/2) << 24) + i));
    REQUIRE(v2_put(c, V2_CMD_BUMP, 8));
    REQUIRE(!c->palette[0][248] && !c->palette[1][249]);
    REQUIRE(v2_put(c, V2_CMD_BUMP, 1));
    for (unsigned i = 0; i < 8; ++i)
        REQUIRE(c->palette[0][248+i] == 0x1234a0+i && c->palette[1][248+i] == 0x1234a0+i);
    puts("TMU: palette aliases, P8, A6R6G6B6, AP88, filtering, live updates and FIFO OK");
}

static void split_maps(V2Card *cards)
{
    // Texel offsets for square maps in the two independent chains.
    static const unsigned offsets[] = {0,0,65536,16384,69632,17408,69888,17472,69904};
    static const uint32_t lanes[] = {0x12345678,0x78563412,0x56781234,0x34127856};
    for (unsigned unit = 0; unit < 2; ++unit) {
        unsigned chip = 0x800u << unit, start = V2_TEX + V2_TMU_APERTURE*unit;
        configure(cards, 32, 16, true);
        for (unsigned phase = 0; phase < 2; ++phase) {
            V2Card *c = cards + phase;
            V2Surface surface;
            REQUIRE(v2_surface(c, &surface));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR) && v2_put(c, V2_FBZ, V2_RGB));
            REQUIRE(v2_put(c, V2_AX + 8, 16*16) && v2_put(c, V2_AX + 20, 16*16));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x7ffff));
            for (unsigned bytes = 1; bytes <= 2; ++bytes) {
                REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | (bytes == 2 ? V2_565 : V2_I8)));
                for (unsigned swap = 0; swap < 4; ++swap)
                for (unsigned i = 0; i < 9; ++i) {
                    unsigned port = start + (i << 17);
                    unsigned lod = (swap << 25) | (1u << 19) | ((i & 1) << 18) | (32 << 6);
                    unsigned addr = (4194304 - 8 + offsets[i]*bytes) & 4194303;
                    unsigned n = (256 >> i)*bytes;
                    if (n > 4) n = 4;
                    V2Mip m;
                    REQUIRE(v2_put(c, chip + V2_TLOD, lod));
                    REQUIRE(v2_mip_level(c, unit, i, &m) && m.base == addr && m.width == (256u >> i));
                    REQUIRE(!v2_tex_target(c, port));
                    uint64_t old = c->downloads;
                    REQUIRE(!v2_put(c, i == 8 ? port - 0x20000 : port + 0x20000, ~0u));
                    REQUIRE(c->downloads == old);
                    unsigned char *mem = (unsigned char *)c->texture[unit] + addr;
                    unsigned guard = mem[n];
                    REQUIRE(v2_put(c, port, lanes[0]));
                    REQUIRE(mem[n] == guard && c->downloads == old + n/bytes);
                    for (unsigned j = 0; j < n; ++j) REQUIRE(mem[j] == ((lanes[swap] >> (8*j)) & 255));
                    for (unsigned lane = 0; lane < 4; ++lane) {
                        REQUIRE(v2_host_write(c, port, ~lanes[0], 255u << (8*lane)));
                        for (unsigned j = 0; j < n; ++j) {
                            unsigned from = j ^ ((swap & 1) ? 3 : 0) ^ (swap & 2);
                            uint32_t value = from <= lane ? ~lanes[swap] : lanes[swap];
                            REQUIRE(mem[j] == ((value >> (8*j)) & 255));
                        }
                        REQUIRE(mem[n] == guard);
                    }
                }
            }
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | V2_565));
            for (unsigned parity = 0; parity < 2; ++parity) {
                unsigned lod = (1u << 19) | (parity << 18) | (32 << 6);
                REQUIRE(v2_put(c, chip + V2_TLOD, lod));
                for (unsigned i = parity; i <= 8; i += 2)
                    REQUIRE(v2_put(c, start + (i << 17), 0xf800u | i));
                for (unsigned low = 0; low <= 8; ++low) {
                    unsigned pick = (low & 1) == parity ? low : low < 8 ? low + 1 : 7;
                    REQUIRE(v2_put(c, chip + V2_TLOD, lod | (low << 2)));
                    REQUIRE(v2_put(c, V2_TRI, 0));
                    REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == (0xf800u | pick));
                }
            }
            // CVG manual, texture addressing example 3. The split
            // 8:1 byte chain starts LOD 4 at register address 0x10000.
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | V2_I8));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0xfbc0));
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x780810));
            V2Mip rect;
            REQUIRE(v2_mip_level(c, unit, 4, &rect) && rect.base == 0x80000 &&
                    rect.width == 16 && rect.height == 2);
            REQUIRE(v2_mip_level(c, unit, 6, &rect) && rect.base == 0x80020 &&
                    rect.width == 4 && rect.height == 1);
            REQUIRE(v2_mip_level(c, unit, 8, &rect) && rect.base == 0x80028);
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x7ffff));
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | V2_565));
            // An unsplit 16-bit upload may still require the slow path.
            REQUIRE(v2_put(c, chip + V2_TLOD, 1u << 25) && !v2_tex_target(c, start));
            REQUIRE(v2_put(c, start, lanes[0]));
            REQUIRE(c->texture[unit][V2_WORDS-4] == 0x3412 && c->texture[unit][V2_WORDS-3] == 0x7856);
            REQUIRE(v2_put(c, chip + V2_TLOD, 1u << 27) && !v2_put(c, start, 0));
        }
    }
    puts("TMU: split chains, adjacent sampling, swizzle and masked subword downloads OK");
}

static void multibase_maps(V2Card *cards)
{
    // Independent byte positions after subtracting each group's prefix.
    const unsigned at[] = {0x100000,0,0x40000,0x80000,0x80800,0x80a00,0x80a80,0x80aa0,0x80aa8};
    for (unsigned unit = 0; unit < 2; ++unit) {
        unsigned chip = 0x800u << unit, start = V2_TEX + V2_TMU_APERTURE*unit;
        configure(cards, 32, 16, true);
        for (unsigned phase = 0; phase < 2; ++phase) {
            V2Card *c = cards + phase;
            V2Surface surface;
            REQUIRE(v2_surface(c, &surface));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR) && v2_put(c, V2_FBZ, V2_RGB));
            REQUIRE(v2_put(c, V2_AX + 8, 16*16) && v2_put(c, V2_AX + 20, 16*16));
            REQUIRE(v2_put(c, chip + V2_TEX_MODE, V2_REPLACE | V2_565));
            REQUIRE(v2_put(c, chip + V2_TEX_BASE, 0x20000));
            REQUIRE(v2_put(c, chip + V2_BASE1, 0xffffc000));
            REQUIRE(v2_put(c, chip + V2_BASE2, 0x03000));
            REQUIRE(v2_put(c, chip + V2_BASE38, 0x0ac00));
            for (unsigned i = 0; i < 3; ++i) REQUIRE(!c->mipbase[unit^1][i]);
            REQUIRE(!v2_put(c, 0x400 + V2_BASE38, 0x70));
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x1000800));
            for (unsigned i = 0; i <= 8; ++i) {
                V2Mip m;
                REQUIRE(v2_mip_level(c, unit, i, &m) && m.base == at[i]);
                REQUIRE(v2_put(c, start + (i << 17), 0x07e0u | i));
                REQUIRE(c->texture[unit][at[i] >> 1] == (0x07e0u | i));
            }
            for (unsigned i = 0; i <= 8; ++i) {
                REQUIRE(v2_put(c, chip + V2_TLOD, 0x1000800 | (i << 2)));
                REQUIRE(v2_put(c, V2_TRI, 0));
                REQUIRE(c->frame[v2_index(&surface, 0, 0, phase)] == (0x07e0u | i));
            }
            V2Mip m;
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x1080800));
            REQUIRE(v2_mip_level(c, unit, 2, &m) && m.base == 0x38000);
            REQUIRE(v2_mip_level(c, unit, 4, &m) && m.base == 0x78000);
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x10c0800));
            REQUIRE(v2_mip_level(c, unit, 1, &m) && m.base == 0x3e0000);
            REQUIRE(v2_put(c, chip + V2_TLOD, 0x800));
            REQUIRE(v2_mip_level(c, unit, 1, &m) && m.base == 0x120000);
            REQUIRE(v2_put(c, V2_BASE1, 0x422));
            REQUIRE(c->mipbase[0][0] == 0x1088 && c->mipbase[1][0] == 0x1088);
        }
    }
    puts("TMU: all four base registers, wrapped prefixes, split offsets and per-board draws OK");
}

static void texture_test(void)
{
    V2Card *cards = calloc(2, sizeof *cards);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(cards && s);
    byte_maps(cards);
    packed_maps(cards);
    split_maps(cards);
    multibase_maps(cards);
    palette_maps(cards, s);
    unsigned tested = 0;
    const unsigned paths[] = {0x08000001, 0x08002401, 0x08003400};
    for (unsigned combine = 0; combine < 3; ++combine)
    for (unsigned k = 0; k < 64; ++k) {
        /* WB only, W0 only, both (TMU value takes precedence), or affine.
         * All coefficients are dyadic. No input conversion error is expected. */
        unsigned unit = k & 1, kind = k >> 4;
        unsigned mode = V2_565 | V2_REPLACE | ((k & 2) ? V2_LINEAR : 0) |
                        ((k & 12) << 4) | (kind ? V2_PERSPECTIVE : 0);
        unsigned wb = kind & 1, w0 = kind & 2;
        configure(cards, 32, 16, true);
        v2_fifo_setup(s, false);
        unsigned p = 0;
        v2_push(s, V2_CMD + 4*p++, 3 | (6 << 6) | (wb ? 8192 : 0) | (w0 ? 16384 : 0) | 32768 |
                (combine ? (1u << 28) | (1u << 10) : 0));
        static const unsigned xy[][2] = {{0,0},{32,0},{32,16},{0,0},{32,16},{0,16}};
        for (unsigned i = 0; i < 6; ++i) {
            float x = xy[i][0], y = xy[i][1], w = .5f + (x+y)/128;
            v2_push(s, V2_CMD + 4*p++, bits(x));
            v2_push(s, V2_CMD + 4*p++, bits(y));
            if (combine) {
                unsigned u = xy[i][0], v = xy[i][1];
                v2_push(s, V2_CMD + 4*p++, (7*u << 16) | ((245-14*v) << 8) | (11+3*u+5*v));
            }
            if (wb) v2_push(s, V2_CMD + 4*p++, bits(w0 ? .25f : w));
            if (w0) v2_push(s, V2_CMD + 4*p++, bits(w));
            v2_push(s, V2_CMD + 4*p++, bits(10.75f*x + .25f*y - 4));
            v2_push(s, V2_CMD + 4*p++, bits(15.5f*y - .5f*x - 3.25f));
        }
        v2_push(s, V2_INIT7, 0);
        for (unsigned phase = 0; phase < 2; ++phase) {
            V2Card *c = cards + phase;
            c->pci |= V2_PCI_FIFO;
            REQUIRE(v2_put(c, V2_TEX_MODE, V2_565));
            REQUIRE(v2_put(c, V2_TEX_MODE + (0x800u << unit), mode));
            REQUIRE(v2_put(c, V2_TEX_BASE, 0x7ffff)); /* wrap after four words */
            for (unsigned y = 0; y < 256; ++y) for (unsigned x = 0; x < 256; x += 2) {
                unsigned pair = tex_pattern(unit, x, y) | tex_pattern(unit, x+1, y) << 16;
                REQUIRE(v2_put(c, V2_TEX + unit*V2_TMU_APERTURE + 512*y + 2*x, pair));
            }
            REQUIRE(v2_put(c, V2_COLOR_PATH, paths[combine]));
            REQUIRE(v2_put(c, V2_FBZ, V2_RGB));
            feed(c, s);
            REQUIRE(c->fragments == 256 && c->fifo.packets[3] == 1 && c->triangles == 2);
        }
        uint16_t frame[32*16];
        REQUIRE(v2_scanout(cards, cards+1, frame, 32*16));
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 32; ++x) {
            REQUIRE(frame[y*32+x] == tex_reference(unit, mode, x+.5, y+.5, combine));
            ++tested;
        }
    }
    /* Reject unsupported LOD selection or a projection through zero
     * before either the colour or Z write. */
    V2Card *c = cards;
    unsigned flags = V2_565 | V2_REPLACE;
    REQUIRE(v2_put(c, V2_TEX_MODE, flags | V2_MIN_FILTER) && !v2_put(c, V2_TRI, 0));
    REQUIRE(v2_put(c, V2_TEX_MODE, flags | V2_MAG_FILTER) && !v2_put(c, V2_TRI, 0));
    REQUIRE(v2_put(c, V2_TEX_MODE, flags | V2_PERSPECTIVE));
    REQUIRE(v2_put(c, V2_W, 0) && !v2_put(c, V2_TRI, 0));
    REQUIRE(v2_put(c, V2_W, 1 << 30) && v2_put(c, V2_W + 32, (uint32_t)-(1 << 27)));
    REQUIRE(!v2_put(c, V2_TRI, 0) && c->fragments == 256 && c->triangles == 2);
    REQUIRE(v2_put(c, V2_W + 32, 1 << 27) && !v2_put(c, V2_TRI, 0));
    REQUIRE(v2_put(c, V2_W + 32, 0) && v2_put(c, V2_S + 32, INT32_MIN));
    REQUIRE(!v2_put(c, V2_TRI, 0) && c->fragments == 256 && c->triangles == 2);
    // A negative or exactly zero 1/W may only occur in a submitted
    // triangle when tclampw is set. Project positive samples normally.
    configure(cards, 32, 16, false);
    REQUIRE(v2_put(c, V2_AX + 8, 4*16) && v2_put(c, V2_AX + 20, 4*16));
    REQUIRE(v2_put(c, V2_FBZ, V2_RGB) && v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR));
    REQUIRE(v2_put(c, V2_TEX_MODE, V2_565 | V2_REPLACE | V2_PERSPECTIVE));
    REQUIRE(v2_put(c, V2_TEX, 0x07e0f800) && v2_put(c, V2_S, 1 << 17));
    REQUIRE(v2_put(c, V2_W, 3 << 28) && v2_put(c, V2_W + 32, 0xe0000000u));
    REQUIRE(!v2_put(c, V2_TRI, 0) && !c->fragments);
    REQUIRE(v2_put(c, V2_TEX_MODE, V2_565 | V2_REPLACE | V2_PERSPECTIVE | V2_CLAMP_W));
    REQUIRE(v2_put(c, V2_TRI, 0));
    REQUIRE(c->frame[0] == 0x07e0 && c->frame[1] == 0xf800 && c->frame[2] == 0xf800);
    REQUIRE(v2_put(c, V2_W + 32, 0xa0000000u) && v2_put(c, V2_TRI, 0));
    REQUIRE(c->frame[0] == 0xf800 && c->frame[1] == 0xf800);
    REQUIRE(v2_put(c, V2_TEX_MODE, V2_565 | V2_REPLACE | V2_PERSPECTIVE));
    REQUIRE(!v2_put(c, V2_TRI, 0));
    printf("TMU: %u projective/affine samples, both units, filters, replace and both RGB products OK\n", tested);
    free(cards);
    free(s);
}
