// Independent point, bilinear and trilinear expectations. A negative
// tap denotes the border only while addressing, never a memory offset.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_address_modes(void)
{
    RS8Stage s = {.u=4, .v=3, .min=2, .mag=2, .mip=3};
    unsigned colors[] = {0x20406080, 0, 0x88aaccee, 0x10203040};
    RS8Image im = {.width=3, .height=1, .format=RS8_8888, .levels=2, .offset={0,12}, .pitch={12,4}};
    const unsigned border = 0xa0806040;
    rs8_set_border(&s, border);
    assert(rs8_address_valid(&s) && rs8_border(s.u, s.v) == border);
    assert(!rs8_address_valid(&(RS8Stage){.u=6, .v=4}));
    assert(!rs8_address_valid(&(RS8Stage){.u=0x10001, .v=3}));
    assert(!rs8_address_valid(&(RS8Stage){.u=4, .v=0}));
#define TAP8(x,y,lod) rs8_pack(rs8_filter((const uint8_t *)colors, &im, &s, (RS8UV){x,y}, lod))
    assert(TAP8(0, -.25f, 0) == 0x60606060);
    assert(TAP8(0, 0, .5f) == 0x5c585450);
    assert(TAP8(-1, 0, 0) == border);
    assert(TAP8(1e30f, 0, 1) == border);
    assert(TAP8(-1e30f, 0, 1) == border);
    s.v = 4;
    rs8_set_border(&s, border);
    assert(TAP8(0, 0, 0) == 0x80706050);
    s.u = 2;
    rs8_set_border(&s, border);
    assert(TAP8(-.5f, 1.f, 0) == 0x50403020);
    s.v = 5;
    rs8_set_border(&s, border);
    assert(s.u == 2 && s.v == 5);
    assert(TAP8(-1, .5f, 0) == colors[2]);
    assert(TAP8(-4097, .5f, 0) == colors[2]);
    assert(TAP8(4096, .5f, 0) == colors[0]);
    s.mag = 1;
    assert(TAP8(4097.125f, .5f, 0) == colors[2]);
    assert(TAP8(-4097.875f, .5f, 0) == colors[0]);
    s.u = 5;
    assert(TAP8(-.125f, -1, 0) == colors[0]);
    assert(TAP8(-2.125f, -1, 0) == colors[2]);
    assert(TAP8(-1e30f, 0, 0) == colors[2]);
    im = (RS8Image){.width=1, .height=1, .format=RS8_DXT5, .levels=1, .pitch={16}};
    colors[0] = 0xff;
    colors[1] = colors[3] = 0;
    colors[2] = 0xf800;
    s.mag = 2;
    s.v = 4;
    rs8_set_border(&s, 0x01010000);
    assert(TAP8(0, 0, 0) == 0x80800000);
    assert(TAP8(0, -4096.f, 0) == 0x01010000);
    assert(TAP8(0, .5f, 0) == 0xffff0000);
#undef TAP8
    puts("RS-GPU: mirror, mirror once, ARGB border, DXT5 and independent mip taps OK");
}
