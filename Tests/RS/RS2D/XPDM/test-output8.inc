// Verify protected bits in the actual destination, including re-dithering
// hazards and a depth write in the absence of any writable color channel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

// A8R8G8B8 is an opt-in interpretation of the 32-bit offscreen plane.
// Changing back to XRGB must restore implicit, opaque destination alpha.
static void alpha_target_test(ND2 *d)
{
    Machine *m = d->context;
    uint32_t *p = (uint32_t *)d->gpu + ND2_GPU_WORDS;
    unsigned active = d->state.active;
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=1024, .height=8,
                   .right=1024, .bottom=8, .clear=1, .background=0x40204080};
    assert(issue8(d, &q, RS8_ARGB | RS8_CLEAR) == ND2_INVALID);
    q.version = RS8_VERSION_XRGB;
    d->state.active = ND2_RGB565;
    assert(issue8(d, &q, RS8_ARGB | RS8_CLEAR) == ND2_INVALID);
    d->state.active = ND2_XRGB;
    assert(issue8(d, &q, RS8_ARGB | RS8_END) == ND2_INVALID);
    assert(issue8(d, &q, RS8_ARGB | RS8_PROBE) == ND2_INVALID);
    assert(issue8(d, &q, RS8_ARGB | RS8_CLEAR) == ND2_OK);
    for (unsigned i = 0; i < 8*1024; ++i) assert(p[i] == q.background);
    q.left = q.top = 1;
    q.right = q.bottom = 7;
    q.background = 0x80806030;
    assert(issue8(d, &q, RS8_ARGB | RS8_CLEAR) == ND2_OK);
    assert(p[0] == 0x40204080 && p[1025] == q.background && p[1031] == 0x40204080);

    typedef struct { float x, y, z, w; uint32_t color; } V;
    V v[] = {{0,0,.5f,1,0}, {8,0,.5f,1,0}, {0,8,.5f,1,0}, {8,8,.5f,1,0}};
    for (unsigned j = 0; j < 4; ++j) v[j].color = 0x80ff8000;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    q = (RS8Packet){.size=sizeof q, .version=RS8_VERSION_XRGB, .cards=1, .width=8, .height=8,
                    .fvf=0x44, .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .primitive=RS8_STRIP,
                    .count=2, .style={.cull=1,.shade=2,.blend=1,.source=7,.destination=1}};
    for (unsigned channels = 0; channels < 16; ++channels) {
        q.output = channels | 16;
        uint32_t mask = (channels&1 ? 0xff0000 : 0) | (channels&2 ? 0xff00 : 0) |
                        (channels&4 ? 0xff : 0) | (channels&8 ? 0xff000000u : 0);
        for (unsigned i = 0; i < 8*1024; ++i) p[i] = 0x40204080;
        assert(issue8(d, &q, RS8_DRAW | RS8_OUTPUT | RS8_ARGB) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            assert(p[y*1024+x] == ((0x20402000 & mask) | (0x40204080 & ~mask)));
    }
    assert(issue8(d, &q, RS8_DRAW) == ND2_OK && p[0] == 0xff8000);
    // The red and green channels use the original destination alpha.
    // Exercise all alpha operations separately and both constant factors.
    static const struct { unsigned op, src, dst, result; } cases[] = {
        {1,2,2,192}, {2,2,2,64}, {3,1,2,64}, {4,1,1,64}, {5,1,1,128},
        {1,14,15,96}, {1,7,5,64}, {2,2,14,96}, {3,2,1,0}, {1,11,1,128}
    };
    RS8Output9 ext = {.factor=0x80502010};
    q.output = 0x5343;
    unsigned command = RS8_DRAW | RS8_OUTPUT9 | RS8_ARGB;
    for (unsigned n = 0; n < sizeof cases/sizeof *cases; ++n) {
        ext.channels = 0x1f | rs8_alpha_channels(cases[n].op, cases[n].src, cases[n].dst);
        memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
        for (unsigned i = 0; i < 8*1024; ++i) p[i] = 0x40204080;
        assert(issue8(d, &q, command) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            assert(p[y*1024+x] == ((cases[n].result << 24) | 0x402000));
    }
    assert(issue8(d, &q, command & ~RS8_ARGB) == ND2_INVALID);
    q.output = ext.channels;
    assert(issue8(d, &q, RS8_DRAW | RS8_OUTPUT | RS8_ARGB) == ND2_INVALID);
    q.output = 0x5343;
    const unsigned invalid[] = {0x1201f, 0x1261f, 0x1011f, 0x1d11f, 0xc211f, 0x8021211f, 0x1219f};
    for (unsigned i = 0; i < sizeof invalid/sizeof *invalid; ++i) {
        ext.channels = invalid[i];
        memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
        assert(issue8(d, &q, command) == ND2_INVALID);
    }
    q.style.blend = 0;
    ext.channels = 0x1211f;
    memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
    assert(issue8(d, &q, command) == ND2_INVALID);
    assert(issue8(d, &q, RS8_DRAW | RS8_ARGB) == ND2_OK && p[0] == 0x80ff8000);
    d->state.active = active;
    puts("RS-GPU A8R8G8B8 clears, destination alpha, 1024 masked samples and XRGB switch OK");
}

// (2,2) has screen weights 1/2, 1/4, 1/4. RHW 1,3,3 changes
// the last two weights to 3/8 each. Only legacy fixed-function
// Gouraud applies those weights to the fog byte. Z stays linear.
static void legacy_color_test(ND2 *d)
{
    Machine *m = d->context;
    uint32_t *p = (uint32_t *)d->gpu + ND2_GPU_WORDS;
    unsigned active = d->state.active, at = 2*ND2_GPU_PITCH + 2;
    typedef struct { float x, y, z, rw; uint32_t color, extra; float u, v; } V;
    V v[] = {{0,0,0,1,0,0,0,0}, {8,0,1,3,0xe0e08040,0xe0000000,0,0},
             {0,8,1,3,0xe0e08040,0xe0000000,0,0}};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION_XRGB, .cards=1, .width=8, .height=8,
                   .fvf=0x1c4, .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v,
                   .primitive=RS8_SINGLE, .count=1,
                   .image={1,1,RS8_8888,1,.offset={XPDM_HEAP},.pitch={4}},
                   .style={.z=1,.write_z=1,.compare_z=8,.cull=1,.shade=2,
                           .stage={.u=1,.v=1,.mag=1,.min=1,.color=4,.color1=2,.alpha=4,.alpha1=2}}};
    memset((uint8_t *)d->pixels + XPDM_HEAP, 255, 4);
    unsigned first = 0;
    for (unsigned legacy = 0; legacy < 2; ++legacy) {
        rs8_configure_raster(legacy ? "legacy" : "standard", NULL, NULL, NULL);
        d->state.active = ND2_XRGB;
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        unsigned rgb = legacy ? 0xa86030 : 0x704020;
        assert(issue8(d, &q, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == rgb);
        assert(d->gpu[ND2_GPU_WORDS + at] == 32768);
        RS8Packet r = q;
        r.style.test = 1;
        r.style.compare = 5;
        r.style.reference = 128;
        p[at] = 0;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == (legacy ? rgb : 0));
        r = q;
        r.style.shade = RS8_SHADE_PERSPECTIVE;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == 0xa86030);
        r.style.shade = 1;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && !(p[at] & 0xffffff));
        assert(issue8(d, &q, RS8_DRAW | RS8_ARGB) == ND2_OK && p[at] == 0x70704020);
        d->state.active = ND2_RGB565;
        r = q;
        r.version = RS8_VERSION;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK);
        if (!legacy) first = d->gpu[at];
        assert(first && first == d->gpu[at]);
        d->state.active = ND2_XRGB;
        r = q;
        V white[3];
        memcpy(white, v, sizeof v);
        for (unsigned i = 0; i < 3; ++i) white[i].color = 0xffffffff;
        memcpy(m->pages[1] + 0x201, white, sizeof white);
        r.style.fog = 1;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == (legacy ? 0xa8a8a8 : 0x707070));
        assert(d->gpu[ND2_GPU_WORDS + at] == 32768);
        r.style.shade = RS8_SHADE_PERSPECTIVE;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == 0x707070);
        r.style.shade = 1;
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == 0x707070);
        for (unsigned i = 0; i < 3; ++i) white[i].rw = 0;
        memcpy(m->pages[1] + 0x201, white, sizeof white);
        r = q;
        r.image = (RS8Image){0};
        assert(issue8(d, &r, RS8_DRAW) == ND2_OK && (p[at] & 0xffffff) == 0xffffff);
    }
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    d->state.active = active;
}

static void output_test(ND2 *d)
{
    alpha_target_test(d);
    legacy_color_test(d);
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    Vertex v[4] = {{0,0,.25f,1,0}, {8,0,.25f,1,0}, {0,8,.25f,1,0}, {8,8,.25f,1,0}};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=8, .height=8,
                   .fvf=0x44, .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v,
                   .primitive=RS8_STRIP, .count=2, .style={.z=1,.write_z=1,.compare_z=8,.shade=2,.cull=1}};
    assert(issue8(d, &q, RS8_OUTPUT_PROBE) == ND2_OK);
    assert(issue8(d, &q, RS8_OUTPUT | RS8_CLEAR) == ND2_INVALID);
    assert(issue8(d, &q, RS8_OUTPUT | RS8_END) == ND2_INVALID);
    // Fixed expected values catch drift shared by the CPU and Metal.
    // Check the RGB-only and masked depth paths with both matrices.
    const unsigned modes[] = {RS8_GLIDE_2X2, RS8_GLIDE_4X4};
    const uint16_t fine[] = {0x5398, 0x53b9, 0x5bb9, 0x5399};
    const uint16_t bayer[] = {
        0x5398,0x5398,0x5398,0x53b9, 0x5bb9,0x5398,0x5bb9,0x5398,
        0x5398,0x5bb9,0x5398,0x5399, 0x5bb9,0x5398,0x5bb9,0x5398
    };
    for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < 3; ++j) {
        for (unsigned k = 0; k < 4; ++k) v[k].color = j ? 0x80000000 : 0x805573c9;
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        RS8Packet r = q;
        r.style.dither = modes[i];
        r.style.blend = !!j;
        r.style.source = 5;
        r.style.destination = 6;
        r.output = 16 | (j == 2 ? 0 : 15);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            d->gpu[y*ND2_GPU_PITCH+x] = 0x5399;
            d->gpu[ND2_GPU_WORDS+y*ND2_GPU_PITCH+x] = 0xffff;
        }
        assert(issue8(d, &r, RS8_DRAW | RS8_OUTPUT) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            unsigned k = (y&3)*4 + (x&3);
            unsigned value = i ? bayer[k] : fine[(y&1)*2+(x&1)];
            if (j == 1) value = i && (k == 0 || k == 10) ? 0x29cc : 0x29cd;
            if (j == 2) value = 0x5399;
            assert(d->gpu[y*ND2_GPU_PITCH+x] == value);
            assert(d->gpu[ND2_GPU_WORDS+y*ND2_GPU_PITCH+x] == 16384);
        }
    }
    for (unsigned i = 0; i < 4; ++i) v[i].color = 0xffed5c97;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    unsigned command = RS8_DRAW | RS8_OUTPUT;
    for (unsigned wide = 0; wide < 2; ++wide) {
        q.version = wide ? RS8_VERSION_XRGB : RS8_VERSION;
        uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
        unsigned initial = wide ? 0x264365 : 0x2a2c;
        for (unsigned bits = 0; bits < 32; ++bits) {
            unsigned enabled = bits & 15;
            q.style.dither = bits >> 4;
            q.output = enabled | 16;
            unsigned rgb = (enabled & 1 ? (wide ? 0xff0000 : 0xf800) : 0) |
                           (enabled & 2 ? (wide ? 0xff00 : 0x7e0) : 0) |
                           (enabled & 4 ? (wide ? 0xff : 0x1f) : 0);
            for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
                unsigned at = y*ND2_GPU_PITCH+x;
                if (wide) xrgb[at] = initial;
                else d->gpu[at] = (uint16_t)initial;
                d->gpu[ND2_GPU_WORDS+at] = 0xffff;
            }
            assert(issue8(d, &q, command) == ND2_OK);
            for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
                unsigned at = y*ND2_GPU_PITCH+x;
                unsigned value = wide ? xrgb[at] : d->gpu[at];
                unsigned src = wide ? 0xed5c97 : q.style.dither ?
                    v2_dither(0xed5c97, x, y, false) : v2_rgb(0xed5c97);
                assert(value == ((src & rgb) | (initial & ~rgb)));
                assert(d->gpu[ND2_GPU_WORDS+at] == 16384);
            }
        }
    }
    q.output = 0xf;
    assert(issue8(d, &q, command) == ND2_INVALID);
    q.output = 0x6f;
    assert(issue8(d, &q, command) == ND2_INVALID);
    q.output = 0x8000001f;
    assert(issue8(d, &q, command) == ND2_INVALID);
    assert(issue8(d, &q, RS8_DRAW) == ND2_OK); // stale clear depth on a legacy draw
    for (unsigned i = 0; i < 4; ++i) v[i].color = 0xff60c020;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    const unsigned expected[] = {0x80f060,0x409000,0x20,0x203020,0x60c040};
    for (unsigned j = 0; j < 5; ++j) {
        uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
        xrgb[0] = 0x203040;
        q.style.blend = 1;
        q.style.source = j >= 3 ? 1 : 7;
        q.style.destination = j >= 3 ? 1 : 2;
        q.output = ((j+1) << 4) | 15;
        assert(issue8(d, &q, command) == ND2_OK && xrgb[0] == expected[j]);
    }
    RS8Color a = {.25f,.75f,.5f,.625f}, b = {.25f,.25f,.25f,.5f};
    assert(rs8_blend_weight(7,a,b,0).x == .5f && rs8_blend_weight(8,b,a,0).w == .375f);
    assert(rs8_blend_weight(11,a,b,0).x == .5f && rs8_blend_weight(11,a,b,0).w == 1.f);
    // For each axis the steepest slope is 1/16 per pixel. The offset
    // 1/16 - 2*1/16 moves the surface forward by exactly 1/16.
    assert(issue8(d, &q, RS8_OUTPUT9_PROBE) == ND2_OK);
    command = RS8_DRAW | RS8_OUTPUT9;
    q.style.source = 14;
    q.style.destination = 15;
    q.output = 0x5343;
    assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID);
    assert(issue8(d, &q, command | RS8_OUTPUT) == ND2_INVALID);
    assert(issue8(d, &q, RS8_CLEAR | RS8_OUTPUT9) == ND2_INVALID);
    RS8Output9 ext = {0x1e,0x3d800000,0xc0000000,0xff40c080};
    uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
    for (unsigned axis = 0; axis < 2; ++axis) {
        for (unsigned i = 0; i < 4; ++i) {
            float u = axis ? v[i].y : v[i].x, t = axis ? v[i].x : v[i].y;
            v[i].z = .25f + (4*u + t) / 64.f;
            v[i].color = 0xffffffff;
        }
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            xrgb[y*ND2_GPU_PITCH+x] = 0x220000;
        assert(issue8(d, &q, command) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            unsigned at = y*ND2_GPU_PITCH+x;
            unsigned n = 12 + (axis ? 4*y+x : 4*x+y);
            assert(xrgb[at] == 0x22c080);
            assert(d->gpu[ND2_GPU_WORDS+at] == (n*65535+32)/64);
        }
    }
    ext.bias = 0x7fc00000;
    memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
    assert(issue8(d, &q, command) == ND2_INVALID);
    ext.bias = 0;
    ext.slope = 0xff800000;
    memcpy(m->pages[1] + 0x343, &ext, sizeof ext);
    assert(issue8(d, &q, command) == ND2_INVALID);
    q.output = 0;
    assert(issue8(d, &q, command) == ND2_INVALID);
    q.output = UINT32_MAX - 7;
    assert(issue8(d, &q, command) == ND2_INVALID);
    puts("RS-GPU: 128 depth offsets on both axes, blend factor and retained red exact");
    puts("RS-GPU: 4096 masked pixels, retained D16, dither and five color operations OK");
}
