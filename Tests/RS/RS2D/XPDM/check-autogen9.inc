// Independent reference for all implicit levels, including textures
// with one axis of length one and non-power-of-two transitions.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned mip_request9(ND2 *d, const RS8AutoMip *q)
{
    Machine *m = d->context;
    memcpy((BYTE *)m->pages + ND2_PAGE - 13, q, sizeof *q);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - 13);
    nd2_write(d, ND2_CONTROL + 0x38, 4, RS8_AUTOGEN);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static uint32_t mip_oracle9(const uint32_t *src, unsigned pitch, unsigned w, unsigned h,
                            unsigned x, unsigned y, unsigned filter)
{
    unsigned nx = w == 1 ? 1 : w/2, ny = h == 1 ? 1 : h/2;
    double u = (x+.5)*w/nx, v = (y+.5)*h/ny;
    if (filter == 1) return src[(unsigned)v*pitch + (unsigned)u];
    unsigned i = u-.5, j = v-.5;
    u -= i+.5;
    v -= j+.5;
    const uint32_t *a = src + j*pitch + i, *b = j+1 < h ? a+pitch : a;
    uint32_t result = 0;
    for (unsigned k = 0; k < 32; k += 8) {
        double top = ((a[0] >> k) & 255)*(1-u) + ((a[i+1<w] >> k) & 255)*u;
        double bottom = ((b[0] >> k) & 255)*(1-u) + ((b[i+1<w] >> k) & 255)*u;
        // Exact .5 ties round upwards. This epsilon is smaller than
        // any nonzero weight in the test dimensions below.
        result |= (uint32_t)(top*(1-v) + bottom*v + .500000001) << k;
    }
    return result;
}

// Independent reference in native channel units. Point picks one
// pixel. Linear and anisotropic reductions mix the four neighbours.
typedef struct { unsigned format, bytes; int bits[4]; } MipLayout9;

static uint64_t reference_texel9(const uint8_t *p, unsigned bytes)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < bytes; ++i) value |= (uint64_t)p[i] << (8*i);
    return value;
}

static uint64_t reference_packed9(const uint8_t *p, unsigned stride, const MipLayout9 *layout,
                                  unsigned w, unsigned h, unsigned x, unsigned y, unsigned filter)
{
    unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1, bytes = layout->bytes;
    double u = (x+.5)*w/nx, v = (y+.5)*h/ny;
    if (filter == 1) return reference_texel9(p + (unsigned)v*stride + (unsigned)u*bytes, bytes);
    unsigned i = u-.5, j = v-.5;
    u -= i+.5;
    v -= j+.5;
    uint64_t result = 0;
    unsigned shift = 0;
    for (unsigned n = 0; n < 4 && layout->bits[n]; ++n) {
        int width = layout->bits[n];
        unsigned bits = width < 0 ? -width : width;
        double value = 0;
        for (unsigned k = 0; k < 4; ++k) {
            unsigned col = i + ((k & 1) && i+1 < w), row = j + ((k & 2) && j+1 < h);
            uint64_t texel = reference_texel9(p + row*stride + col*bytes, bytes);
            int sample = (texel >> shift) & ((1u << bits)-1);
            if (width < 0 && sample >= (1 << (bits-1))) {
                sample -= 1 << bits;
                if (sample == -(1 << (bits-1))) ++sample;
            }
            value += sample*(k & 1 ? u : 1-u)*(k & 2 ? v : 1-v);
        }
        int rounded = (int)(value + (value < 0 ? -.50000001 : .50000001));
        result |= ((uint64_t)rounded & ((1u << bits)-1)) << shift;
        shift += bits;
    }
    assert(shift == bytes*8);
    return result;
}

// Keep arbitrary mantissas, both signs and a bounded exponent so the
// independent reference can check finite results exactly.
static uint8_t mip_input9(unsigned i, unsigned face, unsigned unit)
{
    uint8_t b = ((i*191u + face*37u)*99991u) >> 11;
    if (!unit || (i+1) % unit) return b;
    return (b & 0x80) | (unit == 2 ? 0x30 + (b & 15) : 0x3e + (b & 3));
}

static void reference_float9(const uint8_t *out, const uint8_t *p, unsigned pitch, unsigned step,
                             unsigned unit, unsigned w, unsigned h, unsigned x, unsigned y, unsigned filter)
{
    unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1;
    double u = (x+.5)*w/nx, v = (y+.5)*h/ny;
    if (filter == 1) {
        assert(!memcmp(out, p + (unsigned)v*pitch + (unsigned)u*step, step));
        return;
    }
    unsigned i = u-.5, j = v-.5;
    double fx = round((u-i-.5)*2*nx), fy = round((v-j-.5)*2*ny);
    for (unsigned c = 0; c < step; c += unit) {
        double sum = 0;
        for (unsigned n = 0; n < 4; ++n) {
            double weight = (n & 1 ? fx : 2*nx-fx) * (n & 2 ? fy : 2*ny-fy);
            if (weight) sum += weight * rs8_read_channel(p+(j+(n>>1))*pitch+(i+(n&1))*step+c, unit);
        }
        double value = sum / (4*nx*ny);
        if (unit == 2 && value) {
            // Round to an eleven-bit significand or a binary16 subnormal.
            int exponent;
            frexp(value, &exponent);
            int shift = exponent < -13 ? 24 : 11-exponent;
            value = ldexp(nearbyint(ldexp(value, shift)), -shift);
        }
        assert(rs8_read_channel(out+c, unit) == (float)value);
    }
}

static void float_edges9(ND2 *d)
{
    uint8_t *src = (uint8_t *)d->pixels + FB_SIZE;
    RS8AutoMip q = {RS8_AUTOGEN_FLOAT, sizeof q, 2, RS8_R16F, 2, 2, 1, {{FB_SIZE, 4}}};
    // A tiny fourth contribution can place a value just above the tie
    // even when converting the sum to binary32 would lose it.
    for (unsigned sign = 0; sign <= 0x8000; sign += 0x8000)
    for (unsigned extra = 0; extra < 2; ++extra) {
        uint16_t h[] = {sign | 0x4400, sign | 0x1800, sign, sign | extra, 0, 0xcccc};
        memcpy(src, h, sizeof h);
        assert(mip_request9(d, &q) == ND2_OK);
        memcpy(h, src, sizeof h);
        assert(h[4] == (sign | 0x3c00 | extra) && h[5] == 0xcccc);
    }
    uint32_t words[] = {0x7f7fffff, 0x80000000, 1, 0x7f800000, 0x7f800321};
    q.format = RS8_R32F;
    q.face[0].pitch = 8;
    for (unsigned n = 0; n < sizeof words/sizeof *words; ++n) {
        q.filter = n == 4 ? 1 : 2;
        for (unsigned i = 0; i < 4; ++i) memcpy(src+4*i, words+n, 4);
        assert(mip_request9(d, &q) == ND2_OK);
        assert(!memcmp(src+16, words+n, 4));
    }
    // At 1x2 the horizontal neighbour has no weight.
    q.filter = 2;
    q.width = 1;
    for (unsigned i = 0; i < 4; ++i) memcpy(src+4*i, words+3, 4);
    assert(mip_request9(d, &q) == ND2_OK && !memcmp(src+16, words+3, 4));
}

static void automatic_packed9(ND2 *d)
{
    const MipLayout9 layouts[] = {
        {RS8_565, 2, {5,6,5}}, {RS8_X1555, 2, {5,5,5,1}}, {RS8_1555, 2, {5,5,5,1}},
        {RS8_4444, 2, {4,4,4,4}}, {RS8_L8, 1, {8}}, {RS8_A8, 1, {8}},
        {RS8_A4L4, 1, {4,4}}, {RS8_R332, 1, {2,3,3}}, {RS8_A8L8, 2, {8,8}},
        {RS8_A8332, 2, {2,3,3,8}}, {RS8_X4444, 2, {4,4,4,4}}, {RS8_L16, 2, {16}},
        {RS8_ABGR8, 4, {8,8,8,8}}, {RS8_XBGR8, 4, {8,8,8,8}},
        {RS8_A2B10G10R10, 4, {10,10,10,2}}, {RS8_A2R10G10B10, 4, {10,10,10,2}},
        {RS8_G16R16, 4, {16,16}}, {RS8_ABGR16, 8, {16,16,16,16}},
        {RS8_R16F, 2, {0}}, {RS8_G16R16F, 4, {0}}, {RS8_ABGR16F, 8, {0}},
        {RS8_R32F, 4, {0}}, {RS8_G32R32F, 8, {0}}, {RS8_ABGR32F, 16, {0}},
        // Negative widths are signed, all others are unsigned.
        {RS8_V8U8, 2, {-8,-8}}, {RS8_L6V5U5, 2, {-5,-5,6}}, {RS8_X8L8V8U8, 4, {-8,-8,8,8}},
        {RS8_Q8W8V8U8, 4, {-8,-8,-8,-8}}, {RS8_V16U16, 4, {-16,-16}},
        {RS8_A2W10V10U10, 4, {-10,-10,-10,2}}, {RS8_Q16W16V16U16, 8, {-16,-16,-16,-16}},
        {RS8_CXV8U8, 2, {-8,-8}}
    };
    const unsigned sizes[][2] = {{1,1}, {1,17}, {13,1}, {2,2}, {3,5}, {4,2}, {7,4},
                                 {8,8}, {13,13}, {32,32}, {63,64}, {257,129}, {4096,1}};
    enum { STRIDE = 1048576 };
    uint8_t *base = (uint8_t *)d->pixels + FB_SIZE;
    unsigned total = 0, floating = 0, vectors = 0;
    unsigned features = nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES8, 4);
    assert(nd2_features8(features, ND2_AUTOGEN_16 | ND2_AUTOGEN_CHANNELS | ND2_AUTOGEN_UNORM |
                         ND2_AUTOGEN_FLOAT | ND2_AUTOGEN_SIGNED));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 255, ND2_AUTOGEN_16));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 511, ND2_AUTOGEN_CHANNELS));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 1023, ND2_AUTOGEN_UNORM));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 4095, ND2_AUTOGEN_FLOAT));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 16383, ND2_AUTOGEN_SIGNED));
    assert(!rs8_auto_enabled(~0u, RS8_P8) && !rs8_auto_enabled(~0u, RS8_A8P8));
    uint16_t codes[4] = {0x8080, 0x817f, 0x8080, 0x817f}, result;
    rs8_mip_vector((uint8_t *)&result, (uint8_t *)codes, 4, 2, RS8_CXV8U8, 1, 1, 2, 2);
    assert(result == 0x8100);
    uint64_t extremes[4] = {UINT64_C(0x80007fff80007fff), 0, 0, UINT64_C(0x80007fff80007fff)}, large;
    rs8_mip_vector((uint8_t *)&large, (uint8_t *)extremes, 16, 8, RS8_Q16W16V16U16, 2047,2047,4094,4094);
    assert(large == UINT64_C(0xc0004000c0004000));
    for (unsigned bits = 10; bits <= 16; bits += 6) {
        assert(rs8_mip_wide_half(~0u,~0u,~0u,~0u,bits) == ~0u);
        assert(rs8_mip_wide_linear(~0u,~0u,~0u,~0u,bits,2047,2047,4094,4094) == ~0u);
        unsigned half = bits == 10 ? 0xa0080200u : 0x80008000u;
        assert(rs8_mip_wide_half(~0u,0,0,~0u,bits) == half);
        assert(rs8_mip_wide_linear(~0u,0,0,~0u,bits,2047,2047,4094,4094) == half);
    }
    // Largest power-of-two reduction and a non-integral sampling location.
    assert(rs8_linear_packed(65535,65535,65535,65535,RS8_L16,2048,2048,4096,4096) == 65535);
    assert(rs8_linear_packed(65535,0,0,65535,RS8_L16,2047,2047,4094,4094) == 32768);
    for (unsigned k = 0; k < sizeof layouts/sizeof *layouts; ++k) {
        unsigned fmt = layouts[k].format, step = layouts[k].bytes;
        unsigned unit = layouts[k].bits[0] ? 0 : fmt < RS8_R32F ? 2 : 4;
        int vectors9 = layouts[k].bits[0] < 0;
        unsigned extension = vectors9 ? RS8_AUTO_SIGNED : unit ? RS8_AUTO_FLOAT : k < 4 ? RS8_AUTO_RGB16 :
                             k < 14 ? RS8_AUTO_CHANNELS : RS8_AUTO_UNORM;
        unsigned version = vectors9 ? RS8_AUTOGEN_SIGNED : unit ? RS8_AUTOGEN_FLOAT : k < 4 ? RS8_AUTOGEN_PACKED :
                           k < 14 ? RS8_AUTOGEN_CHANNELS : RS8_AUTOGEN_UNORM;
        assert(!rs8_auto_enabled(~extension, fmt) && !rs8_auto_enabled(extension, fmt));
        assert(rs8_auto_enabled(RS8_AUTO_RGB32 | extension, fmt));
        for (unsigned n = 0; n < sizeof sizes/sizeof *sizes; ++n)
        for (unsigned filter = 1; filter <= 3; ++filter) {
            unsigned w = sizes[n][0], h = sizes[n][1], pitch = w == 4096 ? w*step : (step*w+15) & ~(step > 4 ? step-1 : 3u);
            unsigned count = w == h ? 6 : 1;
            RS8AutoMip q = {version, sizeof q, filter, fmt, w, h, count, {{0,0}}};
            for (unsigned face = 0; face < count; ++face) {
                uint8_t *pixels = base + STRIDE*face;
                q.face[face].base = FB_SIZE + STRIDE*face;
                q.face[face].pitch = pitch;
                assert(pitch*h < 3*STRIDE/4);
                for (unsigned i = 0; i < pitch*h; ++i) pixels[i] = mip_input9(i, face, unit);
                memset(pixels+pitch*h, 0xcd, STRIDE-pitch*h);
            }
            d->texture_epoch = 47;
            RS8AutoMip bad = q;
            for (bad.version = RS8_AUTOGEN_VERSION; bad.version <= RS8_AUTOGEN_SIGNED; ++bad.version)
                if (bad.version != version) assert(mip_request9(d, &bad) == ND2_INVALID);
            bad = q;
            bad.format = RS8_8888;
            assert(mip_request9(d, &bad) == ND2_INVALID);
            bad = q;
            bad.face[count-1].pitch = step*w-1;
            assert(mip_request9(d, &bad) == ND2_INVALID);
            assert(d->texture_epoch == 47 && base[pitch*h] == 0xcd);
            assert(mip_request9(d, &q) == ND2_OK && !d->texture_epoch);
            for (unsigned face = 0; face < count; ++face) {
                const uint8_t *pixels = base + STRIDE*face, *src = pixels;
                unsigned width = w, height = h, stride = pitch;
                for (unsigned i = 0; i < pitch*h; ++i)
                    assert(src[i] == mip_input9(i, face, unit));
                while (width > 1 || height > 1) {
                    unsigned nx = width > 1 ? width/2 : 1, ny = height > 1 ? height/2 : 1;
                    unsigned next = (nx*step+3u) & ~3u;
                    const uint8_t *dest = src + stride*height;
                    assert(dest + next*ny < pixels + STRIDE);
                    for (unsigned y = 0; y < ny; ++y) {
                        for (unsigned x = 0; x < nx; ++x) {
                            const uint8_t *out = dest + y*next + x*step;
                            if (unit) {
                                reference_float9(out, src, stride, step, unit, width, height, x,y,filter);
                                ++floating;
                            } else {
                                assert(reference_texel9(out, step) ==
                                       reference_packed9(src, stride, layouts+k, width, height, x,y,filter));
                                if (vectors9) ++vectors;
                                else ++total;
                            }
                        }
                        for (unsigned j = nx*step; j < next; ++j) assert(dest[y*next+j] == 0xcd);
                    }
                    src = dest;
                    width = nx; height = ny; stride = next;
                }
                assert(src[stride*height] == 0xcd);
            }
        }
    }
    printf("Direct3D 9: %u packed automatic mip texels, six faces and row padding OK\n", total);
    printf("Direct3D 9: %u signed automatic mip texels, extrema and unsigned channels OK\n", vectors);
    float_edges9(d);
    printf("Direct3D 9: %u floating automatic mip texels, precision and special values OK\n", floating);
}

static void automatic_levels9(void)
{
    ND2 d;
    Machine m = {0};
    assert(nd2_create(&d, fetch_page, &m));
    d.state.active = 1;
    d.state.mode = 2;
    d.extension = dispatch;
    RS8AutoMip q = {RS8_AUTOGEN_VERSION, sizeof q, 2, RS8_8888, 8, 8, 1, {{FB_SIZE, 32}}};
    assert(mip_request9(&d, &q) == ND2_UNSUPPORTED);
    d.gpu = calloc(1, ND2_GPU_BYTES);
    assert(d.gpu && nd2_features2(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4), ND2_AUTOGEN));
    m.deny = 1;
    assert(mip_request9(&d, &q) == ND2_INVALID);
    m.deny = 0;
    automatic_packed9(&d);
    const unsigned dims[] = {1,2,3,4,5,7,8,9,13,16,29,32,47,64,127,256,513};
    unsigned tested = 0;
    uint32_t *base = d.pixels + FB_SIZE/4;
    for (unsigned ix = 0; ix < sizeof dims/sizeof dims[0]; ++ix)
    for (unsigned iy = 0; iy < sizeof dims/sizeof dims[0]; ++iy)
    for (unsigned f = 1; f <= 3; ++f) {
        unsigned w = dims[ix], h = dims[iy], pitch = w + 3;
        q.width = w; q.height = h; q.filter = f;
        q.format = ix & 1 ? RS8_X8888 : RS8_8888;
        q.face[0].pitch = 4*pitch;
        unsigned count = pitch*h;
        for (unsigned a = w, b = h; a>1 || b>1;) {
            a = a>1 ? a/2 : 1;
            b = b>1 ? b/2 : 1;
            count += a*b;
        }
        for (unsigned i = 0; i < pitch*h; ++i) base[i] = (i+11u)*2654435769u;
        base[count] = 0x81234567;
        d.written = FB_SIZE + 4*pitch*h;
        d.texture_epoch = 19;
        assert(mip_request9(&d, &q) == ND2_OK && !d.texture_epoch);
        assert(d.written == FB_SIZE + 4*count && base[count] == 0x81234567);
        for (unsigned i = 0; i < pitch*h; ++i) assert(base[i] == (i+11u)*2654435769u);
        const uint32_t *src = base;
        while (w>1 || h>1) {
            const uint32_t *dst = src + pitch*h;
            unsigned nx = w>1 ? w/2 : 1, ny = h>1 ? h/2 : 1;
            for (unsigned y = 0; y < ny; ++y) for (unsigned x = 0; x < nx; ++x) {
                assert(dst[y*nx+x] == mip_oracle9(src,pitch,w,h,x,y,f));
                ++tested;
            }
            src = dst;
            pitch = w = nx;
            h = ny;
        }
    }
    q = (RS8AutoMip){RS8_AUTOGEN_VERSION, sizeof q, 2, RS8_8888, 8, 8, 6, {{0}}};
    for (unsigned j = 0; j < 6; ++j) {
        q.face[j].base = FB_SIZE + j*512;
        q.face[j].pitch = 32;
        for (unsigned i = 0; i < 85; ++i) base[128*j+i] = i<64 ? 0x13372200+j : 0;
    }
    d.texture_epoch = 42;
    for (unsigned j = 0; j < 14; ++j) {
        RS8AutoMip bad = q;
        switch (j) {
            case 0: ++bad.version; break;
            case 1: --bad.size; break;
            case 2: bad.filter = 0; break;
            case 3: bad.filter = 4; break;
            case 4: bad.format = RS8_DXT1; break;
            case 5: --bad.width; break;
            case 6: bad.height = bad.width = 2049; break;
            case 7: bad.count = 7; break;
            case 8: bad.count = 0; break;
            case 9: bad.face[5].base = FB_SIZE + 336; break;
            case 10: bad.face[5].base = VRAM - 336; break;
            case 11: bad.face[5].pitch = 28; break;
            case 12: bad.face[5].base = FB_SIZE - 4; break;
            case 13: bad.face[5].pitch = ~0u; break;
        }
        assert(mip_request9(&d, &bad) == ND2_INVALID && d.texture_epoch == 42);
        for (unsigned k = 0; k < 6; ++k) assert(!base[k*128+64]);
    }
    RS8Image images[6];
    assert(!rs8_auto_images(images, &q, FB_SIZE+5*512+336, 1024, XPDM_BYTES));
    assert(mip_request9(&d, &q) == ND2_OK);
    for (unsigned k = 0; k < 6; ++k) assert(base[k*128+84] == 0x13372200+k);
    // 13 -> 6 -> 3 -> 1. The 13-wide level is padded. Check
    // both the implicit levels and the boundary between the faces.
    q.width = q.height = 13;
    for (unsigned f = 1; f <= 3; ++f) {
        q.filter = f;
        for (unsigned k = 0; k < 6; ++k) {
            q.face[k].base = FB_SIZE + 1024*k;
            q.face[k].pitch = 64;
            uint32_t *face = base + 256*k;
            for (unsigned j = 0; j < 256; ++j) face[j] = (1000*k+j)*2654435769u;
        }
        RS8AutoMip overlap = q;
        overlap.face[5].base -= 12; // overlap face 4 by just its final texel
        assert(mip_request9(&d, &overlap) == ND2_INVALID);
        for (unsigned k = 0; k < 6; ++k)
            assert(base[256*k+208] == (1000*k+208)*2654435769u);
        assert(mip_request9(&d, &q) == ND2_OK);
        for (unsigned k = 0; k < 6; ++k) {
            const uint32_t *face = base + 256*k, *src = face;
            unsigned pitch = 16;
            for (unsigned w = 13; w > 1; w >>= 1) {
                const uint32_t *next = src + pitch*w;
                for (unsigned y = 0; y < w/2; ++y) for (unsigned x = 0; x < w/2; ++x)
                    assert(next[y*(w/2)+x] == mip_oracle9(src,pitch,w,w,x,y,f));
                pitch = w/2;
                src = next;
            }
            assert(src == face+253 && face[254] == (1000*k+254)*2654435769u);
        }
    }
    nd2_destroy(&d);
    printf("RS-GPU automatic mipmaps: %u texels, six cube faces, overlap and invalid packets OK\n", tested);
}

// Only texture sources may use the upper heap. Check both sides of
// the old limit, the last complete mip tail and the first DDB page.
static unsigned texture_rect9(ND2 *d, const ND2Rect *q)
{
    Machine *m = d->context;
    memcpy(m->pages[0], q, sizeof *q);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x4000);
    nd2_write(d, ND2_CONTROL + 0x38, 4, ND2_RECT);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static void texture_heap9(void)
{
    Machine m = {.cards=1};
    ND2 d;
    const unsigned reg = ND2_CONTROL + ND2_GPU_FEATURES6;
    const unsigned color = 0xff13a7cf;
    RS8AutoMip q = {RS8_AUTOGEN_VERSION, sizeof q, 2, RS8_8888, 2, 2, 1, {{ND2_TEXTURE_END-20, 8}}};
    for (unsigned expanded = 0; expanded <= 1; ++expanded) {
        assert(nd2_create(&d, fetch_page, &m));
        d.ddb = true;
        if (expanded) assert(nd2_expand_vram(&d));
        assert(nd2_texture_end(&d) == ND2_SIZE && !nd2_read(&d, reg, 4));
        d.gpu = calloc(1, ND2_GPU_BYTES);
        d.extension = dispatch;
        d.state.active = 1;
        d.state.mode = 2;
        assert(d.gpu && nd2_features6(nd2_read(&d, reg, 4), ND2_TEXTURE_HEAP) == expanded);
        if (expanded) break;
        assert(mip_request9(&d, &q) == ND2_INVALID && !d.written);
        nd2_destroy(&d);
    }
    const unsigned last = (ND2_TEXTURE_END-ND2_SIZE)/ND2_PAGE-1;
    for (unsigned k = 0; k < 4; ++k) {
        d.texture_epoch = 27;
        nd2_write(&d, ND2_BASE+q.face[0].base+k*4, 4, color);
        assert(!d.texture_epoch && !d.written);
    }
    assert(d.vram->bits[last/64] == (UINT64_C(1) << (last%64)));
    d.texture_epoch = 29;
    q.face[0].base += 4;
    assert(mip_request9(&d, &q) == ND2_INVALID && d.texture_epoch == 29);
    q.face[0].base -= 4;
    assert(mip_request9(&d, &q) == ND2_OK && !d.texture_epoch && !d.written);
    assert(d.pixels[ND2_TEXTURE_END/4-1] == color && !d.pixels[ND2_TEXTURE_END/4]);
    // Only the 1x1 level crosses the page. No guest write touches it.
    for (unsigned i = 0; i <= 1; ++i) {
        unsigned base = ND2_SIZE + i * 2 * ND2_PAGE;
        q.face[0].base = base - 16;
        for (unsigned k = 0; k < 4; ++k)
            nd2_write(&d, ND2_BASE+q.face[0].base+k*4, 4, color);
        assert(!d.pixels[base/4] && !(d.vram->bits[0] & (1u << (2*i))));
        assert(mip_request9(&d, &q) == ND2_OK && d.pixels[base/4] == color);
        assert(d.written == ND2_SIZE && (d.vram->bits[0] & (1u << (2*i))));
    }
    assert(d.vram->bits[0] == 7);
    // The packed 1x1 level has two bytes of row padding on its own page.
    unsigned page = ND2_SIZE + 4*ND2_PAGE;
    RS8AutoMip packed = {RS8_AUTOGEN_PACKED, sizeof packed, 2, RS8_4444, 2, 2, 1, {{page-8, 4}}};
    nd2_write(&d, ND2_BASE+page-8, 4, 0x0000ffff);
    nd2_write(&d, ND2_BASE+page-4, 4, 0xffff0000);
    assert(d.vram->bits[0] == 15 && !d.pixels[page/4]);
    assert(mip_request9(&d, &packed) == ND2_OK && d.pixels[page/4] == 0x00008888);
    assert(d.vram->bits[0] == 31 && d.written == ND2_SIZE);
    // The one-byte tail must leave all three bytes of padding untouched.
    page += 2*ND2_PAGE;
    RS8AutoMip small = {RS8_AUTOGEN_CHANNELS, sizeof small, 2, RS8_A4L4, 2, 2, 1, {{page-8, 4}}};
    nd2_write(&d, ND2_BASE+page-8, 4, 0x7777f00f);
    nd2_write(&d, ND2_BASE+page-4, 4, 0x77770ff0);
    assert(d.vram->bits[0] == 63 && !d.pixels[page/4]);
    assert(mip_request9(&d, &small) == ND2_OK && d.pixels[page/4] == 0x88);
    assert(d.vram->bits[0] == 127 && d.written == ND2_SIZE);
    packed.face[0].base = ND2_TEXTURE_END-8;
    d.texture_epoch = 59;
    assert(mip_request9(&d, &packed) == ND2_INVALID && d.texture_epoch == 59);
    assert(d.pixels[ND2_TEXTURE_END/4-1] == color && !d.pixels[ND2_TEXTURE_END/4]);
    RS8Packet draw = {.version=RS8_VERSION_XRGB, .size=sizeof draw, .cards=1, .width=8, .height=8,
        .vertices=0x4ff1, .bytes=128, .stride=32, .fvf=0x1c4, .primitive=RS8_FAN, .count=2,
        .style={.cull=1, .shade=2,
                .stage={.color=2, .color1=2, .alpha=2, .alpha1=2, .u=3, .v=3, .min=1, .mag=1, .mip=1}},
        .image={.width=1, .height=1, .levels=1, .format=RS8_8888, .offset={ND2_TEXTURE_END-4}, .pitch={4}}};
    struct Vertex {float x,y,z,rw; uint32_t color,secondary; float u,v;} vertices[4] = {
        {0,0,.5f,1,~0u,0,0,0}, {8,0,.5f,1,~0u,0,1,0},
        {8,8,.5f,1,~0u,0,1,1}, {0,8,.5f,1,~0u,0,0,1}};
    memcpy((BYTE *)m.pages + draw.vertices-0x4000, vertices, sizeof vertices);
    assert(issue8(&d, &draw, RS8_DRAW) == ND2_OK);
    assert(issue8(&d, &draw, RS8_END) == ND2_OK);
    CopyRequest read = {XPDM_VERSION, sizeof read, XPDM_XRGB, 1, ND2_SIZE, 32, 8, 8};
    assert(issue(&d, read.code, &read) == ND2_INVALID);
    read.base = XPDM_HEAP;
    assert(issue(&d, read.code, &read) == ND2_OK);
    for (unsigned i = 0; i < 64; ++i) assert(d.pixels[XPDM_HEAP/4+i] == (color & 0xffffff));
    draw.image.offset[0] = ND2_TEXTURE_END;
    assert(issue8(&d, &draw, RS8_DRAW) == ND2_UNSUPPORTED);
    draw.image.offset[0] = ND2_DDB_FIRST;
    assert(issue8(&d, &draw, RS8_DRAW) == ND2_UNSUPPORTED);
    ND2Rect rect = {.version=ND2_RECT_TEXTURE, .size=sizeof rect, .operation=ND2_RECT_COPY,
        .bits=32, .width=1, .height=1, .source={ND2_TEXTURE_END-4,4,1,1,0,0}, .target={XPDM_HEAP,4,1,1,0,0}};
    assert(texture_rect9(&d, &rect) == ND2_OK && d.pixels[XPDM_HEAP/4] == color);
    rect.source.base += 4;
    assert(texture_rect9(&d, &rect) == ND2_INVALID);
    rect.source.base = XPDM_HEAP;
    rect.target.base = ND2_SIZE;
    assert(texture_rect9(&d, &rect) == ND2_INVALID);
    nd2_destroy(&d);
    puts("RS-GPU texture heap: bounds, scanout exclusion, cache invalidation and sparse mips OK");
}
