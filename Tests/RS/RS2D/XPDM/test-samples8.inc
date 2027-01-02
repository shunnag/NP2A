// Actual MMIO submission, including a cross-page transfer descriptor.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned samples_request(ND2 *d, unsigned op, XpdmSamples m)
{
    Machine *vm = d->context;
    m.target.code = op;
    memcpy((BYTE *)vm->pages + ND2_PAGE - 43, &m, sizeof m);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - 43);
    nd2_write(d, ND2_CONTROL + 0x38, 4, op);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static unsigned sample_draw8(ND2 *d, RS8Packet q, unsigned op, unsigned mask)
{
    if (op & RS8_AA9) q.cards |= mask << RS8_AA9_SHIFT;
    else op |= mask << RS8_AA_SHIFT;
    return issue8(d, &q, op);
}

// Exercise every channel sum at 9x. Give neighbouring channels
// different remainders so a packed division cannot pass by accident.
static void check_resolve9(uint16_t *data, bool legacy)
{
    rs8_configure_raster(legacy ? "legacy" : NULL, NULL, NULL, NULL);
    for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
        unsigned count = 9 * (bytes == 2 ? 63 : 255) + 1;
        unsigned expected[1024];
        for (unsigned base = 0; base < count; base += 1024) {
            unsigned width = count - base < 1024 ? count - base : 1024;
            for (unsigned x = 0; x < width; ++x) {
                unsigned sum = base+x;
                for (unsigned i = 0; i < 9; ++i) {
                    unsigned value = 0, combined = 0;
                    for (unsigned c = 0, shift = 0; shift < bytes*8; ++c) {
                        unsigned bits = bytes == 4 ? 8 : c == 1 ? 6 : 5;
                        unsigned range = 9 * ((1u << bits)-1) + 1;
                        unsigned s = (sum + 97*c) % range;
                        value |= ((s + i) / 9) << shift;
                        bool truncate = legacy && bytes == 4 && c < 3;
                        combined |= (unsigned)(s / 9.0 + (truncate ? 0 : .5)) << shift;
                        shift += bits;
                    }
                    uint16_t *p = data + i * (ND2_GPU_BYTES/2);
                    if (bytes == 4) ((uint32_t *)p)[x] = value;
                    else p[x] = (uint16_t)value;
                    expected[x] = combined;
                }
            }
            uint32_t rgba[1024];
            uint16_t rgb[1024];
            rs8_resolve_row(bytes == 4 ? (void *)rgba : (void *)rgb, data, width, bytes, 9);
            for (unsigned x = 0; x < width; ++x)
                assert((bytes == 4 ? rgba[x] : rgb[x]) == expected[x]);
        }
    }
}

static void check_glide_pair32(ND2 *d, RS8Packet q)
{
    // The guest sees one lockable ARGB image and the first depth sample.
    // Both taps must survive a read/modify/write of unrelated pixels.
    d->state.active = ND2_XRGB;
    q.version = RS8_VERSION_XRGB;
    q.cards = 1 | RS8_GLIDE_SS2;
    q.width = q.right = 640;
    q.height = q.bottom = 480;
    q.background = 0x578b5192;
    q.clear_stencil = 0xa6;
    unsigned clear = RS8_CLEAR | RS8_AA2 | RS8_ARGB | RS8_D24S8;
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2A8));
    unsigned capacity = d->gpu_capacity;
    d->gpu_capacity = 4;
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2A8));
    assert(issue8(d, &q, clear) == ND2_INVALID);
    d->gpu_capacity = capacity;
    d->gpu_samples = 0;
    q.clear = rs8_glide_clear(7, 5, 0xf0);
    assert(issue8(d, &q, clear) == ND2_INVALID);
    q.clear = 7;
    assert(issue8(d, &q, clear ^ RS8_ARGB) == ND2_INVALID);
    assert(issue8(d, &q, clear | RS8_SRGB_WRITE) == ND2_INVALID);
    assert(issue8(d, &q, clear ^ RS8_AA2) == ND2_INVALID);
    assert(issue8(d, &q, clear) == ND2_OK && d->gpu_samples == 2);
    unsigned i = ND2_GPU_PITCH+1;
    uint32_t *za = (uint32_t *)d->gpu, *zb = za + ND2_GPU_BYTES/4;
    uint32_t *a = za + ND2_GPU_WORDS, *b = zb + ND2_GPU_WORDS;
    assert(a[i] == q.background && b[i] == q.background && za[i] == 0xffffffa6 && za[i] == zb[i]);
    q.background = 0xffffffff;
    q.clear_stencil = 0x5c;
    q.clear = rs8_glide_clear(5, 5, 0xf0);
    assert(issue8(d, &q, clear) == ND2_OK);
    assert(a[i] == 0x57ff51ff && b[i] == a[i] && za[i] == 0xffffff56 && zb[i] == za[i]);
    XpdmSamples m = {.target={XPDM_VERSION_SS2A8, sizeof(XpdmTarget), 0, XPDM_XRGB,
                     XPDM_HEAP, 2560, XPDM_HEAP+0x200000, 2560, 640, 480}};
    uint32_t *front = d->pixels, *color = front + m.target.base/4, *z = front + m.target.depth/4;
    for (unsigned j=0; j<10; ++j) {
        XpdmSamples bad=m;
        switch (j) {
        case 0: bad.target.base=0; break;
        case 1: bad.target.version|=XPDM_SS2_FRONT; break;
        case 2: bad.target.version=XPDM_VERSION_SS2A1; break;
        case 3: bad.target.depth=bad.target.base+8; break;
        case 4: bad.target.depth=XPDM_BYTES-2560*480+4; break;
        case 5: bad.target.z_pitch=1280; break;
        case 6: bad.target.height--; break;
        case 7: bad.target.format=XPDM_565; break;
        case 8: bad.target.pitch=1280; break;
        default: bad.target.version=XPDM_VERSION_SS2; break;
        }
        assert(samples_request(d, XPDM_STORE, bad)==ND2_INVALID);
        assert(samples_request(d, XPDM_BIND, bad)==ND2_INVALID);
    }
    front[641]=0x31415926;
    for (unsigned j=0; j<4; ++j) {
        a[i+j]=0xffff0000;
        b[i+j]=0x000000ff;
        za[i+j]=0x123456a5;
        zb[i+j]=0x65432118;
    }
    assert(samples_request(d, XPDM_STORE, m)==ND2_OK && front[641]==0x31415926);
    assert(color[641]==0x80800080 && z[641]==0x123456a5);
    color[642]=0xef534275;
    z[642]=0x778899a5;
    z[643]=0x12345631;
    z[644]=0x55443322;
    m.target.version|=XPDM_SS2_COLOR|XPDM_SS2_AUX;
    assert(issue8(d,&q,clear)==ND2_OK);
    assert(samples_request(d, XPDM_BIND, m)==ND2_OK);
    assert(a[i]==0xffff0000 && b[i]==0xff && za[i]==0x123456a5 && zb[i]==0x65432118);
    assert(a[i+1]==0xef534275 && b[i+1]==a[i+1] && za[i+1]==z[642] && zb[i+1]==0x77889918);
    assert(za[i+2]==z[643] && zb[i+2]==0x65432131 && za[i+3]==z[644] && zb[i+3]==za[i+3]);
    m.target.base=m.target.depth=m.target.z_pitch=0;
    m.target.version=XPDM_VERSION_SS2A8|XPDM_SS2_FRONT|XPDM_SS2_AUX;
    assert(samples_request(d, XPDM_BIND, m)==ND2_INVALID);
    m.target.version=XPDM_VERSION_SS2A8|XPDM_SS2_FRONT;
    assert(samples_request(d, XPDM_BIND, m)==ND2_OK && a[i]==0x31415926 && b[i]==a[i]);
    a[i]=0x12345678;
    b[i]=0x99887766;
    assert(samples_request(d, XPDM_STORE, m)==ND2_OK && front[641]==0x565e676f && color[641]==0x80800080);
    for (unsigned x=0; x<256; ++x) for (unsigned y=0; y<256; ++y) {
        uint32_t u = x<<24 | (255-x)<<16 | ((x+57)&255)<<8 | x;
        uint32_t v = y<<24 | y<<16 | ((y+201)&255)<<8 | (255-y);
        unsigned want = 0;
        for (unsigned k=0; k<32; k+=8) want |= ((((u>>k)&255)+((v>>k)&255)+1)/2)<<k;
        assert(rs8_pair32(u,v)==want);
    }
    puts("Glide ARGB8888: two samples, depth/stencil masks, alpha, Z32 edits and front page OK");
}

// The lockable page is the average of two shaded samples.
// Its separate D16 surface reads back the first sample.
static void check_glide_pair(ND2 *d, RS8Packet q, bool five)
{
    Machine *vm = d->context;
    unsigned draw = RS8_DRAW | RS8_AA2 | (3u << RS8_AA_SHIFT);
    d->state.active = ND2_RGB565;
    q.version = RS8_VERSION;
    q.cards = 1 | RS8_GLIDE_SS2;
    q.width = q.right = 640;
    q.height = q.bottom = 480;
    q.clear = 3;
    q.background = 0;
    uint32_t *old_output=d->output;
    unsigned layout = five ? XPDM_VERSION_SS2A1 : XPDM_VERSION_SS2;
    d->output = NULL;
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2A1));
    d->output = d->pixels;
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2A1));
    d->argb1555 = five;
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2));
    unsigned capacity = d->gpu_capacity;
    d->gpu_capacity = 4;
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS2));
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA2) == ND2_INVALID);
    d->gpu_capacity = capacity;
    assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA9) == ND2_INVALID);
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA2) == ND2_OK && d->gpu_samples == 2);
    struct { float x,y,z,w; DWORD color; } v[3] = {
        {0,0,.25f,1,0xff000000}, {2,0,.75f,1,0xffffffff}, {0,8,.25f,1,0xff000000}
    };
    q.vertices = 0x5201; // Same packet word as the preceding stencil clear.
    memcpy(vm->pages[1]+0x201,v,sizeof v);
    assert(issue8(d, &q, draw | RS8_CLIP_TL) == ND2_INVALID);
    assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_INVALID);
    q.style.dither = five ? 0 : RS8_GLIDE_1555 | (4 << 2);
    assert(issue8(d, &q, draw) == ND2_INVALID);
    q.style.dither = five ? RS8_GLIDE_1555 | (4 << 2) : 0;
    assert(issue8(d, &q, draw | RS8_AA_CENTER) == ND2_INVALID);
    assert(issue8(d, &q, draw ^ (1u << RS8_AA_SHIFT)) == ND2_INVALID);
    assert(issue8(d, &q, draw) == ND2_OK);
    unsigned i = ND2_GPU_PITCH+1;
    uint16_t *a = d->gpu, *b = a + ND2_GPU_BYTES/2;
    uint16_t *za = a+ND2_GPU_WORDS, *zb = b+ND2_GPU_WORDS;
    assert(a[i] != b[i] && za[i] > zb[i]);
    assert(a[0] && !b[0]);
    uint16_t first=a[i], second=b[i], high=za[i], low=zb[i];
    XpdmSamples m = {.target={layout, sizeof(XpdmTarget), 0, XPDM_565,
                     XPDM_HEAP, 1280, XPDM_HEAP+0x100000, 1280, 640, 480}};
    uint16_t *front = (uint16_t *)d->pixels;
    uint16_t *color = front + m.target.base/2, *z = front + m.target.depth/2;
    front[0]=0x3141;
    for (unsigned j=0; j<8; ++j) {
        XpdmSamples bad=m;
        switch (j) {
        case 0: bad.target.base=0; break;
        case 1: bad.target.version|=XPDM_SS2_FRONT; break;
        case 2: bad.target.version|=XPDM_SS2_COLOR; break;
        case 3: bad.target.depth=bad.target.base+4; break;
        case 4: bad.target.base=XPDM_BYTES-1280*480+4; break;
        case 5: bad.target.z_pitch=1276; break;
        case 6: bad.target.height--; break;
        default: bad.target.format=XPDM_XRGB; break;
        }
        assert(samples_request(d, XPDM_STORE, bad)==ND2_INVALID);
    }
    assert(samples_request(d, XPDM_STORE, m)==ND2_OK && front[0]==0x3141);
    assert(color[641]==rs8_pair16(first, second, five) && z[641]==high);
    {
        XpdmSamples bad=m;
        bad.target.version |= XPDM_SS2_AUX;
        bad.target.depth = bad.target.z_pitch = 0;
        assert(samples_request(d, XPDM_BIND, bad)==ND2_INVALID);
        bad.target.version = five ? XPDM_VERSION_SS2 : XPDM_VERSION_SS2A1;
        assert(samples_request(d, XPDM_BIND, bad)==ND2_INVALID);
    }
    color[640]=0x1234;
    z[640]=0x9876;
    m.target.version|=XPDM_SS2_COLOR|XPDM_SS2_AUX;
    assert(issue8(d,&q,RS8_CLEAR | RS8_AA2)==ND2_OK);
    assert(samples_request(d, XPDM_BIND, m)==ND2_OK);
    assert(a[i]==first && b[i]==second && za[i]==high && zb[i]==low);
    assert(a[i-1]==0x1234 && b[i-1]==0x1234 && za[i-1]==0x9876 && zb[i-1]==0x9876);
    m.target.version=layout|XPDM_SS2_FRONT|XPDM_SS2_AUX;
    m.target.base=0;
    front[641]=0x9020;
    assert(samples_request(d, XPDM_BIND, m)==ND2_OK);
    assert(a[i]==0x9020 && b[i]==0x9020 && za[i]==high && zb[i]==low);
    m.target.version=layout|XPDM_SS2_FRONT;
    a[i]=five ? 0xfc1f : 0xf81f;
    b[i]=five ? 0x03e0 : 0x07e0;
    assert(samples_request(d, XPDM_STORE, m)==ND2_OK && front[641]==(five ? 0xc210 : 0x8410));
    assert(color[641]==rs8_pair16(first, second, five));
    for (unsigned r=0; r<64; ++r) for (unsigned s=0; s<64; ++s) {
        unsigned u = (r&31)*0x800+r*32+((r+7)&31);
        unsigned v = (s&31)*0x800+s*32+((s+9)&31);
        unsigned want = (((r&31)+(s&31)+1)/2)*0x800+((r+s+1)/2)*32+(((r+7)&31)+((s+9)&31)+1)/2;
        assert(rs8_pair16(u,v,false)==want);
        u = ((r&32)<<10) | ((r&31)<<10) | (((r+7)&31)<<5) | ((r+18)&31);
        v = ((s&32)<<10) | ((s&31)<<10) | (((s+9)&31)<<5) | ((s+11)&31);
        want = ((r|s)&32)<<10 | (((r&31)+(s&31)+1)/2)<<10 |
               ((((r+7)&31)+((s+9)&31)+1)/2)<<5 | (((r+18)&31)+((s+11)&31)+1)/2;
        assert(rs8_pair16(u,v,true)==want);
    }
    d->argb1555 = false;
    d->output = old_output;
    printf("Glide %s: two independent colours, D16, front page and partial updates OK\n",
           five ? "ARGB1555" : "RGB565");
}

static unsigned glide_resolves;

static void glide_event(ND2 *d, unsigned kind, uint32_t base)
{
    assert(kind == ND2_DISPLAY_RENDER && base == XPDM_HEAP && d->scan_base != base);
    ++glide_resolves;
}

static void check_glide_h5(ND2 *d, RS8Packet q, unsigned layout)
{
    bool eight = layout == XPDM_VERSION_SS8 || layout == XPDM_VERSION_SS8A1 || layout == XPDM_VERSION_SS8A8;
    bool wide = layout == XPDM_VERSION_SS4A8 || layout == XPDM_VERSION_SS8A8;
    bool five = layout == XPDM_VERSION_SS4A1 || layout == XPDM_VERSION_SS8A1;
    unsigned n = eight ? 8 : 4;
    uint32_t *old_output = d->output;
    d->output = d->pixels;
    d->argb1555 = five;
    d->state.active = wide ? ND2_XRGB : ND2_RGB565;
    q.version = wide ? RS8_VERSION_XRGB : RS8_VERSION;
    q.cards = 1 | RS8_GLIDE_SS | (eight ? RS8_GLIDE_EIGHT : 0);
    q.width = q.right = 640;
    q.height = q.bottom = 480;
    q.clear = wide ? 7 : 3;
    q.background = 0;
    unsigned clear = RS8_CLEAR | RS8_AA4 | RS8_AA_MASK | (wide ? RS8_ARGB | RS8_D24S8 : 0);
    d->gpu_samples = 0;
    if (eight) {
        q.cards ^= RS8_GLIDE_SS;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.cards |= RS8_GLIDE_SS;
        assert(issue8(d, &q, clear ^ RS8_H5_AA8) == ND2_INVALID);
        assert(issue8(d, &q, clear | RS8_AA9) == ND2_INVALID);
    }
    assert(issue8(d, &q, clear ^ (1u << RS8_AA_SHIFT)) == ND2_INVALID);
    assert(issue8(d, &q, clear | RS8_AA2) == ND2_INVALID);
    assert(issue8(d, &q, clear | RS8_AA_CENTER) == ND2_INVALID);
    assert(issue8(d, &q, clear) == ND2_OK && d->gpu_samples == n);
    unsigned pitch = wide ? 2560 : 1280;
    XpdmSamples m = {.target={layout, sizeof(XpdmTarget), 0, wide ? XPDM_XRGB : XPDM_565,
                     XPDM_HEAP, pitch, XPDM_BYTES - pitch*480, pitch, 640, 480}};
    XpdmSamples bad = m;
    bad.target.depth += 4;
    assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
    bad = m;
    bad.target.version = wide ? XPDM_VERSION_SS2A8 : five ? XPDM_VERSION_SS2A1 : XPDM_VERSION_SS2;
    assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
    if (!wide && !five) {
        assert(eight ? !d->banks8 : !d->banks4); // invalid descriptors cannot allocate the extra banks
        Machine *vm = d->context;
        struct { float x,y,z,w; DWORD color; } v[3] = {
            {0,0,.25f,1,0xff000000}, {2,0,.75f,1,0xffffffff}, {0,8,.25f,1,0xff000000}
        };
        q.vertices = 0x5201;
        memcpy(vm->pages[1]+0x201, v, sizeof v);
        unsigned draw = RS8_DRAW | RS8_AA4;
        assert(sample_draw8(d, q, draw | RS8_AA_CENTER, 7) == ND2_INVALID);
        for (unsigned mask = 0; mask < 16; ++mask) {
            assert(issue8(d, &q, clear) == ND2_OK);
            assert(sample_draw8(d, q, draw, mask) == ND2_OK);
            for (unsigned i = 0; i < n; ++i) {
                uint16_t *base = d->gpu + i*(ND2_GPU_BYTES/2);
                unsigned at = ND2_GPU_PITCH + 1;
                assert(!!base[at] == !!(mask & (1u << (i%4))));
                assert((base[ND2_GPU_WORDS+at] != 65535) == !!(mask & (1u << (i%4))));
            }
        }
        const int dx[8] = {1, -3, 3, -1}, dy[8] = {3, 1, -1, -3};
        const int sx[8] = {1, 2, -3, -1, 3, -2, -1, 1}, sy[8] = {3, 1, 1, 2, -1, -1, -3, -2};
        for (unsigned i = 0; i < n; ++i) {
            uint16_t *base = d->gpu + i*(ND2_GPU_BYTES/2);
            unsigned at = ND2_GPU_PITCH + 1;
            int x = eight ? sx[i] : dx[i], y = eight ? sy[i] : dy[i];
            assert(base[ND2_GPU_WORDS+at] == rs8_z(.5f + x/32.f));
            assert(!!base[0] == (x > 0 && y > 0));
        }
    }
    // Clear masks use the same sample numbers, including a no-op mask.
    for (unsigned mask = 0; mask < 16; ++mask) {
        q.background = q.clear_stencil = 0;
        q.clear_z = 0x3f800000;
        assert(issue8(d, &q, clear) == ND2_OK);
        q.background = ~0u;
        q.clear_stencil = 0xff;
        q.clear_z = 0;
        assert(sample_draw8(d, q, clear & ~RS8_AA_MASK, mask) == ND2_OK);
        for (unsigned i = 0; i < n; ++i) {
            uint16_t *base = d->gpu + i*(ND2_GPU_BYTES/2);
            bool written = (mask & (1u << (i%4))) != 0;
            if (wide) {
                assert(((uint32_t *)base)[ND2_GPU_WORDS] == (written ? ~0u : 0));
                assert(((uint32_t *)base)[0] == (written ? 0xff : 0xffffff00u));
            } else {
                assert(base[0] == (written ? 0xffff : 0));
                assert(base[ND2_GPU_WORDS] == (written ? 0 : 0xffff));
            }
        }
    }
    // A single covered sample distinguishes a single final rounding
    // from averaging already rounded groups.
    unsigned at = ND2_GPU_PITCH + 1;
    for (unsigned i = 0; i < n; ++i) {
        uint16_t *base = d->gpu + i*(ND2_GPU_BYTES/2);
        for (unsigned j = 0; j < 4; ++j) {
            if (wide) {
                ((uint32_t *)base)[ND2_GPU_WORDS+at+j] = i ? 0 : 0xff7f03fdu;
                ((uint32_t *)base)[at+j] = 0x12345611 + 0x11111111*i;
            } else {
                base[at+j] = i ? 0 : 0xffff;
                base[ND2_GPU_WORDS+at+j] = (uint16_t)(101 + i);
            }
        }
    }
    assert(!d->display_event);
    d->display_event = glide_event;
    glide_resolves = 0;
    XpdmSamples front = m;
    front.target.version |= XPDM_SS2_FRONT;
    front.target.base = d->scan_base;
    assert(samples_request(d, XPDM_STORE, front) == ND2_OK && !glide_resolves);
    assert(samples_request(d, XPDM_STORE, m) == ND2_OK && d->banks4 && (!eight || d->banks8));
    assert(glide_resolves == 1);
    uint8_t *ram = (uint8_t *)d->pixels;
    if (wide) {
        uint32_t *color = (uint32_t *)(ram+m.target.base), *z = (uint32_t *)(ram+m.target.depth);
        assert(color[641] == (eight ? 0x20100020 : 0x4020013f) && z[641] == 0x12345611);
        color[642] = 0xcdef8723;
        z[642] = 0x54535211;
        z[643] = 0x123456ab;
        z[644] = 0x66554431;
    } else {
        uint16_t *color = (uint16_t *)(ram+m.target.base), *z = (uint16_t *)(ram+m.target.depth);
        assert(color[641] == (eight ? (five ? 0x1084 : 0x2104) : (five ? 0x2108 : 0x4208)) && z[641] == 101);
        color[642] = 0x1f;
        z[643] = 204;
    }
    m.target.version |= XPDM_SS2_COLOR | XPDM_SS2_AUX;
    assert(issue8(d, &q, clear) == ND2_OK);
    assert(samples_request(d, XPDM_BIND, m) == ND2_OK && d->gpu_samples == n);
    assert(glide_resolves == 1);
    d->display_event = NULL;
    for (unsigned i = 0; i < n; ++i) {
        uint16_t *base = d->gpu + i*(ND2_GPU_BYTES/2);
        if (wide) {
            uint32_t *z = (uint32_t *)base + at, *color = z + ND2_GPU_WORDS;
            assert(color[0] == (i ? 0 : 0xff7f03fdu) && color[1] == 0xcdef8723);
            assert(z[0] == 0x12345611 + 0x11111111*i && z[1] == 0x54535211 + 0x11*i);
            assert(z[2] == 0x123456ab + 0x11111100*i && z[3] == 0x66554431);
        } else {
            assert(base[at] == (i ? 0 : 0xffff) && base[at+1] == 0x1f);
            assert(base[ND2_GPU_WORDS+at] == 101+i && base[ND2_GPU_WORDS+at+2] == 204);
        }
    }
    // Exercise every channel sum, including alpha and half-way ties.
    for (unsigned sum = 0; sum <= n * (wide ? 255u : five ? 31u : 63u); ++sum) {
        unsigned taps[8] = {0}, expected = 0;
        for (unsigned ch = 0, shift = 0; shift < (wide ? 32u : 16u); ++ch) {
            unsigned bits = wide ? 8 : five && ch == 3 ? 1 : !five && ch == 1 ? 6 : 5;
            unsigned v = (sum + 19*ch) % (n*((1u << bits)-1)+1);
            expected |= ((v+n/2)/n) << shift;
            for (unsigned i = 0; i < n; ++i) taps[i] |= ((v+i)/n) << shift;
            shift += bits;
        }
        if (eight) {
            void *saved[8];
            uint16_t narrow[8];
            for (unsigned i = 0; i < 8; ++i) {
                narrow[i] = (uint16_t)taps[i];
                saved[i] = wide ? (void *)&taps[i] : (void *)&narrow[i];
            }
            assert(rs8_eight_color(saved, 0, wide, five) == expected);
        } else {
            unsigned got = wide ? rs8_quad32(taps[0], taps[1], taps[2], taps[3]) :
                                  rs8_quad16(taps[0], taps[1], taps[2], taps[3], five);
            assert(got == expected);
        }
    }
    d->argb1555 = false;
    d->output = old_output;
}

static void check_samples8(ND2 *d)
{
    Machine *vm = d->context;
    uint16_t *old = d->gpu;
    d->gpu = calloc(9, ND2_GPU_BYTES);
    assert(d->gpu);
    d->state.mode = 0;
    d->state.active = ND2_XRGB;
    d->scan_base = 0;
    RS8Packet q = {.size=sizeof q, .cards=1, .version=RS8_VERSION_XRGB, .width=8, .height=8, .right=8, .bottom=8,
                   .clear=3, .clear_z=0x3f800000, .vertices=0x5201, .fvf=0x44, .stride=20,
                   .count=1, .bytes=60, .primitive=RS8_SINGLE, .style={.shade=2, .cull=1, .z=1,
                   .compare_z=2, .write_z=1}};
    struct { float x,y,z,w; DWORD color; } v[3] = {
        {-.5f,-.5f,.25f,1,~0u}, {8.5f,-.5f,.25f,1,~0u}, {-.5f,8.5f,.25f,1,~0u}
    };
    memcpy(vm->pages[1] + 0x201, v, sizeof v);
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA2) == ND2_INVALID);
    unsigned features8 = nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES8, 4);
    assert(nd2_features8(features8, ND2_D32 | ND2_D32_SHADOW));
    assert(!nd2_features8(features8, ND2_D24FS8_MS));
    unsigned features9 = nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES9, 4);
    assert(nd2_features9(features9, ND2_GLIDE_EYE_FOG));
    assert(!nd2_features9(features9, ND2_OFFSCREEN_565_MS));
    d->gpu_capacity = 4;
    assert(nd2_features8(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES8, 4), ND2_D24FS8_MS));
    assert(nd2_features9(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES9, 4),
                         ND2_GLIDE_EYE_FOG | ND2_OFFSCREEN_565_MS));
    assert(!nd2_features9(features8, ND2_OFFSCREEN_565_MS));
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA9) == ND2_INVALID);
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_MULTISAMPLE9));
    d->gpu_capacity = 9;
    assert(issue8(d, &q, RS8_CLEAR | RS8_AA9) == ND2_INVALID);
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_MULTISAMPLE9));
    d->banks9 = calloc(1, sizeof *d->banks9);
    assert(d->banks9);
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_MULTISAMPLE9));
    unsigned invalid[] = {RS8_AA9 | RS8_AA4, RS8_AA9 | RS8_AA2, RS8_AA9 | RS8_AA_MASK,
                          RS8_AA9 | RS8_AA_CENTER, RS8_AA9 | RS8_MRT, RS8_AA_CENTER, RS8_AA_MASK, RS8_AA2 | RS8_AA4, RS8_AA2 | RS8_AA_MASK,
                          RS8_AA4 | RS8_AA_CENTER, RS8_AA2 | RS8_MRT};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        assert(issue8(d, &q, RS8_CLEAR | invalid[i]) == ND2_INVALID);
    const unsigned counts[] = {2, 4, 9}, flags[] = {RS8_AA2, RS8_AA4, RS8_AA9};
    for (unsigned j = 0; j < 9; ++j)
        assert(sample_draw8(d, q, RS8_CLEAR | RS8_AA9, 1u << j) == ND2_INVALID);
    for (unsigned pattern = 0; pattern < 3; ++pattern) {
        unsigned n = counts[pattern], aa = flags[pattern], planes = n == 9 ? 3 : n;
        unsigned all = (1u << n) - 1;
        unsigned draw = RS8_DRAW | aa | RS8_COUNT_SAMPLES;
        XpdmSamples m = {{XPDM_VERSION_AA, sizeof m, 0, XPDM_XRGB, XPDM_HEAP, 40,
                          XPDM_HEAP+4096, 20, 8, 8}, n, XPDM_HEAP+1024, 9, 0};
        uint8_t *ram = (uint8_t *)d->pixels;
        memset(ram + XPDM_HEAP, 0x25, 8192);
        q.left = 1;
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_INVALID);
        q.left = 0;
        q.clear = 2;
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_INVALID);
        q.clear = 3;
        d->state.active = 0;
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_INVALID);
        d->state.active = ND2_XRGB;
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_OK && d->gpu_samples == n);
        assert(issue8(d, &q, RS8_DRAW) == ND2_INVALID);
        assert(issue8(d, &q, draw) == ND2_OK && d->state.address == 0);
        assert(sample_draw8(d, q, draw, all) == ND2_OK && d->state.address == 36*n + 7*(n == 9 ? 3 : n/2));
        assert(sample_draw8(d, q, draw, all) == ND2_OK && !d->state.address);
        for (unsigned j = 0; j < 12; ++j) {
            XpdmSamples b = m;
            switch (j) {
            case 0: b.samples = 3; break;
            case 1: b.color = m.target.base; break;
            case 2: b.color = m.target.depth - m.target.pitch * 8 * planes + 4; break;
            case 3: b.color = XPDM_BYTES - m.target.pitch * 8 * planes + 4; break;
            case 4: b.target.depth = XPDM_BYTES - m.target.z_pitch * m.z_rows * planes + 4; break;
            case 5: b.z_rows = 7; break;
            case 6: b.z_rows = UINT32_MAX; break;
            case 7: b.target.size--; break;
            case 8: b.target.pitch -= 12; break;
            case 9: b.target.z_pitch += 1; break;
            case 10: b.present = 2; break;
            default: b.color = 0; break;
            }
            assert(samples_request(d, XPDM_STORE, b) == ND2_INVALID);
            assert(samples_request(d, XPDM_BIND, b) == ND2_INVALID);
            assert(ram[m.target.base] == 0x25 && ram[m.color] == 0x25 && ram[m.target.depth] == 0x25);
        }
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) {
            uint32_t *line = (uint32_t *)(ram + m.target.base + 40*y);
            for (unsigned x = 0; x < 8; ++x)
                assert(line[x] == (x+y < 8 ? 0xffffffu : x+y == 8 ? (n == 9 ? 0x555555u : 0x808080u) : 0));
            assert(line[8] == 0x25252525 && line[9] == 0x25252525);
        }
        assert(ram[m.target.depth+16] == 0x25 && ram[m.target.depth+160] == 0x25);
        assert(issue8(d, &q, RS8_CLEAR) == ND2_OK && !d->gpu_samples);
        assert(samples_request(d, XPDM_BIND, m) == ND2_OK);
        assert(sample_draw8(d, q, draw, all) == ND2_OK && !d->state.address);
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_OK);
        assert(sample_draw8(d, q, draw | RS8_AA_CENTER, 1u << (n-1)) == ND2_OK &&
               d->state.address == 36);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        assert(d->pixels[m.target.base / 4] == (n == 2 ? 0x808080u : n == 4 ? 0x404040u : 0x1c1c1cu));
        assert(!d->pixels[m.target.base / 4 + 4*10 + 4]);
        if (n == 9) {
            // The hypotenuse crosses the centre. Only taps strictly
            // above it are inside. Tap eight exercises the ninth bit.
            assert(sample_draw8(d, q, draw, 512) == ND2_INVALID);
            assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_OK);
            for (unsigned i = 0; i < n; ++i) {
                assert(sample_draw8(d, q, draw, 1u << i) == ND2_OK);
                assert(d->state.address == (i % 3 + i / 3 < 2 ? 43 : 36));
                assert(sample_draw8(d, q, draw, 1u << i) == ND2_OK && !d->state.address);
            }
            assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
            for (unsigned i = 0; i < n; ++i) {
                uint32_t *mem = i < 3 ? d->pixels : (uint32_t *)d->banks9->data[i/3 - 1];
                assert(mem[(m.color + 320*(i%3))/4 + 44] == (i % 3 + i / 3 < 2 ? 0xffffffu : 0));
            }
            // Both the top and the left edge are inclusive. Moving the corner
            // between the two outer taps admits first nine samples, then one.
            for (unsigned side = 0; side < 2; ++side) {
                float edge = 2.f + (side ? 5.f : -5.f) / 16.f;
                v[0].x = v[2].x = v[0].y = v[1].y = edge;
                memcpy(vm->pages[1] + 0x201, v, sizeof v);
                assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_OK);
                assert(sample_draw8(d, q, draw, all) == ND2_OK);
                assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
                assert(d->pixels[m.target.base / 4 + 22] == (side ? 0x1c1c1cu : 0xffffffu));
            }
            v[0].x = v[2].x = v[0].y = v[1].y = -.5f;
            memcpy(vm->pages[1] + 0x201, v, sizeof v);
        }
    }
    for (unsigned mode = 0; mode < 3; ++mode) for (unsigned pattern = 0; pattern < 3; ++pattern) {
        unsigned n = counts[pattern];
        bool mixed = mode == 1, wide = mode == 2;
        d->state.active = mode ? ND2_XRGB : ND2_RGB565;
        XpdmSamples m = {{XPDM_VERSION_AA_D24S8, sizeof m, 0, mixed ? RS8_565 : wide ? XPDM_XRGB : XPDM_565,
                          XPDM_HEAP, 40, XPDM_HEAP+4096, 36, 8, 8}, n, XPDM_HEAP+1024, 10, 0};
        q.version = mixed ? RS8_VERSION_AA565 : wide ? RS8_VERSION_XRGB : RS8_VERSION;
        q.clear = 7;
        q.clear_stencil = 73;
        q.background = 0xff39ae76;
        unsigned clear = RS8_CLEAR | RS8_D24S8 | flags[pattern];
        RS8Packet fp = q;
        fp.cards |= RS8_FLOAT_DEPTH;
        fp.clear = 3;
        assert(issue8(d, &fp, clear) == ND2_INVALID);
        fp.cards = 1 | RS8_D24FS8;
        fp.clear = 7;
        fp.clear_z = 0x3f800000;
        assert(issue8(d, &fp, clear) == ND2_OK && d->gpu_aa565 == mixed);
        if (mixed) {
            XpdmSamples bad = m;
            bad.present = 1;
            assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
            bad = m;
            bad.target.format = XPDM_XRGB;
            assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
            bad = m;
            bad.target.pitch = 12;
            assert(samples_request(d, XPDM_BIND, bad) == ND2_INVALID);
            assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
            // The second half of the displayed XRGB page would appear
            // hidden if scanout were incorrectly counted as two bytes.
            d->scan_base = XPDM_HEAP;
            bad = m;
            bad.target.base = XPDM_HEAP + 640*480*3;
            bad.color = bad.target.base + 1024;
            bad.target.depth = bad.target.base + 4096;
            assert(samples_request(d, XPDM_BIND, bad) == ND2_INVALID);
            assert(samples_request(d, XPDM_STORE, bad) == ND2_INVALID);
            d->scan_base = 0;
            RS8Packet other = q;
            other.version = RS8_VERSION_XRGB;
            other.left = 1;
            assert(issue8(d, &other, clear) == ND2_INVALID);
            assert(issue8(d, &other, RS8_DRAW | flags[pattern]) == ND2_INVALID);
            assert(issue8(d, &q, RS8_CLEAR | RS8_D24S8) == ND2_INVALID);
            d->state.active = ND2_RGB565;
            assert(samples_request(d, XPDM_BIND, m) == ND2_INVALID);
            assert(issue8(d, &q, clear) == ND2_INVALID);
            d->state.active = ND2_XRGB;
        }
        RS8OutputDS9 ds = {.output={.channels=31}, .depth={1,8,1,1,3,0xc7,255,255}};
        memcpy(vm->pages[1], &ds, sizeof ds);
        fp.output = 0x5000;
        fp.vertices = 0x5201; // Replaces clear_stencil in the draw packet.
        unsigned draw = RS8_DRAW | RS8_D24S8 | RS8_OUTPUT9 | flags[pattern];
        assert(sample_draw8(d, fp, draw, 1u << (n-1)) == ND2_OK);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned k = 0; k < n; ++k) {
            uint32_t *mem = n < 9 || k < 3 ? d->pixels : (uint32_t *)d->banks9->data[k/3 - 1];
            unsigned j = n < 9 ? k : k % 3;
            unsigned i = (m.target.depth + j * 360) / 4;
            assert(mem[i] == (k == n-1 ? 0xd00000c7u : 0xf0000049u));
            assert(mem[i+7+7*9] == 0xf0000049u);
        }
        assert(issue8(d, &q, clear) == ND2_OK);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned k = 0; k < n; ++k) {
            uint32_t *mem = n < 9 || k < 3 ? d->pixels : (uint32_t *)d->banks9->data[k/3 - 1];
            unsigned j = n < 9 ? k : k % 3;
            unsigned i = (m.target.depth + j * 360) / 4;
            assert(mem[i] == 0xffffff49u);
            mem[i] = k*317 + 1;
            unsigned at = (m.color + j * 320) / 4;
            mem[at] = k ? 0 : ~0u;
        }
        if (mixed) {
            RS8Packet other = q;
            other.version = RS8_VERSION_XRGB;
            assert(issue8(d, &other, clear) == ND2_OK && !d->gpu_aa565);
        }
        assert(samples_request(d, XPDM_BIND, m) == ND2_OK && d->gpu_aa565 == mixed);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned k = 0; k < n; ++k) {
            uint32_t *mem = n < 9 || k < 3 ? d->pixels : (uint32_t *)d->banks9->data[k/3 - 1];
            unsigned j = n < 9 ? k : k % 3;
            assert(mem[(m.target.depth + j * 360) / 4] == k*317 + 1);
        }
        assert(d->pixels[m.target.base / 4] == (wide ?
               (n == 2 ? 0x80808080 : n == 4 ? 0x40404040 : 0x1c1c1c1c) :
               (n == 2 ? 0x84108410 : n == 4 ? 0x42084208 : 0x18e318e3)));
    }
    check_glide_pair(d,q,false);
    check_glide_pair(d,q,true);
    check_glide_pair32(d,q);
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_GLIDE_SS4 | ND2_GLIDE_SS8));
    check_glide_h5(d, q, XPDM_VERSION_SS4);
    check_glide_h5(d, q, XPDM_VERSION_SS4A1);
    check_glide_h5(d, q, XPDM_VERSION_SS4A8);
    puts("Glide 4x: rotated grid, all three colour formats, D16, D24S8 and partial edits OK");
    check_glide_h5(d, q, XPDM_VERSION_SS8);
    check_glide_h5(d, q, XPDM_VERSION_SS8A1);
    check_glide_h5(d, q, XPDM_VERSION_SS8A8);
    free(d->banks4);
    d->banks4 = NULL;
    free(d->banks8);
    d->banks8 = NULL;
    puts("Glide 8x: four-chip grid, paired masks, colour resolves and independent Z/S edits OK");
    check_resolve9(d->gpu, true);
    check_resolve9(d->gpu, false); // Reset also restores nearest rounding.
    free(d->banks9);
    d->banks9 = NULL;
    free(d->gpu);
    d->gpu = old;
    d->gpu_samples = d->gpu_capacity = 0;
    puts("RS-GPU: 2/4/9-sample coverage, masks, sample counts, D16/D24S8 round trips and resolve OK");
}
