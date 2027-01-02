// Expand each component independently with nearest rounding. Exercise
// every 8/16-bit code and a changing subset of both 32-bit formats.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned channel_component(unsigned v, unsigned shift, unsigned mask)
{
    return (((v >> shift) & mask) * 255 + mask / 2) / mask;
}

static unsigned channel_reference(unsigned f, unsigned v)
{
    unsigned a = 255, r = 0, g = 0, b = 0;
    switch (f) {
    case RS8_A8: a = v; break;
    case RS8_A4L4: a = (v >> 4) * 17; r = g = b = (v & 15) * 17; break;
    case RS8_A8L8: a = v >> 8; r = g = b = v & 255; break;
    case RS8_L8: r = g = b = v; break;
    case RS8_L16: r = g = b = channel_component(v, 0, 65535); break;
    case RS8_X4444:
        r = channel_component(v, 8, 15);
        g = channel_component(v, 4, 15);
        b = channel_component(v, 0, 15);
        break;
    case RS8_R332: case RS8_A8332:
        if (f == RS8_A8332) a = v >> 8;
        r = channel_component(v, 5, 7);
        g = channel_component(v, 2, 7);
        b = channel_component(v, 0, 3);
        break;
    case RS8_ABGR8: case RS8_XBGR8:
        if (f == RS8_ABGR8) a = v >> 24;
        r = v & 255;
        g = (v >> 8) & 255;
        b = (v >> 16) & 255;
        break;
    default: assert(0);
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// Decode every binary16 bit pattern from an unaligned byte array. The
// reference uses ldexp instead of constructing a binary32 bit pattern.
static void check_float_textures(void)
{
    for (unsigned code = 0; code <= 65535; ++code) {
        uint8_t v[3] = {0, code & 255, code >> 8};
        RS8Color c = rs8_texel(v+1, RS8_R16F);
        unsigned e = (code >> 10) & 31, f = code & 1023;
        assert(c.y == 1 && c.z == 1 && c.w == 1);
        if (e == 31 && f) assert(isnan(c.x));
        else {
            float x = e == 31 ? INFINITY : ldexpf(e ? 1024+f : f, e ? (int)e-25 : -24);
            assert(c.x == (code >> 15 ? -x : x));
            assert(!!signbit(c.x) == (int)(code >> 15));
        }
    }

    static const unsigned sizes[] = {2, 4, 8, 4, 8, 16};
    static const unsigned widths[] = {3, 511, 512, 2048, 4095, 4096};
    static const uint16_t words[] = {0xb800, 0x3e00, 0x3400, 0x3a00};
    static const float values[] = {-.5f, 1.5f, .25f, .75f};
    for (unsigned f = RS8_R16F; f < RS8_FLOAT_END; ++f) {
        unsigned bytes = sizes[f-RS8_R16F];
        assert(rs8_pixel_bytes(f) == bytes && !rs8_block_bytes(f));
        assert(rs8_matches_image(2, f) && !rs8_matches_image(RS8_BUMP, f) && !rs8_srgb_format(f));
        uint8_t *data = malloc(bytes+1);
        assert(data);
        if (f < RS8_R32F) memcpy(data+1, words, bytes);
        else memcpy(data+1, values, bytes);
        RS8Color v = rs8_texel(data+1, f);
        for (unsigned i = 0; i < 4; ++i)
            assert(v[i] == (i < bytes / (f < RS8_R32F ? 2 : 4) ? values[i] : 1));
        free(data);

        for (unsigned j = 0; j < sizeof widths / sizeof *widths; ++j) {
            RS8Image im = {.width=widths[j], .height=2, .format=f};
            unsigned base = 16;
            for (unsigned w = im.width; w; w >>= 1) {
                unsigned pitch = (bytes*w + 15) & ~15u;
                unsigned level = im.levels;
                assert(rs8_append_level(&im, base, pitch));
                assert(rs8_pitch_at(&im, level) == pitch && rs8_offset_at(&im, level) == base);
                base += pitch * (level ? 1 : 2);
            }
            assert(rs8_image_valid(&im, 16, base) && !rs8_image_valid(&im, 16, base - 1));
            assert(rs8_pitch_at(&im, 0) == ((bytes*im.width + 15) & ~15u));
            im.levels = 0;
            assert(!rs8_append_level(&im, 16, 65540));
        }
    }
    assert(!rs8_float_bytes(RS8_FLOAT_END) && !rs8_pixel_bytes(RS8_SNORM_END) && !rs8_float_bytes(RS8_L8));
    puts("RS-GPU: binary16, FP16/32 channels, missing components and wide mip pitches OK");
}

// Construct the little-endian storage from independent R, G, B and A
// codes. A lossy trip through 8-bit ARGB would still pass a pack test.
static double signed_reference(unsigned value, unsigned mask)
{
    int maximum = mask >> 1;
    int v = value <= (unsigned)maximum ? (int)value : (int)value - (int)(mask+1);
    return v < -maximum ? -1. : (double)v / maximum;
}

// Windows 2000 software VP returns the weighted taps in two different orders.
// Compute integer products of the five-bit weights and round one scalar
// operation at a time. The pixel sampler still blends rows independently.
static void check_vertex_tap_order(void)
{
#pragma clang fp contract(off)
    static const uint32_t texels[] = {0x3a53cf12, 0xe25eb478, 0x584c23fe, 0x07560d63};
    static const unsigned shifts[] = {16,8,0,24};
    const uint8_t *ram = (const uint8_t *)texels;
    RS8Image im = {.width=2,.height=2,.format=RS8_8888,.levels=1,.pitch={8}};
    RS8Stage s = {.u=1,.v=1,.min=2,.mag=2,.mip=1};
    unsigned different = 0;
    for (unsigned pass=0; pass<2; ++pass) {
        im.format = pass ? RS8_X8888 : RS8_8888;
        RS8PSMap plane = {.face={im,[4]=im},.stage=s};
        for (unsigned y=0; y<32; ++y) for (unsigned x=0; x<32; ++x) {
            RS8UV uv = {.25f+x/64.f-1, .25f+y/64.f+1};
            unsigned weight[4] = {(32-x)*(32-y), x*(32-y), (32-x)*y, x*y};
            RS8Color a = rs8_vs_filter(ram, &plane, 2, 0, uv, 0, 0);
            RS8Color b = rs8_vs_filter(ram, &plane, 3, 4, uv, 0, 0);
            RS8Color face0 = rs8_vs_filter(ram, &plane, 3, 0, uv, 0, 0);
            RS8Color pixel = rs8_filter_texture(ram, &im, &s, uv, 0, true);
            for (unsigned i=0; i<4; ++i) {
                float v[4], q[4];
                for (unsigned j=0; j<4; ++j) {
                    unsigned code = (texels[j] >> shifts[i]) & 255;
                    v[j] = i==3 && pass ? 1.f : code*(1.f/255);
                    q[j] = (float)((double)v[j]*weight[j]/1024.);
                }
                float expected = ((q[0]+q[1])+q[3])+q[2];
                float cube = ((q[0]+q[1])+q[2])+q[3];
                assert(a[i] == expected && b[i] == cube && face0[i] == cube);
                float top = v[0]+(v[1]-v[0])*(x/32.f);
                float bottom = v[2]+(v[3]-v[2])*(x/32.f);
                assert(pixel[i] == top+(bottom-top)*(y/32.f));
                different += expected != pixel[i];
            }
        }
    }
    assert(different > 1024);
    puts("RS-GPU: 1024 vertex weights per 8888 format, cube and pixel isolation OK");
}

// Across two levels, the Windows 2000 software vertex pipeline sums
// eight products. Use integer weights for each dimension and rounded
// scalar additions, separately from the SIMD sampling implementation.
static void check_vertex_mip_taps(void)
{
#pragma clang fp contract(off)
    uint32_t texels[20];
    for (unsigned i = 0; i < 20; ++i) texels[i] = 0x38912ffau + i * 0x47ef129bu;
    const uint8_t *ram = (const uint8_t *)texels;
    RS8Image im = {.width=4, .height=4, .levels=2, .pitch={16,8}, .offset={0,64}};
    RS8Stage s = {.u=3, .v=3, .min=2, .mag=2, .mip=3};
    static const unsigned shift[] = {16,8,0,24};
    for (unsigned pass=0; pass<2; ++pass) {
        im.format = pass ? RS8_X8888 : RS8_8888;
        RS8PSMap plane = {.face={im,[4]=im}, .stage=s};
        unsigned different = 0;
        for (unsigned y=0; y<32; ++y) for (unsigned x=0; x<32; ++x) {
            RS8UV uv = {.25f+x/64.f, .25f+y/64.f};
            unsigned a = 16 + 2*x, b = 16 + 2*y;
            unsigned start[] = {4*(b/32)+a/32,16};
            for (unsigned z=0; z<=32; ++z) {
                float lod = z/32.f;
                RS8Color flat = rs8_vs_filter(ram, &plane, 2, 0, uv, 0, lod);
                RS8Color cube = rs8_vs_filter(ram, &plane, 3, 4, uv, 0, lod);
                RS8Color pixel = rs8_filter_texture(ram, &im, &s, uv, lod, false);
                for (unsigned c=0; c<4; ++c) {
                    float xy[2], expected=0.f, face=0.f;
                    for (unsigned k=0; k<2; ++k) {
                        unsigned u=k ? x : a%32, v=k ? y : b%32, w=k ? z : 32-z;
                        float q[4], t[4];
                        for (unsigned j=0; j<4; ++j) {
                            unsigned n = start[k] + (j&1) + (j>>1)*(4>>k);
                            unsigned byte = (texels[n] >> shift[c]) & 255;
                            unsigned weight = (j&1 ? u : 32-u)*(j&2 ? v : 32-v)*w;
                            t[j] = c==3 && pass ? 1.f : byte*(1.f/255);
                            q[j] = (float)((double)t[j]*weight/32768.);
                        }
                        expected = (((expected+q[0])+q[1])+q[3])+q[2];
                        face = (((face+q[0])+q[1])+q[2])+q[3];
                        float top=t[0]+(t[1]-t[0])*(u/32.f);
                        float bottom=t[2]+(t[3]-t[2])*(u/32.f);
                        xy[k] = top+(bottom-top)*(v/32.f);
                    }
                    assert(pixel[c] == (z==32 ? xy[1] : xy[0]+(xy[1]-xy[0])*lod));
                    assert(flat[c] == expected && cube[c] == face);
                    different += expected != face;
                }
            }
        }
        assert(different > 1024);
    }
    puts("RS-GPU: 33 mip weights across 1024 positions, 2D, cube and pixel isolation OK");
}

// Vertex textures on Windows 2000 use five-bit weights on each axis,
// including LOD. The pixel path keeps its own filter precision.
static void check_vertex_filter_grid(void)
{
    uint32_t texels[9];
    for (unsigned i = 0; i < 8; ++i)
        texels[i] = 0xff000000 | (i & 1 ? 0xff0000 : 0) |
                    (i & 2 ? 0xff00 : 0) | (i & 4 ? 0xff : 0);
    texels[8] = 0xff000000;
    const uint8_t *ram = (const uint8_t *)texels;
    RS8Image im = {.width=2, .height=2, .format=RS8_8888, .levels=2, .pitch={8,4}, .offset={0,32}};
    RS8Stage stage = {.u=1, .v=1, .min=2, .mag=2, .mip=3};
    RS8PSMap plane = {.face={im, [5]=im}, .stage=stage};
    RS8PSMap volume = {.face={im}, .stage=stage, .depth=2, .address_w=1};
    for (unsigned i = 0; i <= 128; ++i) {
        // 1/128 increments exercise both sides of each tie. At exactly
        // half a step, prefer the even neighbour. Carry into the next tap.
        unsigned j = (i + 1 + ((i >> 2) & 1)) >> 2;
        float f = i / 128.f, w = j / 32.f;
        RS8UV uv = {.25f + .5f*f - 2.f, .75f - .5f*f};
        RS8Color a = rs8_vs_filter(ram, &plane, 2, 0, uv, 0, 0);
        RS8Color b = rs8_vs_filter(ram, &plane, 3, 5, uv, 0, 0);
        RS8Color c = rs8_vs_filter(ram, &volume, 4, 0, uv, uv.x, 0);
        assert(a.x == w && a.y == 1.f-w && !a.z && a.w == 1.f);
        assert(b.x == a.x && b.y == a.y && c.x == a.x && c.y == a.y && c.z == w);
        RS8Color mix = rs8_vs_filter(ram, &volume, 4, 0, uv, uv.x, .25f);
        assert(mix.x == .75f*w && mix.y == .75f*(1.f-w) && mix.z == .75f*w);
        RS8Color pixel = rs8_ps_filter(ram, &volume, 0, uv, uv.x, 0, (RS8Color)0, 0);
        assert(pixel.x == f && pixel.y == 1.f-f && pixel.z == f);
        // The mip coordinate uses the same grid, including carry into
        // the last level. The pixel sampler retains the exact fraction.
        RS8UV corner = {.75f,.75f};
        a = rs8_vs_filter(ram, &plane, 2, 0, corner, 0, f);
        b = rs8_vs_filter(ram, &plane, 3, 5, corner, 0, f);
        c = rs8_vs_filter(ram, &volume, 4, 0, corner, .75f, f);
        assert(a.x == 1.f-w && b.y == a.x && c.z == a.x && c.w == 1.f);
        pixel = rs8_ps_filter(ram, &volume, 0, corner, .75f, f, (RS8Color)0, 0);
        assert(pixel.z == 1.f-f);
        RS8Stage nearest = stage;
        nearest.mip = 2;
        RS8Mip sample = rs8_vs_mip(&nearest, 2, f);
        assert(sample.level == (j >= 16) && !sample.fraction);
    }
    // Point samples on opposite sides of a texel boundary must not merge.
    plane.stage.mag = plane.stage.min = 1;
    RS8Color point = rs8_vs_filter(ram, &plane, 2, 0, (RS8UV){.499f,.501f}, 0, 0);
    assert(!point.x && point.y == 1.f);
    // A half-step bias must be added before rounding. MAXMIPLEVEL
    // limits the levels but cannot turn a minifying sample into MAG.
    stage.u |= RS8_MIP_EXT | (2u << 11);
    stage.mip |= 0x3c800000u; // +1/64
    stage.mag = 1;
    RS8Mip m = rs8_vs_mip(&stage, 8, 0);
    assert(m.level == 2 && !m.linear && !m.fraction);
    m = rs8_vs_mip(&stage, 8, 1.f/128.f);
    assert(m.level == 2 && m.linear && !m.fraction);
    m = rs8_vs_mip(&stage, 8, 2.f + 1.f/32.f);
    assert(m.level == 2 && m.linear && m.fraction == 2.f/32.f);
    m = rs8_vs_mip(&stage, 8, 0x1.fffffep127f);
    assert(m.level == 7 && m.linear && !m.fraction);
    m = rs8_vs_mip(&stage, 8, -4.f);
    assert(m.level == 2 && !m.linear && !m.fraction);
    stage.mip = 1; // MIPFILTER = NONE
    m = rs8_vs_mip(&stage, 8, 1.f);
    assert(!m.level && m.linear && !m.fraction);
    assert(!rs8_vs_mip(&stage, 1, 1.f/64.f).linear);
    assert(rs8_vs_mip(&stage, 1, 3.f/128.f).linear);
    puts("RS-GPU: vertex filter weights, plane, cube, volume, mip and pixel isolation OK");
}

// CxV8U8 stores the first two components only. Project after all
// filtering, including the last pair of slices and anisotropic taps.
static void check_cxv8u8(void)
{
    const unsigned fmt = RS8_CXV8U8;
    assert(rs8_pixel_bytes(fmt) == 2 && !rs8_block_bytes(fmt));
    assert(rs8_matches_image(2, fmt) && !rs8_matches_image(RS8_BUMP, fmt));
    assert(!rs8_srgb_format(fmt) && !rs8_auto_format(fmt));
    RS8Stage s = {.u=3, .v=3, .mag=2, .min=2, .mip=3};
    RS8Image im = {.width=1, .height=1, .levels=1, .format=fmt, .pitch={2}, .offset={0}};
    RS8UV center = {.5f, .5f};
    RS8PSMap lookup = {.face={im}, .stage=s};
    for (unsigned code = 0; code < 65536; ++code) {
        uint8_t v[3] = {0, code & 255, code >> 8};
        RS8Color c = rs8_filter(v + 1, &im, &s, center, 0.f);
        double u = signed_reference(v[1], 255), t = signed_reference(v[2], 255);
        double z = sqrt(fmax(0., 1. - u*u - t*t));
        assert(fabs(c.x-u) < 0x1p-24 && fabs(c.y-t) < 0x1p-24 && c.w == 1.f);
        assert(fabs(c.z-z) < 0x1p-17);
        RS8Color vtx = rs8_vs_filter(v + 1, &lookup, 2, 0, center, 0.f, 0.f);
        assert(vtx.x == c.x && vtx.y == c.y && vtx.z == c.z && vtx.w == c.w);
    }

    // The pixel sampler restores Z after filtering the two endpoints.
    const uint8_t p[] = {127,0, 128,0, 129,0};
    im = (RS8Image){.width=2, .height=1, .levels=2, .format=fmt, .pitch={4,2}, .offset={0,4}};
    assert(rs8_image_valid(&im, 0, 6) && !rs8_image_valid(&im, 0, 5));
    assert(rs8_pack(rs8_filter(p, &im, &s, center, 0.f)) == 0xff0000ff);
    assert(rs8_pack(rs8_filter(p, &im, &s, (RS8UV){.25f,.5f}, .5f)) == 0xff0000ff);
    RS8PSMap volume = {.face={{.width=1, .height=1, .format=fmt, .levels=1, .pitch={2}}},
                       .depth=2, .stage=s, .address_w=3};
    RS8Color g = {1,0,0,0};
    assert(rs8_pack(rs8_ps_filter(p, &volume, 0, center, .5f, 0.f, g, 0.f)) == 0xff0000ff);

    // Vertex filtering operates on decoded normals, including Z. Mix
    // opposing endpoints across U, between mips and between slices.
    lookup.face[0] = im;
    assert(rs8_pack(rs8_vs_filter(p, &lookup, 2, 0, center, 0.f, 0.f)) == 0xff000000);
    assert(rs8_pack(rs8_vs_filter(p, &lookup, 2, 0, (RS8UV){.25f,.5f}, 0.f, .5f)) == 0xff000000);
    assert(rs8_pack(rs8_vs_filter(p, &volume, 4, 0, center, .5f, 0.f)) == 0xff000000);
    // Decode the selected cube face. Its top row points straight at
    // the viewer and its bottom row runs along X.
    const uint8_t texels[] = {0,0, 0,0, 127,0, 127,0};
    lookup.face[4] = (RS8Image){.width=2, .height=2, .levels=1, .format=fmt, .pitch={4}};
    RS8Color mid = rs8_vs_filter(texels, &lookup, 3, 4, center, 0.f, 0.f);
    assert(mid.x == .5f && mid.y == 0 && mid.z == .5f && mid.w == 1.f);
    lookup.stage.min = lookup.stage.mag = 1;
    assert(rs8_pack(rs8_vs_filter(texels, &lookup, 3, 4, center, 0.f, 0.f)) == 0xffff0000);
    s.min = 3;
    rs8_set_anisotropy(&s, 2);
    assert(rs8_pack(rs8_filter_grad(p, &im, &s, center, 1.f, g, 0.f)) == 0xff0000ff);
    puts("RS-GPU: 65536 CxV8U8 normals, bilinear, mip, anisotropic and volume filtering OK");
}

static void check_wide_normalized(void)
{
    assert(!rs8_snorm_bytes(RS8_ABGR32F) && !rs8_snorm_bytes(RS8_SNORM_END));
    unsigned count = 0;
    for (unsigned f = RS8_A2B10G10R10; f < RS8_CXV8U8; ++f) {
        if (f >= RS8_R16F && f < RS8_FLOAT_END) continue;
        bool snorm = f == RS8_A2W10V10U10 || f == RS8_Q16W16V16U16;
        unsigned n = f == RS8_ABGR16 || f == RS8_Q16W16V16U16 ? 8 : 4;
        assert(!rs8_float_bytes(f) && rs8_snorm_bytes(f) == (snorm ? n : 0));
        assert(rs8_target_bytes(f) == (snorm ? 0 : n));
        assert(rs8_pixel_bytes(f) == n && !rs8_block_bytes(f));
        assert(rs8_matches_image(2, f) && !rs8_matches_image(RS8_BUMP, f));
        assert(!rs8_srgb_format(f) && !rs8_auto_format(f));
        RS8Image im = {.width=3,.height=1,.format=f,.levels=1,.pitch={3*n},.offset={n}};
        assert(rs8_image_valid(&im, n, 4*n) && !rs8_image_valid(&im, n, 4*n-1));
        --im.pitch[0];
        assert(!rs8_image_valid(&im, n, 4*n));
        // Exercise each descriptor encoding, through the final 1x1 mip.
        for (unsigned w = 256; w <= 4096; w *= 2) {
            RS8Image row = {.width=w, .height=1, .format=f};
            unsigned end = 16;
            for (unsigned size = w; size; size >>= 1) {
                unsigned level = row.levels;
                assert(rs8_append_level(&row, end, size*n));
                assert(rs8_pitch_at(&row, level) == size*n && rs8_offset_at(&row, level) == end);
                end += size*n;
            }
            assert(rs8_image_valid(&row, 16, end) && !rs8_image_valid(&row, 16, end-1));
        }
        RS8Image limit = {.width=4096, .height=1, .format=f};
        assert(!rs8_append_level(&limit, 0, 4096*n + n));
        // Keep the last byte at the allocation boundary, with an
        // unaligned start just like a guest upload with row padding.
        uint8_t *texel = malloc(n + 1);
        assert(texel);
        for (unsigned i = 0; i < 65536; ++i) {
            bool ten = f == RS8_A2B10G10R10 || f == RS8_A2R10G10B10 || f == RS8_A2W10V10U10;
            unsigned max = ten ? 1023 : 65535, alpha = ten ? 3 : 65535;
            // Let the high six input bits distinguish the packed
            // 10-bit triples too. Each format visits 65536 texels.
            unsigned r = i & max, g = (i*113 + 7 + (ten ? i >> 10 : 0)) & max;
            unsigned b = (i*193 + 1) & max, a = (i*251 + 42) & alpha;
            uint64_t raw;
            if (ten) {
                unsigned shift = f == RS8_A2R10G10B10 ? 20 : 0;
                raw = (a << 30) | (b << (20 - shift)) | (g << 10) | (r << shift);
            } else {
                raw = ((uint64_t)a << 48) | ((uint64_t)b << 32) | (g << 16) | r;
                if (f == RS8_G16R16) b = a = 65535;
            }
            memcpy(texel + 1, &raw, n);
            RS8Color c = rs8_texel(texel + 1, f);
            assert(fabs(c.x - (snorm ? signed_reference(r, max) : (double)r / max)) < 0x1p-24);
            assert(fabs(c.y - (snorm ? signed_reference(g, max) : (double)g / max)) < 0x1p-24);
            assert(fabs(c.z - (snorm ? signed_reference(b, max) : (double)b / max)) < 0x1p-24);
            assert(fabs(c.w - (snorm && !ten ? signed_reference(a, alpha) : (double)a / alpha)) < 0x1p-24);
            if (!snorm) {
                // Start from the complement, so every unchanged bit is
                // observable. Test a different RGBA mask at each texel.
                unsigned mask = i & 15;
                unsigned shifts[] = {0, 16, 32, 48};
                if (ten) {
                    shifts[0] = f == RS8_A2R10G10B10 ? 20 : 0;
                    shifts[1] = 10;
                    shifts[2] = 20 - shifts[0];
                    shifts[3] = 30;
                }
                uint64_t old = ~raw, expected = raw;
                for (unsigned k = 0; k < 4; ++k)
                    if (mask & (1u << k)) expected ^= (uint64_t)(k == 3 ? alpha : max) << shifts[k];
                memcpy(texel+1, &old, n);
                rs8_extended_write(texel+1, f, mask << 3, c);
                assert(!memcmp(texel+1, &expected, n));
                rs8_extended_write(texel+1, f, 0, c);
                assert(!memcmp(texel+1, &raw, n));
            }
            ++count;
        }
        free(texel);
    }
    assert(count == 393216);
    puts("RS-GPU: 393216 UNORM/SNORM texels, 262144 masked UNORM round trips and byte ranges OK");
}

static void check_depth_textures(void)
{
    // The view is only valid on the device, through the 2D pixel sampler.
    // Leave a gap at the start and between rows. Treat the low byte
    // of D24 as padding even when it contains a nonzero stencil.
    for (unsigned f = RS8_SHADOW16; f <= RS8_SHADOW32; ++f) {
        unsigned step = f == RS8_SHADOW16 || f == RS8_SHADOW15 ? 2 : 4;
        uint8_t ram[28] = {0};
        const unsigned max = f == RS8_SHADOW15 ? 32767 : step == 2 ? 65535 : 16777215;
        const unsigned z[4] = {0, max/2, max/2 + 1, max};
        const unsigned u32[4] = {0, 0x7fffff80, 0x80000000, ~0u};
        const unsigned fp[4] = {0, 0x3effffff, 0x3f000000, 0x3f800000};
        const unsigned f24[4] = {0, 0xdfffff, 0xe00000, 0xf00000};
        const float f24_values[4] = {0, 0x1.fffffp-2f, .5f, 1.f};
        for (unsigned i = 0; i < 4; ++i) {
            unsigned word = f == RS8_SHADOW32 ? u32[i] : f == RS8_SHADOW32F ? fp[i] :
                            f == RS8_SHADOW24F ? (f24[i] << 8) | (i & 1 ? 255 : 0) :
                            f == RS8_SHADOW15 ? (z[i] << 1) | (i & 1) :
                            f == RS8_SHADOW16 ? z[i] : (z[i] << 8) | (i & 1 ? 255 : 0);
            for (unsigned j = 0; j < step; ++j)
                ram[4 + 12*(i/2) + step*(i&1) + j] = (uint8_t)(word >> (8*j));
        }
        RS8Image im = {.width=2, .height=2, .format=f, .levels=1, .offset={4}, .pitch={12}};
        assert(rs8_pixel_bytes(f) == step && !rs8_matches_image(2, f));
        assert(!rs8_auto_format(f) && !rs8_srgb_format(f) && !rs8_volume_format(f, 1));
        assert(rs8_image_valid(&im, 4, sizeof ram));
        assert(!rs8_image_valid(&im, 4, sizeof ram-1));
        assert(!rs8_image_layout(&im, 4, sizeof ram, 0));
        RS8PSMap m = {.face={im}, .stage={.u=3, .v=3, .min=1, .mag=1, .mip=1}};
        if (f == RS8_SHADOW32) {
            // An intermediate double can round 0xfffffd7f and 0xffffff7f
            // onto a midpoint. Use exact integer mantissas at each boundary.
            for (unsigned bit = 0; bit < 32; ++bit) {
                unsigned last = (2u << bit) - 1;
                for (unsigned j = 0; j < 1024 && j < (1u << bit); ++j) {
                    unsigned code = last - j;
                    uint64_t sig = (uint64_t)code << (55 - bit);
                    unsigned bits = ((bit + 94) << 23) + (unsigned)((sig + 0x7fffffffu) / 0xffffffffu);
                    float expected = __builtin_bit_cast(float, bits);
                    for (unsigned k = 0; k < 4; ++k) ram[4+k] = (uint8_t)(code >> (8*k));
                    assert(rs8_shadow_tap(ram, &m, 0, 0, expected) == 1.f);
                    assert(rs8_shadow_tap(ram, &m, 0, 0, nextafterf(expected, 2.f)) == 0.f);
                }
            }
            memset(ram + 4, 0, 4);
        }
        if (f == RS8_SHADOW24F) {
            // Independent arithmetic reference for every finite 20e4
            // depth in [0, 1]. A stencil change must not shift a tie.
            for (unsigned d = 0; d <= 0xf00000; ++d) {
                int e = d >> 20;
                unsigned sig = (d & 0xfffff) + (e ? 0x100000 : 0);
                float z24 = ldexpf((float)sig, e ? e-35 : -34);
                ram[5] = (uint8_t)d;
                ram[6] = (uint8_t)(d >> 8);
                ram[7] = (uint8_t)(d >> 16);
                ram[4] = 0;
                assert(rs8_shadow_tap(ram, &m, 0, 0, z24) == 1.f);
                ram[4] = 255;
                float above = d ? nextafterf(z24, 2.f) : 0x1p-35f;
                assert(rs8_shadow_tap(ram, &m, 0, 0, above) == 0.f);
            }
            memset(ram + 4, 0, 4);
        }
        if (f == RS8_SHADOW15) {
            // Exercise both stencil values at every representable depth.
            for (unsigned word = 0; word < 65536; ++word) {
                ram[4] = (uint8_t)word;
                ram[5] = (uint8_t)(word >> 8);
                float ref = (float)(word / 2) / 32767.f;
                assert(rs8_shadow_tap(ram, &m, 0, 0, ref) == 1.f);
                float greater = ref == 0 ? 1e-20f : nextafterf(ref, 2.f);
                assert(rs8_shadow_tap(ram, &m, 0, 0, greater) == 0.f);
            }
            ram[4] = ram[5] = 0;
        }
        for (unsigned i = 0; i < 4; ++i) {
            RS8UV uv = {i&1 ? .75f : .25f, i&2 ? .75f : .25f};
            float reference = f == RS8_SHADOW32 ? (float)((double)u32[i] / 4294967295.) :
                              f == RS8_SHADOW32F ? __builtin_bit_cast(float, fp[i]) :
                              f == RS8_SHADOW24F ? f24_values[i] : (float)z[i] / (float)max;
            assert(rs8_pack(rs8_ps_filter(ram,&m,0,uv,reference,0,(RS8Color)0,0)) == 0xffffffffu);
            assert(rs8_pack(rs8_ps_filter(ram,&m,0,uv,.5f,0,(RS8Color)0,0)) == (i >= 2 ? 0xffffffffu : 0));
        }
        m.stage.min = m.stage.mag = 2;
        RS8UV center = {.5f,.5f};
        assert(rs8_pack(rs8_ps_filter(ram,&m,0,center,1,0,(RS8Color)0,0)) == 0x40404040);
        assert(rs8_pack(rs8_ps_filter(ram,&m,0,center,.5f,0,(RS8Color)0,0)) == 0x80808080);
        assert(rs8_pack(rs8_ps_filter(ram,&m,0,center,.25f,0,(RS8Color)0,0)) == 0xbfbfbfbf);
        // At the left edge the missing taps obey the address mode.
        m.stage.u = 4;
        m.stage.v = 0xff0003;
        assert(rs8_shadow_at(ram, &m, (RS8UV){0,.25f}, .5f, 1) == .5f);
        m.stage.v = 3;
        assert(rs8_shadow_at(ram, &m, (RS8UV){0,.25f}, .5f, 1) == 0);
        m.stage.u = 1;
        assert(rs8_shadow_at(ram, &m, (RS8UV){-.5f,.75f}, 1, 0) == 1);
        assert(rs8_append_level(&im, 28, step) && !rs8_image_valid(&im, 4, 28+step));
        im = (RS8Image){.width=2048, .height=2048, .format=f};
        assert(rs8_append_level(&im, 4, step*2048) && rs8_image_valid(&im, 4, 4+step*2048*2048));
        ++im.height;
        assert(!rs8_image_valid(&im, 4, 4+step*2048*2049));
    }
}

static void check_rgb_pairs(void)
{
    RS8Stage stage = {.u=3, .v=3, .min=1, .mag=1, .mip=1};
    for (unsigned f = RS8_RGBG; f <= RS8_GRGB; ++f) {
        // G0 = 30, R = 127, G1 = 215, B = 223. Reversing each
        // little-endian word must preserve the two sampled colours.
        const uint8_t rgbg[] = {30,127,215,223, 19,17,25,23};
        const uint8_t grgb[] = {127,30,223,215, 17,19,23,25};
        const uint8_t *ram = f == RS8_RGBG ? rgbg : grgb;
        RS8Image im = {.width=2, .height=1, .format=f, .levels=2, .offset={0,4}, .pitch={4,4}};
        assert(rs8_pixel_bytes(f) == 2 && rs8_matches_image(2, f));
        assert(!rs8_matches_image(RS8_BUMP, f) && !rs8_srgb_format(f));
        assert(!rs8_volume_format(f, 1) && !rs8_auto_format(f));
        assert(rs8_image_valid(&im, 0, 8) && !rs8_image_valid(&im, 0, 7));
        im.pitch[1] = 2;
        assert(!rs8_image_valid(&im, 0, 8));
        im.pitch[1] = 4;
        RS8UV uv = {.25f,.5f};
        assert(rs8_pack(rs8_sample(ram, &im, &stage, uv, 0, false)) == 0xff7f1edf);
        uv.x = .75f;
        assert(rs8_pack(rs8_sample(ram, &im, &stage, uv, 0, false)) == 0xff7fd7df);
        im.format = rs8_program_format(f);
        assert(!rs8_image_valid(&im, 0, 8)); // Internal codes must not work on the wire.
        for (unsigned i = 0; i < 256; ++i) {
            uint8_t solid[4] = {i,i,i,i};
            RS8Color t = rs8_sample(solid, &im, &stage, uv, 0, false);
            assert(t.x == i && t.y == i && t.z == i && t.w == 1.f);
        }
        uv.x = .5f;
        RS8Color t = rs8_sample(ram, &im, &stage, uv, 0, true);
        assert(t.x == 127.f && t.y == 122.5f && t.z == 223.f && t.w == 1.f);
        t = rs8_sample(ram, &im, &stage, uv, 1, false);
        assert(t.x == 17.f && t.y == 19.f && t.z == 23.f && t.w == 1.f);
    }
    RS8Color a = {-512.f, -64.f, 16.f, 512.f};
    RS8Color b = rs8_ps1_limit(a, RS8_PS_RANGE_255);
    assert(b.x == -255.f && b.y == -64.f && b.z == 16.f && b.w == 255.f);
    b = rs8_ps1_limit(a, 0);
    assert(b.x == -8.f && b.y == -8.f && b.z == 8.f && b.w == 8.f);
    puts("RS-GPU RGBG/GRGB: byte order, normalized RGB, raw shader lanes, PS 1.x range and filtering OK");
}

static void check_422_textures(void)
{
    RS8Stage stage = {.u=3, .v=3, .min=1, .mag=1, .mip=1};
    static const struct { uint8_t y0, cb, y1, cr; uint32_t a, b; } pairs[] = {
        {16,128,235,128,0xff000000,0xffffffff}, {16,16,235,240,0xffb30000,0xffffd01d},
        {81,90,81,240,0xffff0000,0xffff0000}, {41,240,41,110,0xff0000ff,0xff0000ff},
        {0,0,0,0,0xff008700,0xff008700}, {255,255,255,255,0xffff7dff,0xffff7dff}
    };
    for (unsigned f = RS8_YUY2; f <= RS8_UYVY; ++f) {
        unsigned lane = f == RS8_UYVY;
        uint8_t ram[24] = {0};
        RS8Image image = {.width=3, .height=2, .format=f, .levels=1, .pitch={8}};
        assert(rs8_pixel_bytes(f) == 2 && rs8_matches_image(2, f));
        assert(!rs8_matches_image(RS8_BUMP, f) && !rs8_srgb_format(f));
        assert(!rs8_volume_format(f, 1) && !rs8_auto_format(f));
        assert(rs8_image_valid(&image, 0, 16) && !rs8_image_valid(&image, 0, 15));
        image.pitch[0] = 6;
        assert(!rs8_image_valid(&image, 0, 16));
        image.pitch[0] = 8;
        image.offset[0] = 2;
        assert(!rs8_image_valid(&image, 0, sizeof ram));
        image.offset[0] = 0;
        assert(rs8_mip_storage(&image, sizeof ram) == 20);
        assert(image.levels == 2 && rs8_pitch_at(&image, 1) == 4 && rs8_offset_at(&image, 1) == 16);
        assert(rs8_image_valid(&image, 0, 20) && !rs8_image_valid(&image, 0, 19));
        for (unsigned i = 0; i < sizeof pairs/sizeof *pairs; ++i) {
            uint8_t *p = ram + 8;
            p[lane] = pairs[i].y0;
            p[1-lane] = pairs[i].cb;
            p[2+lane] = pairs[i].y1;
            p[3-lane] = pairs[i].cr;
            memcpy(p+4, p, 4);
            memcpy(p+8, p, 4);
            for (unsigned x = 0; x < 3; ++x) {
                RS8UV uv = {(x+.5f)/3.f,.75f};
                assert(rs8_pack(rs8_sample(ram, &image, &stage, uv, 0, false)) == (x == 1 ? pairs[i].b : pairs[i].a));
                assert(rs8_pack(rs8_sample(ram, &image, &stage, uv, 1, false)) == pairs[i].a);
            }
            if (i == 1) {
                // Blending the clipped RGB endpoints differs from converting
                // the midpoint luma and then clipping it.
                RS8UV uv = {1.f/3.f,.75f};
                assert(rs8_pack(rs8_sample(ram, &image, &stage, uv, 0, true)) == 0xffd9680fu);
            }
        }
    }
    puts("RS-GPU packed YUY2/UYVY: luma lanes, odd tail, row pitch and RGB filtering OK");
}

static void check_indexed_textures(void)
{
    RS8Stage stage = {.u=3, .v=3, .min=1, .mag=1, .mip=1};
    unsigned checked = 0;
    for (unsigned format = RS8_P8; format <= RS8_A8P8; ++format) {
        unsigned n = format == RS8_P8 ? 1 : 2;
        uint8_t ram[8 + 1024 + 4] = {0};
        RS8Image im = {.width=2, .height=2, .format=format, .levels=1, .pitch={4}};
        assert(rs8_pixel_bytes(format) == n && rs8_index_bytes(format) == n);
        assert(rs8_matches_image(2, format) && !rs8_matches_image(RS8_BUMP, format));
        assert(!rs8_auto_format(format) && !rs8_srgb_format(format) && !rs8_volume_format(format, 1));
        assert(rs8_image_layout(&im, 0, 8, 0) && !rs8_image_layout(&im, 0, 7, 0));
        assert(rs8_image_valid(&im, 0, 1032) && !rs8_image_valid(&im, 0, 1031));
        im.offset[0] = 2;
        assert(!rs8_image_valid(&im, 0, sizeof ram));
        im.offset[0] = 0;
        assert(rs8_mip_storage(&im, sizeof ram) == sizeof ram);
        assert(im.levels == 2 && rs8_offset_at(&im, 1) == 1032 && rs8_pitch_at(&im, 1) == 4);
        assert(!rs8_image_valid(&im, 0, sizeof ram - 1));
        unsigned colors[256];
        for (unsigned i = 0; i < 256; ++i) colors[i] = 0x91bc20efu ^ (0x27319465u * i);
        memcpy(ram + 8, colors, sizeof colors);
        for (unsigned v = 0; v < (1u << (8*n)); ++v) {
            unsigned rgb = colors[v & 255];
            if (n == 2) rgb = (rgb & 0xffffffu) | ((v >> 8) << 24);
            memcpy(ram, &v, n);
            assert(rs8_pack(rs8_sample(ram, &im, &stage, (RS8UV){0,0}, 0, false)) == rgb);
            ++checked;
        }
        // The midpoint of indices 0 and 254 is green. The filtered
        // colour must be the midpoint of their red and blue entries.
        colors[0] = 0x10e00020u;
        colors[254] = 0xf02000e0u;
        colors[127] = 0xff00ff00u;
        memcpy(ram + 8, colors, sizeof colors);
        ram[0] = 0;
        ram[n] = ram[1032] = 254;
        if (n == 2) ram[1] = ram[3] = ram[1033] = 0x40;
        unsigned expected = n == 2 ? 0x40800080u : 0x80800080u;
        assert(rs8_pack(rs8_sample(ram, &im, &stage, (RS8UV){.5f,.25f}, 0, true)) == expected);
        assert(rs8_pack(rs8_filter_mip(ram, &im, &stage, (RS8UV){0,0}, (RS8Mip){0,0,.5f})) == expected);
    }
    assert(checked == 65792);
    puts("RS-GPU: 65792 P8/A8P8 texels, independent alpha and palette lookup before filtering OK");
}

static void check_channel_textures(void)
{
    unsigned checked = 0;
    static const unsigned width[] = {1,1,1,1, 2,2,2,2, 4,4};
    for (unsigned f = RS8_L8; f < RS8_A2B10G10R10; ++f) {
        unsigned n = width[f-RS8_L8], count = n == 1 ? 256 : 65536;
        assert(rs8_pixel_bytes(f) == n && !rs8_block_bytes(f));
        assert(rs8_matches_image(2, f) && !rs8_matches_image(RS8_BUMP, f));
        RS8Image im = {.width=3,.height=1,.format=f,.levels=1,.pitch={3*n},.offset={n}};
        assert(rs8_image_valid(&im, n, 4*n) && !rs8_image_valid(&im, n, 4*n-1));
        im.pitch[0]--;
        assert(!rs8_image_valid(&im, n, 4*n));
        uint8_t *value = malloc(n);
        assert(value);
        // Use a padded second row and a separate last mip. Complementary
        // endpoints have a known midpoint even in 3:3:2 and L16.
        RS8Image pair = {.width=2,.height=2,.format=f,.levels=2,.pitch={4*n,n},.offset={n,9*n}};
        RS8PSMap map = {.stage={.u=3,.v=3,.mag=2,.min=2,.mip=3}};
        map.face[3] = pair;
        uint8_t ram[40] = {0};
        assert(rs8_image_valid(&pair, n, 10*n));
        for (unsigned i = 0; i < count; ++i) {
            unsigned v = n == 4 ? i * 0x9e3779b1u : i;
            memcpy(value, &v, n);
            RS8Color c = rs8_texel(value, f);
            assert(rs8_pack(c) == channel_reference(f, v));
            if (f == RS8_L16) assert(fabs((double)c.x - v / 65535.) < 0x1p-24);
            unsigned inv = ~v & (UINT32_MAX >> (32-8*n));
            memcpy(ram + 5*n, &v, n);
            memcpy(ram + 6*n, &inv, n);
            memcpy(ram + 9*n, &inv, n);
            RS8UV left = {.25f,.75f}, center = {.5f,.75f};
            RS8Color result = rs8_vs_filter(ram, &map, 3, 3, left, 0.f, 0.f);
            assert(rs8_pack(result) == channel_reference(f, v));
            if (f == RS8_L16) assert(fabs((double)result.x - v / 65535.) < 0x1p-24);
            assert(rs8_pack(rs8_vs_filter(ram, &map, 3, 3, left, 0.f, 1.f)) == channel_reference(f, inv));
            RS8Color mid = rs8_vs_filter(ram, &map, 3, 3, center, 0.f, 0.f);
            RS8Color mip = rs8_vs_filter(ram, &map, 3, 3, left, 0.f, .5f);
            unsigned zero = channel_reference(f, 0);
            for (unsigned k = 0; k < 4; ++k) {
                float expect = k == 3 ? (zero ? 1.f : .5f) : f == RS8_A8 ? 0.f : .5f;
                assert(fabsf(mid[k] - expect) < 0x1p-22f && fabsf(mip[k] - expect) < 0x1p-22f);
            }
        }
        free(value);
        checked += count;
    }
    assert(!rs8_channel_bytes(RS8_CHANNEL_END) && !rs8_matches_image(2, UINT32_MAX));
    check_wide_normalized();
    check_vertex_filter_grid();
    check_vertex_tap_order();
    check_vertex_mip_taps();
    check_cxv8u8();
    check_indexed_textures();
    check_422_textures();
    check_depth_textures();
    check_rgb_pairs();
    printf("RS-GPU: %u alpha, luminance, packed RGB and ABGR decodes and vertex lookups OK\n", checked);
}
