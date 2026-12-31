// Analytic reference for spatial filtering. Each mip stores a different
// grey and lights the first quarter of U, V or W in the matching channel.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { VOLUME_SPAN_WORDS = 4681, VOLUME_SPAN_CASES = 16 };

static void volume_span8(RS8PS20State *s, unsigned mode, unsigned base, uint32_t *pixels, unsigned test)
{
    static const unsigned limits[VOLUME_SPAN_CASES] = {1,2,4,8,16,16,16,10,16,16,16,16,16,16,16,16};
    spatial_program8(s,mode,SPATIAL_VOLUME);
    RS8PSMap *m = &s->base.map[0];
    m->stage.min = 3;
    m->stage.mag = 2;
    m->stage.mip = 3;
    rs8_set_anisotropy(&m->stage,limits[test]);
    if (test == 8) rs8_set_levels(&m->stage,0x3f000000,0); // +0.5
    if (test == 9) rs8_set_levels(&m->stage,0,2);
    if (test == 10) m->stage.mip = 1;
    m->depth = 16;
    m->address_w = test >= 11 ? test - 10 : 3;
    m->border = 0xff000000;
    RS8Image *im = m->face;
    *im = (RS8Image){.width=16,.height=16,.format=RS8_8888};
    unsigned at = 0;
    for (unsigned i = 0, n = 16; n; ++i, n >>= 1) {
        assert(rs8_append_level(im,base+4*at,4*n));
        unsigned grey = 0xff000000u | ((16 + 32*i)*0x010101u);
        for (unsigned z = 0; z < n; ++z) for (unsigned y = 0; y < n; ++y)
            for (unsigned x = 0; x < n; ++x)
                pixels[at++] = grey + (x < n/4 ? 0x400000 : 0) +
                               (y < n/4 ? 0x004000 : 0) + (z < n/4 ? 0x000040 : 0);
    }
    assert(at == VOLUME_SPAN_WORDS && rs8_volume_valid(im,16,base,base+4*at));
}

static RS8Color volume_span_coord8(unsigned test, float t)
{
    RS8Color c = {.5f,.5f,test >= 11 ? 0.f : .5f,1.f};
    if (test == 7) c.x += .75f*t;
    c[test == 5 ? 0 : test == 6 ? 1 : 2] += t;
    return c;
}

// One pixel covers a whole axis and the second is just beyond it.
// At 10x a (12,0,16) texel step gives ten taps at level one. On U,
// one tap gets the full 64 and the second gets 60%, giving 10.24.
static unsigned volume_span_rgb8(unsigned test, unsigned row)
{
    static const unsigned grey[] = {144,112,80,48,16,16,16,48,32,80,16};
    if (test >= 11) {
        static const unsigned lo[] = {16,32,48,16,32}, hi[] = {16,0,0,0,0};
        return (test == 14 ? 0x080808 : 0x101010) + (row ? hi : lo)[test-11];
    }
    unsigned base = grey[test]*0x10101u;
    if (row || test < 2) return base;
    return base + (test == 5 ? 0x100000 : test == 6 ? 0x1000 : test == 7 ? 0x0a0010 : 0x10);
}
