// Compare the shared byte tables against the transfer equations, not
// the other renderer. Then exercise Clear through the packet boundary.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_srgb8(ND2 *d)
{
    for (unsigned i = 0; i <= 510; ++i) {
        double t = i / 510.;
        double reference = t <= .04045 ? t / 12.92 : pow((t + .055) / 1.055, 2.4);
        if (i & 1) {
            float first = rs8_linear[i], last = nextafterf(first, 0);
            assert(last < reference && first >= reference);
            assert(rs8_srgb_byte(last) == i / 2 && rs8_srgb_byte(first) == i / 2 + 1);
        } else {
            assert(rs8_linear[i] == (float)reference);
            unsigned pixel = 0x57000000 | (i / 2) * 0x010101;
            RS8Color c = rs8_linear_rgb(rs8_rgba(pixel));
            assert(c.x == (float)reference && c.w == rs8_rgba(pixel).w);
            assert(rs8_pack(rs8_srgb_output(c)) == pixel);
        }
    }
    assert(rs8_srgb_byte(-10) == 0 && rs8_srgb_byte(10) == 255);
    for (unsigned i = 0; i < 65536; ++i) {
        float t = i / 65535.f;
        double code = t <= .0031308 ? 12.92 * t : 1.055 * pow(t, 1./2.4) - .055;
        assert(rs8_srgb_byte(t) == (unsigned)(255 * code + .5));
    }
    uint32_t colors[] = {0x80804020, 0x40000000, 0xffffffff, 0x80000000};
    RS8Image im = {.width=2, .height=2, .levels=1, .format=RS8_8888, .pitch={8}};
    RS8Stage s = {.u=4, .v=3, .min=2, .mag=2, .mip=1};
    rs8_set_sampler(&s, 0x53123456, 1);
    assert(rs8_address_valid(&s));
#define SRGB_TAP(x,y) rs8_pack(rs8_filter((const uint8_t *)colors, &im, &s, (RS8UV){x,y}, 0))
    assert(SRGB_TAP(.25f,.25f) == 0x80370d04);
    assert(SRGB_TAP(.375f,.75f) == 0xdfbfbfbf);
    assert(SRGB_TAP(-1,.25f) == 0x53123456);
    im.format = RS8_L8;
    assert(SRGB_TAP(.25f,.25f) == 0xff202020);
#undef SRGB_TAP
    s.v |= RS8_SRGB_READ;
    assert(!rs8_address_valid(&s));
    s.v &= ~RS8_SRGB_READ;
    s.u |= 0x200;
    assert(!rs8_address_valid(&s));
    unsigned saved = d->state.active;
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=8, .height=8,
                   .right=8, .bottom=8, .clear=1, .background=0x40204080};
    assert(issue8(d, &q, RS8_SRGB_WRITE | RS8_CLEAR) == ND2_INVALID);
    q.version = RS8_VERSION_XRGB;
    d->state.active = ND2_XRGB;
    assert(issue8(d, &q, RS8_SRGB_WRITE | RS8_END) == ND2_INVALID);
    uint32_t *p = (uint32_t *)d->gpu + ND2_GPU_WORDS;
    assert(issue8(d, &q, RS8_SRGB_WRITE | RS8_CLEAR) == ND2_OK && p[0] == 0x6389bc);
    assert(issue8(d, &q, RS8_SRGB_WRITE | RS8_ARGB | RS8_CLEAR) == ND2_OK && p[0] == 0x406389bc);
    assert(issue8(d, &q, RS8_ARGB | RS8_CLEAR) == ND2_OK && p[0] == 0x40204080);
    d->state.active = saved;
    puts("RS-GPU sRGB transfer, rounding boundaries, filtering and ARGB clear OK");
}
