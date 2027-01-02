// Exercise the same driver code as D3DDP2OP_SETRENDERTARGET, including
// partial failures. No physical or virtual surface addresses leave NT.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD reject_exchange, stores, binds;
static DWORD last_store_version, last_bind_version;
static XpdmSamples sampled;

static BOOL exchange8(Frame *f, DWORD op, const XpdmTarget *t)
{
    if (f->display7 && (t->version == XPDM_VERSION_FRONT565 ||
        t->version == XPDM_VERSION_FRONT8888 || t->version == XPDM_VERSION_FRONT8888_D24S8)) {
        assert(f->front_key7 && t->base == f->front_base7 && !f->glide_front && !f->sampling.type);
        assert(t->size == sizeof *t && t->code == op);
    } else if (t->version == XPDM_VERSION_AA || t->version == XPDM_VERSION_AA_D24S8) {
        assert(t->size == sizeof sampled && t->code == op);
        memcpy(&sampled, t, sizeof sampled);
#ifdef RS_XPDM_GLIDE_8888
    } else if (f->glide_samples == 4 || f->glide_samples == 8) {
        unsigned version = f->glide_samples == 8 ?
            (f->glide_rgba ? XPDM_VERSION_SS8A8 : f->glide_1555 ? XPDM_VERSION_SS8A1 : XPDM_VERSION_SS8) :
            (f->glide_rgba ? XPDM_VERSION_SS4A8 : f->glide_1555 ? XPDM_VERSION_SS4A1 : XPDM_VERSION_SS4);
        assert((t->version & ~7u) == version && t->format == (f->target.rgb565 ? XPDM_565 : XPDM_XRGB));
        assert(t->size == sizeof *t && t->code == op);
    } else if ((t->version & ~7u) == XPDM_VERSION_SS2A8) {
        assert(f->glide_samples && !f->target.rgb565 && f->glide_rgba && t->format == XPDM_XRGB &&
               (!t->depth || t->z_pitch >= t->width * 4) && t->size == sizeof *t && t->code == op);
    } else if ((t->version & ~7u) == (f->glide_1555 ? XPDM_VERSION_SS2A1 : XPDM_VERSION_SS2)) {
        assert(f->glide_samples && f->target.rgb565 && t->format == XPDM_565 &&
               t->size == sizeof *t && t->code == op);
    } else if (t->version == XPDM_VERSION_FRONT8888_D24S8) {
        assert(f->glide_rgba && f->glide_front && t->base == f->glide_front_base &&
               t->depth && t->z_pitch >= t->width * 4 && t->size == sizeof *t && t->code == op);
#endif
    } else assert((t->version == XPDM_VERSION || (f->d24s8 && t->version == XPDM_VERSION_D24S8 &&
                   t->depth && t->z_pitch >= t->width * 4)) && t->size == sizeof *t && t->code == op);
    assert(targets_rows_valid(t->base, t->width, t->height, t->pitch, t->depth, t->z_pitch,
                              f->target.rgb565, target_rows9(f)));
    if (op == XPDM_STORE) {
        last_store_version = t->version;
        assert(f->target.base == t->base && f->target.depth == t->depth && f->dirty);
        ++stores;
    } else {
        assert(op == XPDM_BIND);
        last_bind_version = t->version;
        ++binds;
    }
    return op != reject_exchange;
}

#ifdef RS_XPDM_GLIDE_8888
static BYTE *aux_heap;
static BOOL allow_1555;
static BOOL activate_1555(void) { return allow_1555; }
static BYTE *glide_heap9(void) { return aux_heap; }

// ExtEscape supplies offsets. Reject stale registrations, aliases,
// active scenes and caller-supplied depth, including a correct guess.
static void test_lfb9(void)
{
    {
        static Frame pair;
        pair.glide_samples = 2;
        pair.target.rgb565 = pair.dirty = TRUE;
        pair.target.base = FB_SIZE;
        pair.target.depth = 2 * FB_SIZE;
        XpdmTarget t = {XPDM_VERSION, sizeof t, XPDM_STORE, XPDM_565,
                        FB_SIZE, 1280, 2*FB_SIZE, 1280, 640, 480};
        reject_exchange = XPDM_STORE;
        assert(!exchange_target8(&pair, &t, pair.sampling, TRUE));
        reject_exchange = 0;
        t.code = XPDM_BIND;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE) && last_bind_version == XPDM_VERSION_SS2);
        t.code = XPDM_STORE;
        assert(exchange_target8(&pair, &t, pair.sampling, TRUE) && last_store_version == XPDM_VERSION_SS2);
        t.code = XPDM_BIND;
        t.version = XPDM_VERSION_FRONT565;
        t.base = 0;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS2 | XPDM_SS2_FRONT | XPDM_SS2_AUX));
        t.base = FB_SIZE;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS2 | XPDM_SS2_FRONT | XPDM_SS2_COLOR | XPDM_SS2_AUX));
        pair.glide_1555 = TRUE;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS2A1 | XPDM_SS2_FRONT | XPDM_SS2_COLOR | XPDM_SS2_AUX));
        pair.glide_1555 = FALSE;
        t.version = XPDM_VERSION_D24S8;
        assert(!exchange_target8(&pair, &t, pair.sampling, FALSE));
        pair.glide_rgba = TRUE;
        pair.target.rgb565 = FALSE;
        assert(!exchange_target8(&pair, &t, pair.sampling, FALSE));
        t.format = XPDM_XRGB;
        t.pitch = t.z_pitch = 2560;
        t.version = XPDM_VERSION;
        assert(!exchange_target8(&pair, &t, pair.sampling, FALSE));
        t.version = XPDM_VERSION_FRONT8888_D24S8;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS2A8 | XPDM_SS2_FRONT | XPDM_SS2_COLOR | XPDM_SS2_AUX));
        t.depth = t.z_pitch = 0;
        assert(!exchange_target8(&pair, &t, pair.sampling, FALSE));
        t.version = XPDM_VERSION_FRONT8888;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS2A8 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 4;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS4A8 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 8;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS8A8 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 4;
        pair.glide_rgba = FALSE;
        pair.target.rgb565 = TRUE;
        t.format = XPDM_565;
        t.pitch = 1280;
        t.version = XPDM_VERSION_FRONT565;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS4 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 8;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS8 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 4;
        pair.glide_1555 = TRUE;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS4A1 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 8;
        assert(exchange_target8(&pair, &t, pair.sampling, FALSE));
        assert(last_bind_version == (XPDM_VERSION_SS8A1 | XPDM_SS2_FRONT | XPDM_SS2_COLOR));
        pair.glide_samples = 4;
        stores = binds = last_store_version = last_bind_version = 0;
    }
    static Frame f;
    enum { back = 0x80013, z = 0x80134, key = 0x70707, depth = 2*FB_SIZE, source = 3*FB_SIZE };
    f.glide_chain32 = f.glide_rgba = f.glide_z24 = f.glide_prefog = f.d24s8 = TRUE;
    f.handle = back;
    f.zHandle = z;
    f.target.base = FB_SIZE;
    f.target.pitch = 2560;
    f.target.draw.width = 640;
    f.target.draw.height = 480;
    f.target.depth = depth;
    f.target.zPitch = 2592;
    f.packed_depth = SURFACE_D24S8;
    attach_initial8(&f);
    ND2Lfb base = {.version=ND2_LFB_ARGB, .window=source, .stride=4096, .format=8,
                   .width=640, .height=480, .right=640, .bottom=480,
                   .color=FB_SIZE, .pitch=2560, .mode=1, .compare=7, .write_z=1,
                   .wide={.alpha_func=7, .stencil=1, .st_func=7}};
    ND2Lfb p = base;
#define BEGIN9() glide_lfb9(&f, &p, 640, 480, 0)
    assert(!BEGIN9() && !p.z && !p.z_pitch);
    RS8Image *image = replace8(&f, key);
    assert(image);
    *image = (RS8Image){.width=1024, .height=512, .format=RS8_8888};
    assert(rs8_append_level(image, source, 4096));
    assert(BEGIN9() && p.z == depth && p.z_pitch == 2592);
    assert(!BEGIN9());
    p = base;
    p.version = ND2_LFB_RAW32;
    p.format = 5;
    p.write_rgb = 15;
    p.mode = p.write_z = 0;
    p.wide = (ND2Lfb32){.alpha_func=7, .rgb_src=4, .alpha_src=4};
    assert(BEGIN9() && p.z == depth && p.z_pitch == 2592);
    assert(!BEGIN9());
    p.z = p.z_pitch = 0;
    p.color += 4;
    assert(!BEGIN9());
    p.color = base.color;
    p.version = ND2_LFB_RAW_Z32;
    p.format = 8;
    p.write_z = 1;
    p.write_rgb = 0;
    assert(BEGIN9() && p.z == depth && p.z_pitch == 2592);
    assert(!BEGIN9());
    p.z = p.z_pitch = 0;
    surface8(&f, z)->depth = SURFACE_D24X8;
    assert(!BEGIN9() && !p.z && !p.z_pitch);
    surface8(&f, z)->depth = SURFACE_D24S8;
    p.format = 14;
    assert(!BEGIN9());
    p.write_rgb = 15;
    assert(BEGIN9() && p.z == depth && p.z_pitch == 2592);
    p.z = p.z_pitch = 0;
    p.format = 15;
    p.write_rgb = 0;
    assert(!BEGIN9()); // ZA16 needs a narrow scratch texture.
    p = base;
    p.color = 0;
    assert(!BEGIN9());
    p = base;
    p.stride = 2560;
    assert(!BEGIN9());
    p = base;
    p.window += 4;
    assert(!BEGIN9());
    p = base;
    p.format = 0;
    assert(!BEGIN9());
    p = base;
    assert(!glide_lfb9(&f, &p, 640, 480, source));
    // Window locks are limited to the original back buffer and Z.
    p.version = ND2_LFB_WINDOW32;
    assert(!BEGIN9());
    f.glide_chain32 = FALSE;
    assert(!BEGIN9());
    f.glide_window_base = FB_SIZE;
    assert(!BEGIN9());
    f.glide_window_depth = depth;
    assert(!glide_lfb9(&f, &p, 1024, 768, FB_SIZE));
    assert(glide_lfb9(&f, &p, 1024, 768, 0) && p.z == depth && p.z_pitch == 2592);
    p.z = p.z_pitch = 0;
    ++f.glide_window_depth;
    assert(!BEGIN9());
    --f.glide_window_depth;
    ++f.glide_window_base;
    assert(!BEGIN9());
    --f.glide_window_base;
    p.width--;
    assert(!BEGIN9());
    p = base;
    assert(!BEGIN9());
    f.glide_window_base = f.glide_window_depth = 0;
    f.glide_chain32 = TRUE;
    f.inside = TRUE;
    assert(!BEGIN9());
    f.inside = FALSE;
    f.dirty = TRUE;
    assert(!BEGIN9());
    f.dirty = FALSE;
    f.glide_rgba = FALSE;
    assert(!BEGIN9());
    f.glide_rgba = TRUE;
    surface8(&f, back)->offscreen = TRUE;
    assert(!BEGIN9());
    surface8(&f, back)->offscreen = FALSE;
    surface8(&f, z)->depth = SURFACE_D24X8;
    assert(!BEGIN9());
    surface8(&f, z)->depth = SURFACE_D24S8;
    assert(!p.z && !p.z_pitch);
    forget8(&f, key, source);
    assert(!BEGIN9());
    f.zHandle = f.target.depth = f.target.zPitch = f.packed_depth = 0;
    image = replace8(&f, key);
    *image = (RS8Image){.width=1024, .height=512, .format=RS8_565};
    assert(rs8_append_level(image, source, 2048));
    p.format = 0;
    p.stride = 2048;
    assert(!BEGIN9());
    p.mode = p.write_z = p.wide.stencil = 0;
    assert(BEGIN9() && !p.z && !p.z_pitch);
    p.version = ND2_LFB_RAW_Z32;
    p.wide = (ND2Lfb32){.alpha_func=7, .rgb_src=4, .alpha_src=4};
    p.format = 15;
    p.write_z = 1;
    p.write_rgb = 0;
    assert(!BEGIN9() && !p.z && !p.z_pitch);
#undef BEGIN9
    puts("Glide 3: registered ARGB lock windows, device-owned D24S8 and stale handles OK");
    f.glide_chain32 = f.glide_rgba = f.glide_z24 = f.glide_prefog = FALSE;
    f.target.rgb565 = TRUE;
    f.glide_window565 = f.target.base;
    f.glide_window_z16 = f.target.depth = depth;
    f.zHandle = z;
    Surface8 *color = surface8(&f, back), *zs = surface8(&f, z);
    assert(color && zs);
    f.target.pitch = color->pitch = 1280;
    f.target.zPitch = zs->pitch = 1312;
    zs->depth = SURFACE_D16;
    p = (ND2Lfb){.version=ND2_LFB_WINDOW565, .window=source, .stride=2048, .width=640, .height=480,
                 .color=FB_SIZE, .pitch=1280, .z=depth, .z_pitch=1312};
    assert(glide_lfb565(&f, &p));
    ++p.color;
    assert(!glide_lfb565(&f, &p));
    --p.color;
    ++p.z;
    assert(!glide_lfb565(&f, &p));
    --p.z;
    ++f.glide_window565;
    assert(!glide_lfb565(&f, &p));
    --f.glide_window565;
    ++f.glide_window_z16;
    assert(!glide_lfb565(&f, &p));
    --f.glide_window_z16;
    p.z = p.z_pitch = 0;
    assert(glide_lfb565(&f, &p));
    ++p.window;
    assert(!glide_lfb565(&f, &p));
    --p.window;
    p.format = 15;
    p.color = p.pitch = 0;
    p.z = depth;
    p.z_pitch = 1312;
    assert(glide_lfb565(&f, &p));
    forget8(&f, key, source);
    assert(!glide_lfb565(&f, &p));
    puts("Glide 3: windowed RGB565 and lockable D16 surfaces OK");
}

// All nonempty rectangles on a 3x2 image with padding on both
// sides of the transfer. Model both DP2 records on an odd address.
static void test_aux_rect9(Frame *f, DWORD *c, DWORD *z)
{
    DWORD packet[] = {0x10008, 47, 0, 0x1002a, 1, 0, 0, 0, 0, 0, 3, 2};
    BYTE command[sizeof packet + 1];
    DWORD error, rgb[8], depth[10];
    unsigned serial = f->glide_aux_count;
    for (unsigned read = 0; read < 2; ++read) {
        packet[2] = packet[5] = read ? RS8_GLIDE_AUX_RECT_READ : RS8_GLIDE_AUX_RECT_WRITE;
        for (unsigned y = 0; y < 2; ++y) for (unsigned end = y + 1; end <= 2; ++end)
        for (unsigned x = 0; x < 3; ++x) for (unsigned right = x + 1; right <= 3; ++right) {
            packet[8] = x; packet[9] = y; packet[10] = right; packet[11] = end;
            for (unsigned i = 0; i < 8; ++i) rgb[i] = c[i] = 0xdef047f0 + i;
            for (unsigned i = 0; i < 10; ++i) depth[i] = z[i] = 0x12345000 + i * 0x010203;
            for (unsigned j = y; j < end; ++j) for (unsigned i = x; i < right; ++i) {
                if (read) rgb[4*j+i] = z[5*j+i];
                else depth[5*j+i] = (c[4*j+i] & ~255u) | (z[5*j+i] & 255);
            }
            memcpy(command + 1, packet, sizeof packet);
            assert(commands(f, command + 1, sizeof packet, NULL, &error));
            serial = (serial + 1) & 0xffff;
            assert(f->glide_aux_count == serial && !f->glide_aux && f->reload_target && !f->dirty);
            assert(!memcmp(c, rgb, sizeof rgb) && !memcmp(z, depth, sizeof depth));
        }
        const DWORD bad[][4] = {{1,0,1,2}, {0,1,3,1}, {2,0,1,1}, {0,1,1,0},
                                {0,0,4,2}, {0,0,1,3}, {~0u,0,2,1}, {0,0,3,~0u}};
        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
            memcpy(packet + 8, bad[i], sizeof bad[i]);
            memcpy(command + 1, packet, sizeof packet);
            assert(!commands(f, command + 1, sizeof packet, NULL, &error) && !f->glide_aux);
        }
        for (unsigned n = 0; n <= 2; n += 2) {
            f->glide_aux = packet[2];
            assert(!glide_aux9(f, (const BYTE *)(packet+4), n) && !f->glide_aux);
        }
        assert(f->glide_aux_count == serial);
        assert(!memcmp(c, rgb, sizeof rgb) && !memcmp(z, depth, sizeof depth));
    }
}

// Model the device stream with different colour/depth strides and
// a deliberately unaligned command page. Padding and the stencil byte are live.
static void test_aux9(void)
{
    static Frame f;
    const DWORD stage = FB_SIZE, depth = FB_SIZE + 256;
    f.argb = f.d24s8 = f.glide_chain32 = f.glide_rgba = f.glide_z24 = TRUE;
    assert(keep_color9(&f, 71, stage, 16, 3, 2, RS8_X8888, FALSE));
    surface8(&f, 71)->offscreen = TRUE;
    assert(keep_surface8(&f, 72, depth, 20, 3, 2, SURFACE_D24S8));
    assert(select_target8(&f, 71, 72));
    aux_heap = malloc(depth + 40);
    assert(aux_heap);
    DWORD *c = (DWORD *)(aux_heap + stage), *z = (DWORD *)(aux_heap + depth);
    memset(c, 0x9c, 32);
    for (unsigned i = 0; i < 10; ++i) z[i] = 0x23456700u + i * 0x070809;
    DWORD error, get[] = {0x10008, 47, RS8_GLIDE_AUX_READ, 42, 1, RS8_GLIDE_AUX_READ, 0, 0};
    DWORD put[] = {0x10008, 47, RS8_GLIDE_AUX_WRITE, 0x1002a, 1, RS8_GLIDE_AUX_WRITE, 0, 0, 0, 0, 3, 2};
    BYTE unaligned[sizeof put + 1];
    memcpy(unaligned + 1, put, sizeof put);
#define GET_AUX() commands(&f, (BYTE *)get, sizeof get, NULL, &error)
#define PUT_AUX() commands(&f, unaligned + 1, sizeof put, NULL, &error)
    assert(GET_AUX() && f.reload_target && !f.dirty && f.glide_aux_count == 1 && !f.glide_aux);
    for (unsigned i = 0; i < 8; ++i) {
        assert(c[i] == (i % 4 == 3 ? 0x9c9c9c9c : z[i+i/4]));
        c[i] = 0x41aeb5f3 + i * 0x030303;
    }
    DWORD before[10];
    memcpy(before, z, sizeof before);
    f.inside = TRUE;
    assert(!PUT_AUX());
    f.inside = FALSE;
    f.glide_aux = RS8_GLIDE_AUX_WRITE;
    struct StateBlock8 capture = {0};
    f.recording = &capture;
    assert(!glide_aux9(&f, (const BYTE *)(put+4), 1));
    assert(state8(&f, 47, RS8_GLIDE_AUX_READ) && !f.glide_aux);
    f.recording = NULL;
    f.dirty = TRUE;
    assert(!PUT_AUX());
    f.dirty = FALSE;
    surface8(&f, 71)->offscreen = FALSE;
    assert(!PUT_AUX());
    surface8(&f, 71)->offscreen = TRUE;
    f.sampling.type = 2;
    assert(!PUT_AUX());
    f.sampling.type = 0;
    f.packed_depth = SURFACE_D24X8;
    assert(!PUT_AUX());
    f.packed_depth = SURFACE_D24S8;
    f.extra_bound = TRUE;
    f.glide_aux = RS8_GLIDE_AUX_WRITE;
    assert(!glide_aux9(&f, (BYTE *)(put+4), 1));
    f.extra_bound = FALSE;
    f.target.depth = surface8(&f, 72)->base = stage + 12;
    assert(!PUT_AUX());
    f.target.depth = surface8(&f, 72)->base = depth;
    surface8(&f, 71)->pitch = 12;
    assert(!PUT_AUX());
    surface8(&f, 71)->pitch = 16;
    f.target.zPitch = surface8(&f, 72)->pitch = 8;
    assert(!PUT_AUX());
    f.target.zPitch = surface8(&f, 72)->pitch = 20;
    unaligned[sizeof put - 3] = 1;
    assert(!PUT_AUX());
    unaligned[sizeof put - 3] = 2;
    assert(f.glide_aux_count == 1 && !memcmp(before, z, sizeof before));
    f.glide_aux_count = 0xffff;
    assert(PUT_AUX() && f.reload_target && !f.dirty && !f.glide_aux_count && !f.glide_aux);
    for (unsigned i = 0; i < 10; ++i) {
        DWORD expected = before[i];
        if (i%5 < 3) expected = (c[i-i/5] & ~255u) | (expected & 255);
        assert(z[i] == expected);
    }
    // A texture-buffer bind uploads both components, with independent
    // pitches. Changing just one of the command and clear tags is invalid.
    memcpy(before, z, sizeof before);
    put[2] = RS8_GLIDE_AUX_LOAD;
    memcpy(unaligned + 1, put, sizeof put);
    assert(!PUT_AUX() && !f.glide_aux && !f.glide_aux_count && !memcmp(z, before, sizeof before));
    put[5] = RS8_GLIDE_AUX_LOAD;
    memcpy(unaligned + 1, put, sizeof put);
    f.inside = TRUE;
    assert(!PUT_AUX() && !memcmp(z, before, sizeof before));
    f.inside = FALSE;
    assert(PUT_AUX() && !f.glide_aux && f.glide_aux_count == 1 && f.reload_target && !f.dirty);
    for (unsigned i = 0; i < 10; ++i)
        assert(z[i] == (i%5 < 3 ? c[i-i/5] : before[i]));
    // A window cannot treat its own back buffer as a staging image.
    // Uploading stencil as well as Z needs a separate texture depth
    // surface and the original window depth recorded at activation.
    f.glide_chain32 = FALSE;
    f.glide_window_base = stage;
    assert(!GET_AUX() && f.glide_aux_count == 1);
    f.glide_window_base = stage + 128;
    memcpy(before, z, sizeof before);
    assert(!PUT_AUX() && !memcmp(z, before, sizeof before));
    f.glide_window_depth = depth;
    assert(!PUT_AUX() && !memcmp(z, before, sizeof before));
    f.glide_window_depth = depth + 256;
    c[0] ^= 0xff;
    assert(PUT_AUX() && f.glide_aux_count == 2 && z[0] == c[0]);
    f.glide_window_depth = depth;
    f.glide_pages = TRUE;
    assert(!GET_AUX() && !f.glide_aux);
    f.glide_pages = FALSE;
    assert(GET_AUX() && f.glide_aux_count == 3 && !f.glide_aux);
    c[0] = 0x34567812;
    put[2] = put[5] = RS8_GLIDE_AUX_WRITE;
    memcpy(unaligned + 1, put, sizeof put);
    assert(PUT_AUX() && f.glide_aux_count == 4 && z[0] == (0x34567800 | ((before[0] ^ 255) & 255)));
    test_aux_rect9(&f, c, z);
    f.glide_window_base = 0;
    f.glide_chain32 = TRUE;
    f.glide_aux_count = 0xffff;
    test_aux_rect9(&f, c, z);
    f.glide_front = TRUE;
    f.glide_front_base = 0;
    assert(keep_surface8(&f, 73, 0, 12, 3, 2, FALSE));
    assert(select_target8(&f, 73, 72) && last_bind_version == XPDM_VERSION_FRONT8888_D24S8);
    assert(target_version8(&f) == XPDM_VERSION_FRONT8888_D24S8);
    assert(select_target8(&f, 71, 72) && last_bind_version == XPDM_VERSION_D24S8);
    assert(target_version8(&f) == XPDM_VERSION_D24S8);
    assert(select_target8(&f, 73, 72) && last_bind_version == XPDM_VERSION_FRONT8888_D24S8);
    free(aux_heap);
    aux_heap = NULL;
#undef GET_AUX
#undef PUT_AUX
    puts("Glide 3: staged Z32, 72 rectangle transfers, texture Z24S8 restore and rejected transfers OK");
}
#endif

static void test_targets8(void)
{
    static Frame f;
    enum { back = 0x70301, zi = 0xb9037, tex = 0xfffac789u, flat = FB_SIZE, zb = 2 * FB_SIZE };
    f.handle = back;
    f.zHandle = zi;
    f.target.base = flat;
    f.target.pitch = 4096;
    f.target.draw.width = 1024;
    f.target.draw.height = 768;
    f.target.depth = zb;
    f.target.zPitch = 2048;
    f.dirty = f.inside = TRUE;
    attach_initial8(&f);
    assert(f.surfaces == 2 && select_target8(&f, back, zi) && !binds);
    assert(keep_surface8(&f, tex, 3 * FB_SIZE, 516, 128, 128, FALSE));
    DWORD cmd[] = {0x10029, tex, zi}, error;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd - 1, NULL, &error) && !error && !binds);
    reject_exchange = XPDM_STORE;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && stores == 1 && !binds);
    reject_exchange = XPDM_BIND;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && stores == 2 && binds == 1);
    assert(f.handle == back && f.target.base == flat && f.dirty);
    reject_exchange = 0;
    assert(commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && f.inside && !f.dirty);
    assert(!f.reload_target);
    assert(f.target.base == 3 * FB_SIZE && f.target.pitch == 516 && f.zHandle == zi);
    assert(f.packet.width == 128 && f.packet.height == 128 && f.tl.width == 128 && f.tl.height == 128);
    assert(select_target8(&f, tex, 0) && !f.target.depth && !f.target.zPitch);
    assert(!select_target8(&f, zi, tex) && !select_target8(&f, 0, 0));
    assert(!keep_surface8(&f, 77, 4 * FB_SIZE, 508, 128, 128, FALSE));
    assert(keep_surface8(&f, 77, 3 * FB_SIZE + 4096, 256, 128, 128, TRUE));
    assert(!select_target8(&f, tex, 77) && !select_target8(&f, back, 77));
    release_surface8(&f, 77, zb);
    assert(surface8(&f, 77));
    release_surface8(&f, 77, 0);
    assert(!surface8(&f, 77));
    flip_surface8(&f, 0, flat);
    assert(!surface8(&f, back)->base && f.target.base == 3 * FB_SIZE);
    f.dirty = TRUE;
    assert(select_target8(&f, back, zi) && !f.target.base && f.target.depth == zb);
    release_surface8(&f, 0, 3 * FB_SIZE);
    assert(!select_target8(&f, tex, 0));
    for (unsigned i = 2; i < RS8_TARGETS; ++i)
        assert(keep_surface8(&f, i, 3 * FB_SIZE + 32 * i, 16, 4, 2, FALSE));
    assert(!keep_surface8(&f, 9000, 4 * FB_SIZE, 16, 4, 2, FALSE));
    assert(keep_surface8(&f, 3, 4 * FB_SIZE, 16, 4, 2, FALSE));
    // The physical handles remain selectable in every order, including
    // the original primary, even after it has become an extra back.
    for (unsigned n = 3; n <= 4; ++n) {
        const DWORD handle[] = {0x4182u, back, tex, 0xf8237u};
        memset(&f, 0, sizeof f);
        assert(keep_surface8(&f, zi, 5*FB_SIZE, 1280, 640, 480, SURFACE_D16));
        for (unsigned j = 0; j < n; ++j)
            assert(keep_surface8(&f, handle[j], j*FB_SIZE, 2560, 640, 480, FALSE));
        for (unsigned i = 0; i < n*2; ++i) {
            DWORD front = (i+1)%n, next = (i+2)%n;
            assert(flip_registered8(&f, next*FB_SIZE, front*FB_SIZE, handle[next], handle[front],
                                    2560, 640, 480));
            for (unsigned j = 0; j < n; ++j) assert(surface8(&f, handle[j])->base == j*FB_SIZE);
            assert(surface8(&f, zi)->base == 5*FB_SIZE && f.surfaces == n+1);
        }
    }
    puts("RS-GPU: target switches, larger shared Z, flips, handles and failed binds OK");
}

#ifdef RS_XPDM_TALL_TARGETS
static void test_tall_targets9(void)
{
    static Frame f;
    enum { color = FB_SIZE, depth = FB_SIZE + 4*1024*1024 };
    f.fp_targets = f.argb = f.d24s8 = TRUE;
    assert(!keep_surface8(&f, 10, color, 4096, 1024, 769, FALSE));
    assert(!keep_surface8(&f, 11, depth, 4096, 1024, 1024, SURFACE_D24S8));
    assert(!keep_color9(&f, 12, color, 16384, 1024, 1024, RS8_ABGR32F, FALSE));
    f.tall_targets = TRUE;
    assert(!keep_surface8(&f, 10, 0, 4096, 1024, 769, FALSE));
    assert(!keep_surface8(&f, 10, color, 4096, 1024, 1025, FALSE));
    assert(!keep_surface8(&f, 11, VRAM - 4096*1024 + 4, 4096, 1024, 1024, SURFACE_D24S8));
    assert(keep_color9(&f, 10, color, 4096, 1024, 1024, RS8_8888, FALSE));
    assert(keep_surface8(&f, 11, depth, 4096, 1024, 1024, SURFACE_D24S8));
    assert(keep_surface8(&f, 12, depth, 2048, 1024, 1023, SURFACE_D16));
    assert(keep_surface8(&f, 13, color, 4096, 1024, 768, FALSE));
    assert(keep_color9(&f, 14, 6*FB_SIZE, 16384, 1024, 1024, RS8_ABGR32F, FALSE));
    assert(valid_target9(&f, surface8(&f,14), depth, 2048));
    DWORD first = binds;
    assert(!select_target8(&f, 10, 12));
    surface8(&f,10)->sample_type = surface8(&f,11)->sample_type = 2;
    assert(!select_target8(&f, 10, 11) && binds == first);
    surface8(&f,10)->sample_type = surface8(&f,11)->sample_type = 0;
    assert(select_target8(&f, 10, 11) && binds == first+1);
    assert(f.tl.width == 1024 && f.tl.height == 1024 && f.packet.bottom == 1024 &&
           f.rect.bottom == 1024 && f.target.draw.height == 1024 && f.alpha_target && f.packed_depth);
    f.dirty = TRUE;
    assert(select_target8(&f, 13, 11) && f.tl.height == 768 && !f.alpha_target);
    assert(select_target8(&f, 10, 11) && f.tl.height == 1024 && binds == first+3);
    assert(!keep_color9(&f, 10, color, 4096, 1024, 1025, RS8_8888, FALSE));
    assert(!surface8(&f,10));
    enum { wideZ = VRAM - 8192 * 2048 };
    assert(!keep_color9(&f, 21, color, 8192, 2048, 2048, RS8_R32F, FALSE));
    assert(!keep_surface8(&f, 22, wideZ, 8192, 2048, 2048, SURFACE_D24S8));
    f.large_targets = TRUE;
    assert(!keep_surface8(&f, 21, 0, 8192, 2048, 768, FALSE));
    assert(!keep_surface8(&f, 21, color, 8196, 2049, 400, FALSE));
    assert(!keep_surface8(&f, 21, color, 4096, 1024, 2049, FALSE));
    assert(!keep_surface8(&f, 22, wideZ+4, 8192, 2048, 2048, SURFACE_D24S8));
    assert(keep_color9(&f, 21, color, 8192, 2048, 2048, RS8_R32F, FALSE));
    assert(keep_surface8(&f, 22, wideZ, 8192, 2048, 2048, SURFACE_D24S8));
    assert(keep_surface8(&f, 23, color, 8192, 2048, 512, FALSE));
    assert(keep_surface8(&f, 24, wideZ, 8192, 2048, 512, SURFACE_D24S8));
    assert(!select_target8(&f, 21, 24));
    surface8(&f,23)->sample_type = surface8(&f,24)->sample_type = 2;
    assert(!select_target8(&f, 23, 24));
    surface8(&f,23)->sample_type = surface8(&f,24)->sample_type = 0;
    assert(select_target8(&f, 21, 22) && f.fp_target == RS8_R32F && f.packed_depth);
    assert(f.tl.width == 2048 && f.tl.height == 2048 && f.packet.bottom == 2048 && f.rect.right == 2048);
    f.dirty = TRUE;
    assert(select_target8(&f, 23, 22) && f.tl.height == 512 && !f.fp_target);
    assert(select_target8(&f, 13, 22) && f.tl.width == 1024 && f.tl.height == 768);
    puts("RS-GPU: negotiated 1024/2048 targets, R32F, depth pairing, viewport, AA and front-page limits OK");
}
#endif

// NT5 may submit clears for several pages after a run of flips.
// A front-page exchange must name the current physical page and key.
static void test_display_page7(void)
{
    static Frame f;
    for (unsigned bits = 0; bits < 3; ++bits) {
        const DWORD pitch = bits ? 2560 : 1280, z = 5 * FB_SIZE;
        const DWORD version = bits == 0 ? XPDM_VERSION_FRONT565 :
                              bits == 1 ? XPDM_VERSION_FRONT8888 : XPDM_VERSION_FRONT8888_D24S8;
        const DWORD back = bits == 2 ? XPDM_VERSION_D24S8 : XPDM_VERSION;
        memset(&f, 0, sizeof f);
        f.target.rgb565 = !bits;
        f.d24s8 = TRUE;
        assert(keep_surface8(&f, 8, z, bits == 2 ? 2560 : 1280, 640, 480,
                             bits == 2 ? SURFACE_D24S8 : SURFACE_D16));
        assert(keep_surface8(&f, 1, 0, pitch, 640, 480, FALSE));
        assert(keep_surface8(&f, 2, FB_SIZE, pitch, 640, 480, FALSE));
        assert(keep_surface8(&f, 3, 2*FB_SIZE, pitch, 640, 480, FALSE));
        // Normal D3D8/9 bindings keep using the hidden-page command.
        assert(flip_registered8(&f, 0, 2*FB_SIZE, 1, 3, pitch, 640, 480));
        assert(select_target8(&f, 3, 8) && last_bind_version == back);
        assert(select_target8(&f, 1, 8));
        f.display7 = TRUE;
        for (unsigned i = 0; i < 7; ++i) {
            unsigned front = (i+1)%3, writable = (i+2)%3;
            assert(flip_registered8(&f, writable*FB_SIZE, front*FB_SIZE,
                                    writable+1, front+1, pitch, 640, 480));
            assert(select_target8(&f, writable+1, 8));
            f.dirty = TRUE;
            assert(select_target8(&f, front+1, 8));
            assert(last_store_version == back && last_bind_version == version);
            f.reload_target = TRUE;
            assert(prepare_target8(&f, FALSE) && last_bind_version == version);
            f.dirty = TRUE;
            assert(select_target8(&f, writable+1, 8));
            assert(last_store_version == version && last_bind_version == back);
        }
        assert(f.front_key7 == 2 && f.front_base7 == FB_SIZE);
        release_surface8(&f, 2, 3*FB_SIZE);
        assert(f.front_key7 == 2);
        // Reuse of a handle at another location, or an alias at the
        // same offset, does not grant a new front-page binding.
        assert(keep_surface8(&f, 4, FB_SIZE, pitch, 640, 480, FALSE));
        assert(select_target8(&f, 4, 8) && last_bind_version == back);
        assert(keep_surface8(&f, 2, 3*FB_SIZE, pitch, 640, 480, FALSE));
        assert(select_target8(&f, 2, 8) && last_bind_version == back);
        assert(!f.front_key7);
        assert(flip_registered8(&f, 0, FB_SIZE, 1, 2, pitch, 640, 480));
        assert(f.front_key7 == 2);
        release_surface8(&f, 2, 0);
        assert(!f.front_key7);
    }
    puts("Direct3D 7: rotating RGB565/XRGB pages, shared depth, alias and handle reuse OK");
}

static void test_reload8(void)
{
    static Frame f;
    DWORD error, both[] = {42, 3, 0, 0x3f800000, 0};
    DWORD partial[] = {0x1002a, 3, 0, 0x3f800000, 0, 0, 1, 640, 480};
    for (unsigned b = 0; b < 2; ++b) {
        memset(&f, 0, sizeof f);
        f.target.rgb565 = b;
        f.target.base = FB_SIZE;
        f.target.pitch = b ? 1280 : 2560;
        f.packet.width = f.target.draw.width = 640;
        f.packet.height = f.target.draw.height = 480;
        f.target.depth = 2 * FB_SIZE;
        f.target.zPitch = 1280;
        stores = binds = 0;
        attach_initial8(&f);
        assert(f.reload_target && prepare_target8(&f, FALSE) && binds == 1);
        assert(prepare_target8(&f, FALSE) && binds == 1);
        f.reload_target = TRUE;
        assert(commands(&f, (BYTE *)both, sizeof both, NULL, &error));
        assert(!f.reload_target && f.dirty && binds == 1);
        // Partial clears and colour-only or depth-only clears must
        // import the untouched pixels before writing anything.
        for (unsigned i = 0; i < 3; ++i) {
            f.dirty = FALSE;
            f.reload_target = TRUE;
            partial[1] = i ? i : 3;
            partial[6] = i ? 0 : 1;
            assert(commands(&f, (BYTE *)partial, sizeof partial, NULL, &error));
            assert(f.dirty && !f.reload_target && binds == i + 2);
            assert(prepare_target8(&f, FALSE) && binds == i + 2);
        }
        f.target.depth = f.target.zPitch = 0;
        f.dirty = FALSE;
        f.reload_target = TRUE;
        partial[1] = 1;
        assert(commands(&f, (BYTE *)partial, sizeof partial, NULL, &error));
        assert(!f.reload_target && f.dirty && binds == 4);
        f.dirty = FALSE;
        f.reload_target = TRUE;
        reject_exchange = XPDM_BIND;
        partial[5] = 1;
        unsigned sent = pushes;
        assert(!commands(&f, (BYTE *)partial, sizeof partial, NULL, &error));
        assert(f.reload_target && !f.dirty && pushes == sent && binds == 5 && !stores);
        partial[5] = reject_exchange = 0;
        assert(prepare_target8(&f, FALSE) && binds == 6);
#ifdef RS_XPDM_GLIDE_8888
        // An all-channel clear with a partial T-buffer mask must
        // fetch the new back page first. 2x ignores T-buffer masks.
        f.glide_chain32 = f.glide_rgba = !b;
        f.color_write = 15;
        for (unsigned n = 2; n <= 8; n *= 2) {
            f.glide_samples = n;
            for (unsigned mask = 0; mask < 16; ++mask) {
                unsigned prior = binds;
                f.sample_mask = 0xfffffff0u | mask;
                f.dirty = FALSE;
                f.reload_target = TRUE;
                assert(commands(&f, (BYTE *)partial, sizeof partial, NULL, &error));
                assert(f.dirty && !f.reload_target && binds == prior + (n >= 4 && mask != 15));
            }
        }
#endif
    }
    stores = binds = pushes = 0;
    puts("RS-GPU: preserve DirectDraw colour and depth, skip only complete clears OK");
}

static void test_multisample8(void)
{
    static Frame f;
    unsigned error;
    DWORD clear[] = {42, 3, 0, 0x3f800000, 0};
    f.handle = 1;
    f.zHandle = 2;
    f.target.base = FB_SIZE;
    f.target.pitch = 2560;
    f.packet.width = f.target.draw.width = 640;
    f.packet.height = f.target.draw.height = 480;
    f.target.depth = 4 * FB_SIZE;
    f.target.zPitch = 1280;
    vertex_init8(&f);
    f.sampling = (Samples8){4, 2 * FB_SIZE, 480};
    attach_initial8(&f);
    assert(prepare_target8(&f, FALSE) && binds == 1 && sampled.color == 2 * FB_SIZE);
    assert(sampled.samples == 4 && sampled.z_rows == 480);
    assert(sample_flags8(&f,FALSE) == (RS8_AA4 | RS8_AA_MASK));
    assert(state8(&f,161,0) && state8(&f,162,0x1002));
    assert(sample_flags8(&f,FALSE) == (RS8_AA4 | RS8_AA_CENTER | (2u << RS8_AA_SHIFT)));
    assert(commands(&f,(BYTE *)clear,sizeof clear,NULL,&error) && f.packet.op == (RS8_CLEAR | RS8_AA4));
    assert(keep_surface8(&f,3,6*FB_SIZE,512,128,128,FALSE));
    assert(!select_target8(&f,3,2) && f.dirty && !stores);
    assert(select_target8(&f,3,0) && last_store_version == XPDM_VERSION_AA && !f.sampling.type);
    assert(select_target8(&f,1,2) && last_bind_version == XPDM_VERSION_AA && f.sampling.type == 4);
    assert(flip_registered8(&f,0,FB_SIZE,4,1,2560,640,480));
    assert(surface8(&f,4)->sample_type == 4 && surface8(&f,4)->sample_base == 2*FB_SIZE);
    assert(!surface8(&f,1)->sample_type && !surface8(&f,1)->sample_base);
    assert(select_target8(&f,4,2) && !f.target.base && f.sampling.color == 2*FB_SIZE);
    assert(state8(&f,161,1) && state8(&f,162,0));
    f.sampling.type = 1;
    assert(sample_flags8(&f,FALSE) == (RS8_AA2 | (3u << RS8_AA_SHIFT)));
    f.sampling.type = 0x21;
    assert(sample_flags8(&f,FALSE) == (RS8_AA4 | RS8_AA_MASK));
    f.sampling.type = 2;
    assert(sample_flags8(&f,FALSE) == RS8_AA2);
    assert(!xpdm_sample_count(0x22) && !xpdm_sample_count(3) && !xpdm_sample_count(0x41));
    assert(xpdm_sample_count(9) == 9 && !xpdm_sample_count(0x29));
    f.sampling.type = 9;
    for (unsigned i = 0; i < 512; ++i) {
        assert(state8(&f,161,i & 1) && state8(&f,162,i | 0xfffffe00u));
        unsigned op = RS8_DRAW | sample_flags8(&f,FALSE);
        assert(op == (RS8_DRAW | RS8_AA9 | (i & 1 ? 0 : RS8_AA_CENTER)));
        assert(rs8_sample_cards(op,1,f.sample_mask) == (1u | (i << 16)));
        assert(sample_flags8(&f,TRUE) == RS8_AA9);
        assert(rs8_sample_cards(RS8_CLEAR | RS8_AA9 | RS8_D24S8,1,f.sample_mask) == 1);
        assert(rs8_sample_cards(RS8_DRAW | RS8_AA4,1,f.sample_mask) == 1);
    }
    // The very first windowed back buffer can carry alpha. Switching
    // to a second, opaque target and back must retain both attributes.
    memset(&f, 0, sizeof f);
    f.handle = 8;
    f.argb = f.alpha_target = TRUE;
    f.target.base = FB_SIZE;
    f.target.pitch = 1280;
    f.packet.width = f.target.draw.width = 320;
    f.packet.height = f.target.draw.height = 240;
    vertex_init8(&f);
    f.sampling = (Samples8){2, 2 * FB_SIZE, 0};
    attach_initial8(&f);
    assert(surface8(&f,8)->alpha && surface8(&f,8)->sample_type == 2);
    assert(keep_color9(&f,9,3*FB_SIZE,1280,320,240,RS8_X8888,FALSE));
    assert(select_target8(&f,9,0) && !f.alpha_target && !f.sampling.type);
    assert(select_target8(&f,8,0) && f.alpha_target && f.sampling.type == 2);
    clear[1] = 1;
    assert(commands(&f,(BYTE *)clear,sizeof clear,NULL,&error));
    assert(f.packet.op == (RS8_CLEAR | RS8_AA2 | RS8_ARGB));
    stores = binds = pushes = 0;
    puts("RS-GPU: AA states, NONMASKABLE quality, target exchange and rotated flip handles OK");
}
