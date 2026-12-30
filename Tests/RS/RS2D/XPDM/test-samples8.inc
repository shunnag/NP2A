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

static void check_samples8(ND2 *d)
{
    Machine *vm = d->context;
    uint16_t *old = d->gpu;
    d->gpu = calloc(4, ND2_GPU_BYTES);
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
    d->gpu_capacity = 4;
    unsigned invalid[] = {RS8_AA_CENTER, RS8_AA_MASK, RS8_AA2 | RS8_AA4, RS8_AA2 | RS8_AA_MASK,
                          RS8_AA4 | RS8_AA_CENTER, RS8_AA2 | RS8_MRT};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        assert(issue8(d, &q, RS8_CLEAR | invalid[i]) == ND2_INVALID);
    for (unsigned n = 2; n <= 4; n += 2) {
        unsigned aa = n == 2 ? RS8_AA2 : RS8_AA4;
        unsigned all = ((1u << n) - 1) << RS8_AA_SHIFT;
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
        assert(issue8(d, &q, draw | all) == ND2_OK && d->state.address == 36*n + 7*n/2);
        assert(issue8(d, &q, draw | all) == ND2_OK && !d->state.address);
        for (unsigned j = 0; j < 12; ++j) {
            XpdmSamples b = m;
            switch (j) {
            case 0: b.samples = 3; break;
            case 1: b.color = m.target.base; break;
            case 2: b.color = m.target.depth - m.target.pitch * 8 * n + 4; break;
            case 3: b.color = XPDM_BYTES - m.target.pitch * 8 * n + 4; break;
            case 4: b.target.depth = XPDM_BYTES - m.target.z_pitch * m.z_rows * n + 4; break;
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
                assert(line[x] == (x+y < 8 ? 0xffffffu : x+y == 8 ? 0x808080u : 0));
            assert(line[8] == 0x25252525 && line[9] == 0x25252525);
        }
        assert(ram[m.target.depth+16] == 0x25 && ram[m.target.depth+160] == 0x25);
        assert(issue8(d, &q, RS8_CLEAR) == ND2_OK && !d->gpu_samples);
        assert(samples_request(d, XPDM_BIND, m) == ND2_OK);
        assert(issue8(d, &q, draw | all) == ND2_OK && !d->state.address);
        assert(issue8(d, &q, RS8_CLEAR | aa) == ND2_OK);
        assert(issue8(d, &q, draw | RS8_AA_CENTER | (1u << RS8_AA_SHIFT)) == ND2_OK &&
               d->state.address == 36);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        assert(d->pixels[m.target.base / 4] == (n == 2 ? 0x808080u : 0x404040u));
        assert(!d->pixels[m.target.base / 4 + 4*10 + 4]);
    }
    for (unsigned wide = 0; wide < 2; ++wide) for (unsigned n = 2; n <= 4; n += 2) {
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        XpdmSamples m = {{XPDM_VERSION_AA_D24S8, sizeof m, 0, wide ? XPDM_XRGB : XPDM_565,
                          XPDM_HEAP, 40, XPDM_HEAP+4096, 36, 8, 8}, n, XPDM_HEAP+1024, 10, 0};
        q.version = wide ? RS8_VERSION_XRGB : RS8_VERSION;
        q.clear = 7;
        q.clear_stencil = 73;
        q.background = 0xff39ae76;
        unsigned clear = RS8_CLEAR | RS8_D24S8 | (n == 2 ? RS8_AA2 : RS8_AA4);
        assert(issue8(d, &q, clear) == ND2_OK);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned k = 0; k < n; ++k) {
            unsigned i = (m.target.depth + k * 360) / 4;
            assert(d->pixels[i] == 0xffffff49u);
            d->pixels[i] = k*317 + 1;
            unsigned at = (m.color + k * 320) / 4;
            d->pixels[at] = k ? 0 : ~0u;
        }
        assert(samples_request(d, XPDM_BIND, m) == ND2_OK);
        assert(samples_request(d, XPDM_STORE, m) == ND2_OK);
        for (unsigned k = 0; k < n; ++k)
            assert(d->pixels[(m.target.depth + k * 360) / 4] == k*317 + 1);
        assert(d->pixels[m.target.base / 4] == (wide ? n == 2 ? 0x80808080 : 0x40404040 :
                                                      n == 2 ? 0x84108410 : 0x42084208));
    }
    free(d->gpu);
    d->gpu = old;
    d->gpu_samples = d->gpu_capacity = 0;
    puts("RS-GPU: diagonal/rotated coverage, masks, sample counts, D16/D24S8 round trips and resolve OK");
}
