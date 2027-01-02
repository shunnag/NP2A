// Direct3D table fog on untextured, pretransformed input.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_pixel_fog(ND2 *d)
{
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    Vertex v[4];
    for (unsigned i = 0; i < 4; ++i)
        v[i] = (Vertex){(i&1)*8.f-.5f, (i>>1)*8.f-.5f, i&1, i&1 ? .5f : 1.f, 0xff0000ff};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=8, .height=8,
                   .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .fvf=0x44,
                   .primitive=RS8_STRIP, .count=2,
                   .style={.shade=2,.cull=1,.fog=0x4ff9,.fog_color=0xff0000}};
    d->state.active = ND2_RGB565;
    d->state.mode = 2;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    unsigned cmd = RS8_DRAW | RS8_TABLE_FOG;
    BYTE *params = (BYTE *)m->pages + 0xff9;
    for (unsigned mode = 1; mode < 8; ++mode) {
        if (mode == 4) continue;
        BOOL eye = mode & RS8_FOG_W;
        RS8PixelFog p = {mode, eye ? 0x3f800000 : 0, eye ? 0x40000000 : 0x3f800000, 0x3f000000};
        memcpy(params, &p, sizeof p);
        assert(issue8(d, &q, cmd) == ND2_OK);
        for (unsigned i = 0; i < 64; ++i) {
            double u = (i%8 + .5)/8, depth = eye ? 1/(1-u/2) : u, t = depth/2;
            double f = (mode & 3) == 1 ? exp(-t) : (mode & 3) == 2 ? exp(-t*t) : (eye ? 2 : 1) - depth;
            unsigned blue = (unsigned)(255*f+.5), red = 255 - blue;
            assert(d->gpu[(i/8)*ND2_GPU_PITCH + i%8] == ((red >> 3) << 11 | (blue >> 3)));
        }
    }
    // The last pass used linear eye-space fog. Keep its RGB but write
    // independent integer Z. An equal-depth retry must not change it.
    RS8Packet g = q;
    g.style.z = RS8_GLIDE_Z + 1;
    g.style.write_z = 1;
    g.style.bias = 19;
    g.style.compare_z = 8;
    uint16_t row[8];
    memcpy(row, d->gpu, sizeof row);
    assert(issue8(d, &g, cmd) == ND2_OK);
    for (unsigned i = 0; i < 64; ++i) {
        unsigned off = (i/8)*ND2_GPU_PITCH + i%8;
        assert(d->gpu[off] == row[i%8]);
        assert(d->gpu[ND2_GPU_WORDS+off] == 4096 + 8192*(i%8) + 19);
    }
    g.style.compare_z = 2;
    g.style.fog_color = 0xff00;
    assert(issue8(d, &g, cmd) == ND2_OK);
    for (unsigned i = 0; i < 8; ++i)
        assert(!memcmp(d->gpu + i*ND2_GPU_PITCH, row, sizeof row));
    for (unsigned z = 2; z <= 5; ++z) {
        g.style.z = RS8_GLIDE_Z + z;
        assert(issue8(d, &g, cmd) == ND2_INVALID);
    }
    g.style.z = RS8_GLIDE_Z + 1;
    for (unsigned mode = 1; mode < 7; ++mode) {
        memcpy(params, &mode, sizeof mode);
        assert(issue8(d, &g, cmd) == ND2_INVALID);
    }
    // Include every change of the range-reduction exponent. Keep a
    // one-ULP bound before colour conversion and test the saturated tail.
    float previous = 1.f;
    for (unsigned i = 0; i <= 65536; ++i) {
        float t = i * (87.f/65536);
        float actual = rs8_pixel_fog(1, 0, 0, 0x3f800000, t, 1.f);
        float ref = (float)exp(-(double)t);
        assert(actual <= previous && actual > 0.f);
        assert(actual >= nextafterf(ref, 0.f) && actual <= nextafterf(ref, 1.f));
        previous = actual;
    }
    assert(rs8_pixel_fog(1, 0, 0, 0x3f800000, 0.f, 1.f) == 1.f);
    assert(rs8_pixel_fog(2, 0, 0, 0x3f800000, 0x1p100f, 1.f) == 0.f);
    assert(rs8_pixel_fog(3,0,0,0,0,1) == 0.f);
    assert(rs8_pixel_fog(3,0x3f800000,0,0,.25f,1) == .25f);
    assert(rs8_pixel_fog(7,0,0x3f800000,0,0,0) == 0.f);
    d->gpu[0] = 0xdead;
    assert(issue8(d, &q, cmd | RS8_SEPARATE_FOG) == ND2_INVALID);
    assert(issue8(d, &q, cmd | RS8_GLIDE_FOG) == ND2_INVALID);
    assert(issue8(d, &q, RS8_CLEAR | RS8_TABLE_FOG) == ND2_INVALID);
    static const RS8PixelFog invalid[] = {
        {0}, {4,0,0,0}, {9,0,0,0}, {3,0x7fc00000,0,0}, {7,0,0xff800000,0}, {1,0,0,0x7f800000}
    };
    for (unsigned i = 0; i < sizeof invalid/sizeof *invalid; ++i) {
        memcpy(params, &invalid[i], sizeof *invalid);
        assert(issue8(d, &q, cmd) == ND2_INVALID);
    }
    q.style.fog = 0xfffffff8;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    q.style.fog = 0;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    assert(d->gpu[0] == 0xdead);
    puts("RS-GPU: Z/W linear, exp and exp2 table fog, split parameters and invalid states OK");
}
