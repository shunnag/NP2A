// Build matrices with known singular values by rotating each side of
// a diagonal matrix independently. Only the texture rotation may change
// the direction of a filtered span.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_aniso8(void)
{
    static const float axes[][2] = {{1, 0}, {0, 1}, {.6f, .8f}, {-.8f, .6f}};
    for (unsigned i = 0; i < 4; ++i) for (unsigned j = 0; j < 4; ++j)
    for (unsigned major = 8; major <= 16; major += 8)
    for (unsigned cap = 1; cap <= 16; ++cap) for (unsigned minor = 0; minor <= major; ++minor) {
        float u = axes[i][0], v = axes[i][1], x = axes[j][0], y = axes[j][1];
        RS8Color g = {(major*u*x + minor*v*y)/32, (major*v*x - minor*u*y)/8,
                      (major*u*y - minor*v*x)/32, (major*v*y + minor*u*x)/8};
        RS8AnisoSpan p = rs8_aniso_span(g, 32, 8, cap);
        unsigned taps = (unsigned)fmin(cap, ceil((double)major / (minor ? minor : 1)));
        assert(p.taps == taps);
        if (taps == 1) continue;
        double dx = p.delta.x * 32, dy = p.delta.y * 8;
        assert(fabs(dx*v - dy*u) < .00001 && fabs(hypot(dx, dy)*taps - major) < .00001);
        assert(fabs(p.lod - log2(fmax(minor, (double)major/taps))) < .00001);
    }
    assert(rs8_aniso_span((RS8Color){0,0,0,0}, 8, 8, 8).taps == 1);
    assert(rs8_aniso_span((RS8Color){NAN,0,1,1}, 8, 8, 8).taps == 1);
    assert(rs8_aniso_span((RS8Color){1.e30f,0,0,0}, 8, 8, 8).taps == 1);
    assert(rs8_aniso_span((RS8Color){4,0,0,0}, 8, 8, ~0u).taps == 16);
    uint32_t pixels[] = {0xff000000,0xff000000,0xff808080,0xff808080,0xff00ff00,0xff00ff00,0xff0000ff};
    RS8Image im = {.width=4, .height=1, .levels=3, .format=RS8_8888, .pitch={16,8,4}, .offset={0,16,24}};
    RS8Stage s = {.u=1, .v=3, .mag=1, .min=3, .mip=3};
    RS8UV uv = {.5f, .5f};
    RS8Color g = {1,0,0,0};
#define AF_READ(bias) rs8_pack(rs8_filter_grad((const uint8_t *)pixels, &im, &s, uv, 2.f, g, bias))
    assert(AF_READ(0) == 0xff0000ff);
    rs8_set_anisotropy(&s, 2);
    assert(AF_READ(0) == 0xff00ff00 && AF_READ(.5f) == 0xff008080);
    rs8_set_anisotropy(&s, 4);
    assert(AF_READ(0) == 0xff404040);
    rs8_set_sampler(&s, 0, 1);
    assert(AF_READ(0) == 0xff1c1c1c);
    rs8_set_levels(&s, 0x3f000000, 0);
    assert(AF_READ(1.f) == 0xff008080);
    rs8_set_levels(&s, 0, 2);
    assert(AF_READ(-1.f) == 0xff0000ff);
    s.mip = 1;
    s.u = 4;
    uv.x = 0.f;
    rs8_set_sampler(&s, 0xffff0000, 0);
    assert(AF_READ(0) == 0xff800000);
    rs8_set_anisotropy(&s, ~0u);
    assert(s.min == RS8_MIN_LIMIT);
    rs8_set_anisotropy(&s, 0);
    assert(s.min == 3);
    s.min = 2;
    rs8_set_anisotropy(&s, 8);
    assert(s.min == 2);
#undef AF_READ
    puts("RS-GPU: anisotropic axes, limits, bias, trilinear, sRGB and border taps OK");
}
