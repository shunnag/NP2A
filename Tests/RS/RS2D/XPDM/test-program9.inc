// Exercise the DDI 9 stream with unaligned command-buffer snapshots.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned long long test_time9, epoch_time9;
static BOOL fail_time9;
static BOOL device_time9(DWORD type, unsigned long long *out)
{
    if (fail_time9) return FALSE;
    *out = type == QUERY_FREQUENCY9 ? 1000000000 : type == QUERY_DISJOINT9 ? epoch_time9 : test_time9;
    return TRUE;
}

static void test_events9(void)
{
    static Frame f;
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        DWORD create[] = {0x40054, 0,8, 7,8, 12,8, UINT32_MAX,8};
#define EVENT9(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), a)
        assert(!block_send8(&f, create, sizeof create, a) && !f.queries);
        f.event_query = TRUE;
        for (unsigned i = 0; i < sizeof create; ++i)
            assert(!block_send8(&f, create, i, a) && !f.queries);
        assert(!EVENT9(0x10054,7,9) && !EVENT9(0x54));
        assert(block_send8(&f, create, sizeof create, a) && f.queries == 4);
        assert(!EVENT9(0x10054,7,8) && !EVENT9(0x1005b,7,2));
        assert(!EVENT9(0x1005a,8) && !EVENT9(0x1005b,8,1));
        assert(!EVENT9(0x10058,7,4,1) && !EVENT9(0x57,8));
        assert(EVENT9(0x4005b, 0,1, 7,1, 12,1, UINT32_MAX,1) && f.issued == 4);
        assert(EVENT9(0x1005b,7,1) && f.issued == 4);

        // On 9.0c, issuing four events alone leaves 36 command bytes.
        // Return one, then deliver the other three on a zero-length poll.
        BYTE buf[68], *out = buf + a;
        memset(buf, 0xa5, sizeof buf);
        assert(!respond9(&f, out, 7) && f.issued == 4);
        assert(respond9(&f, out, 36) == 28 && f.issued == 3);
        DWORD part[] = {0x10058,20, 0,4,1, 87,8};
        assert(!memcmp(out, part, 28) && out[28] == 0xa5);
        assert(!response_space9(&f, UINT32_MAX, 0x4000));
        assert(!response_space9(&f, 49, 76) && response_space9(&f, 48, 76) == 28);
        assert(response_space9(&f, 0, 0x4000) == 44);
        DWORD rest[] = {0x30058,44, 7,4,1, 12,4,1, UINT32_MAX,4,1};
        assert(respond9(&f, out, 44) == 44 && !memcmp(out, rest, 44) && out[44] == 0xa5);
        assert(!f.issued && !respond9(&f, out, 44) && !response_space9(&f, 0, 44));
        assert(EVENT9(0x1005b,7,1) && respond9(&f, out, 12) == 8 && f.issued == 1);
        assert(wide(out) == 87 && wide(out + 4) == 8);
        assert(response_space9(&f, UINT32_MAX-20, UINT32_MAX) == 20);
        assert(!response_space9(&f, UINT32_MAX-19, UINT32_MAX));
        assert(EVENT9(0x1005a,7) && !f.issued && f.queries == 3);
        assert(EVENT9(0x10054,7,8) && !f.issued);
        assert(EVENT9(0x4005a, 0, 7, 12, UINT32_MAX) && !f.queries);
        for (DWORD id = 0; id < QUERY_LIMIT9; ++id)
            assert(EVENT9(0x10054,id,8,0x1005b,id,1));
        assert(!EVENT9(0x10054,QUERY_LIMIT9,8) && f.issued == QUERY_LIMIT9);
        for (DWORD id = 0; id < QUERY_LIMIT9; ++id) {
            DWORD n = response_space9(&f, 0, 28);
            assert(n && respond9(&f, out, n) == n && wide(out + 8) == id);
        }
        assert(!f.issued);
        memset(&f, 0, sizeof f);
        f.event_query = f.occlusion_query = TRUE;
        assert(EVENT9(0x30054, 13,9, UINT32_MAX,9, 9,8));
        assert(!EVENT9(0x1005b,13,3) && !EVENT9(0x10054,8,10));
        assert(EVENT9(0x1005b,13,2) && f.counting == 1 && !f.issued);
        f.samples += 51;
        assert(EVENT9(0x1005b,UINT32_MAX,2) && f.counting == 2);
        f.samples += 7;
        assert(EVENT9(0x2005b,13,1, 9,1) && f.counting == 1 && f.issued == 2);
        f.samples += 2;
        assert(EVENT9(0x1005b,UINT32_MAX,1) && !f.counting && f.issued == 3);
        DWORD mixed[] = {0x30058,44, 13,4,58, UINT32_MAX,4,9, 9,4,1};
        assert(respond9(&f, out, 44) == 44 && !memcmp(out, mixed, sizeof mixed));

        // Restart in both the building and issued states. Deleting an
        // active query must drop its contribution to the live count.
        assert(EVENT9(0x1005b,13,2,0x1005b,13,2) && f.counting == 1);
        f.samples += 3;
        assert(EVENT9(0x1005b,13,1,0x1005b,13,2) && !f.issued && f.counting == 1);
        assert(EVENT9(0x1005b,13,1) && respond9(&f, out, 20) == 20 && !wide(out+16));
        assert(EVENT9(0x2005b,13,2,UINT32_MAX,2,0x1005a,13) && f.counting == 1);
        f.samples += 0x100000001ull;
        assert(EVENT9(0x1005b,UINT32_MAX,1) && !f.counting);
        assert(respond9(&f, out, 20) == 20 && wide(out+16) == UINT32_MAX);
        // A UINT64 result, a BOOL and a second UINT64 must not be
        // truncated or assigned the size of the previous response.
        memset(&f, 0, sizeof f);
        f.event_query = f.occlusion_query = TRUE;
        assert(!EVENT9(0x10054, 3,10));
        f.time_query = TRUE;
        assert(!EVENT9(0x10054, 3,13));
        assert(EVENT9(0x40054, 3,10, 5,11, 7,12, 9,9));
        assert(!EVENT9(0x1005b, 3,2) && !EVENT9(0x1005b, 7,2));
        test_time9 = 0xabcdef0123456789ull;
        epoch_time9 = 0x100000004ull;
        assert(EVENT9(0x2005b,5,2, 9,2) && f.counting == 1);
        assert(EVENT9(0x2005b,5,2, 3,1) && f.counting == 1 && f.issued == 1);
        assert(EVENT9(0x2005b,5,1, 7,1) && f.counting == 1 && f.issued == 3);
        DWORD all[] = {0x30058,52, 3,8,0x23456789,0xabcdef01, 5,4,0, 7,8,1000000000,0};
        for (unsigned size = 0; size <= 56; ++size) {
            DWORD need = size >= 52 ? 52 : size >= 44 ? 44 : size >= 32 ? 32 : 0;
            assert(response_space9(&f, 4, size + 4) == need);
            memset(buf, 0xa5, sizeof buf);
            DWORD n = respond9(&f, out, size);
            assert(n == (need ? need : size >= 8 ? 8 : 0) && out[n] == 0xa5);
            if (n == 52) assert(!memcmp(out, all, 52) && !f.issued);
            else if (n) {
                assert(wide(out+n-8) == 87 && wide(out+n-4) == 8);
                if (need) {
                    assert(wide(out+4) == n-8 && !memcmp(out+8, all+2, n-16));
                    assert(wide(out) == (n == 44 ? 0x20058 : 0x10058));
                }
            }
            assert(EVENT9(0x1005b,5,2, 0x3005b,3,1, 5,1, 7,1) && f.issued == 3);
        }
        assert(respond9(&f, out, 32) == 32 && f.issued == 2);
        assert(respond9(&f, out, 28) == 28 && f.issued == 1);
        assert(!response_space9(&f, 4, 27) && response_space9(&f, 4, 28) == 24);
        assert(respond9(&f, out, 24) == 24 && !f.issued && wide(out+16) == 1000000000);
        assert(EVENT9(0x1005b,5,2));
        epoch_time9 += 1ull << 32;
        assert(EVENT9(0x1005b,5,1) && respond9(&f, out, 20) == 20 && wide(out+16) == 1);
        assert(EVENT9(0x1005b,5,2, 0x1005a,5) && f.counting == 1);
        assert(EVENT9(0x1005b,9,1) && !f.counting);
        fail_time9 = TRUE;
        assert(!EVENT9(0x1005b,3,1) && f.issued == 1);
        fail_time9 = FALSE;
        assert(respond9(&f, out, 20) == 20 && wide(out+8) == 9);
#undef EVENT9
    }
    puts("Direct3D 9: unaligned event IDs, reuse, split replies and bounded continuations OK");
}

static Upload9 copies9[RS8_WIDE_LODS];
static RS8AutoMip mip_packet9;
static BOOL fail_generate9;
static BOOL generate_packet9(const RS8AutoMip *q)
{
    mip_packet9 = *q;
    return !fail_generate9;
}
static ND2Rect last_rect9;
static unsigned rect_count9;
static BOOL rectangle9(const ND2Rect *q)
{
    assert(q->size == sizeof *q && (q->version == ND2_RECT_VERSION || q->version == ND2_RECT_DEPTH ||
        q->version == ND2_RECT_FLOAT || q->version == ND2_RECT_TEXTURE ||
        q->version == ND2_RECT_FLOAT_TEXTURE || q->version == ND2_RECT_OPAQUE ||
        q->version == ND2_RECT_OPAQUE_TEXTURE || nd2_rect_yuv(q->version)));
    last_rect9 = *q;
    ++rect_count9;
    return TRUE;
}

static unsigned transfers9;
static BOOL fail_upload9;
static BOOL transfer9(const Upload9 *copy, unsigned levels)
{
    assert(levels && levels <= RS8_WIDE_LODS);
    memcpy(copies9, copy, levels * sizeof(*copy));
    transfers9 = levels;
    return !fail_upload9;
}

static void test_depth_textures9(void)
{
    static Frame f;
    memset(&f, 0, sizeof f);
    f.packet.style.stage = (RS8Stage){.color=2, .color1=2, .alpha=2, .alpha1=2, .u=3, .v=3, .mag=1, .min=1};
    f.tex = 19;
    const unsigned views[] = {0, RS8_SHADOW16, RS8_SHADOW24, RS8_SHADOW24, RS8_SHADOW24,
                              RS8_SHADOW15, RS8_SHADOW32F, RS8_SHADOW24F, RS8_SHADOW32};
    for (unsigned caps = 0; caps < (1u << (SURFACE_D32 + 1)); caps += 2)
        for (unsigned depth = 0; depth <= SURFACE_D32; ++depth)
            assert(depth_sampler9(depth, caps) == (caps & (1u << depth) ? views[depth] : 0));
    assert(!depth_sampler9(0, ~0u) && !depth_sampler9(9, ~0u) && !depth_sampler9(~0u, ~0u));
    assert(!stencil_bits8(SURFACE_D32F) && !stencil_bits8(SURFACE_D32));
    assert(stencil_bits8(SURFACE_D24FS8) == 255);
    assert(depth_bytes8(SURFACE_D32F) == 4 && depth_op8(SURFACE_D32F) == RS8_D24S8);
    assert(depth_bytes8(SURFACE_D24FS8) == 4 && depth_op8(SURFACE_D24FS8) == RS8_D24S8);
    assert(depth_bytes8(SURFACE_D32) == 4 && depth_op8(SURFACE_D32) == RS8_D24S8);
    for (unsigned format = RS8_SHADOW16; format <= RS8_SHADOW32; ++format) {
        RS8Image *tex = replace8(&f, f.tex);
        assert(tex);
        *tex = (RS8Image){.width=4, .height=4, .format=format, .levels=1, .offset={FB_SIZE}, .pitch={16}};
        ++f.shadow_count;
        f.zHandle = f.tex;
        assert(!pixel_images8(&f));
        f.zHandle = 0;
        assert(pixel_images8(&f) && f.extended && f.layers == 1 && f.pixel.maps[0]);
        // A disabled fixed stage can retain the shadow view while the
        // surface is a depth target. Sampling it again must still fail
        // until the target changes. Check both packet selection paths.
        f.packet.style.stage.color = 1;
        assert(texture_ok(&f) && !f.extended && !f.layers && !f.pixel.maps[0]);
        assert(!rs8_active(&f.packet.image) && f.tex == 19);
        f.zHandle = f.tex;
        assert(texture_ok(&f) && !f.extended && !f.layers);
        f.packet.style.stage.color = 2;
        assert(!texture_ok(&f));
        f.zHandle = 0;
        assert(texture_ok(&f) && f.extended && f.layers == 1 && f.pixel.maps[0]);
        forget8(&f, f.tex, FB_SIZE+64);
        assert(f.shadow_count == 1 && tex->levels == 1);
        if (format == RS8_SHADOW16) assert(replace8(&f, f.tex) == tex);
        else forget8(&f, f.tex, FB_SIZE);
        assert(!f.shadow_count && !tex->levels);
    }
    free_pixels8(&f);
    free_pixels8(&f);
    assert(!f.shadow_count);
}

// The display format can differ from the depth element size. Exercise
// both copy directions with a dirty target and padded sample planes.
static void test_depth_blits9(void)
{
    static Frame f;
    enum { C = FB_SIZE, A = 2*FB_SIZE, B = A + 65536, W = 32, H = 24 };
    static const DWORD types[] = {0, 1, 2, 4, 0x21, 9};
    for (unsigned align = 0; align < 4; ++align)
    for (unsigned fmt = SURFACE_D16; fmt <= SURFACE_D24X4S4; ++fmt)
    for (unsigned i = 0; i < sizeof types / sizeof *types; ++i) {
        unsigned step = fmt == SURFACE_D16 ? 2 : 4, n = i ? xpdm_sample_count(types[i]) : 1;
        memset(&f, 0, sizeof f);
        f.d24s8 = f.d24x4s4 = TRUE;
        f.handle = 7;
        f.zHandle = 8;
        f.target.base = C;
        f.target.rgb565 = align & 1;
        f.target.pitch = W*(f.target.rgb565 ? 2 : 4);
        f.target.depth = A;
        f.target.zPitch = W*step + 4;
        f.target.draw.width = W;
        f.target.draw.height = H;
        f.packed_depth = fmt == SURFACE_D16 ? 0 : fmt;
        if (i) f.sampling = (Samples8){types[i], C+65536, H};
        attach_initial8(&f);
        assert(keep_surface8(&f, 9, B, W*step+8, W, H, fmt));
        Surface8 *dst = surface8(&f, 9);
        dst->sample_type = types[i];
        DWORD blit[] = {0x10051, 8,0,0,W,H,0, 9,0,0,W,H,0, 0};
#define DEPTH9() block_send8(&f, blit, sizeof blit, align)
        f.dirty = TRUE;
        f.reload_target = FALSE;
        rect_count9 = stores = 0;
        for (unsigned j = 0; j < sizeof blit; ++j)
            assert(!block_send8(&f, blit, j, align));
        for (unsigned j = 1; j < sizeof blit / sizeof *blit; ++j) {
            blit[j] ^= 1;
            assert(!DEPTH9());
            blit[j] ^= 1;
        }
        f.inside = TRUE;
        assert(!DEPTH9());
        f.inside = FALSE;
        unsigned planes = types[i] == 9 ? 3 : n;
        dst->base = A + planes*H*f.target.zPitch - 4;
        assert(!DEPTH9());
        dst->base = VRAM - planes*H*dst->pitch + 4;
        assert(!DEPTH9());
        dst->base = B;
        dst->depth = fmt == SURFACE_D24S8 ? SURFACE_D24X8 : SURFACE_D24S8;
        assert(!DEPTH9());
        dst->depth = fmt;
        dst->sample_type = i ? 0 : 2;
        assert(!DEPTH9());
        dst->sample_type = types[i];
        assert(!stores && !rect_count9 && f.dirty && !f.reload_target);
        reject_exchange = XPDM_STORE;
        assert(!DEPTH9() && f.dirty && !rect_count9 && !f.reload_target);
        reject_exchange = 0;
        assert(DEPTH9() && !f.dirty && !f.reload_target && stores == 2 && rect_count9 == 1);
        assert(last_rect9.version == ND2_RECT_DEPTH && last_rect9.operation == ND2_RECT_COPY &&
               last_rect9.bits == step*8 && last_rect9.color == n &&
               last_rect9.source.base == A && last_rect9.source.pitch == f.target.zPitch &&
               last_rect9.target.base == B && last_rect9.target.pitch == dst->pitch);
        blit[1] = 9;
        blit[7] = 8;
        f.dirty = TRUE;
        assert(DEPTH9() && !f.dirty && f.reload_target && stores == 3 && rect_count9 == 2);
        assert(last_rect9.target.base == A && last_rect9.source.base == B);
#undef DEPTH9
    }
    stores = rect_count9 = 0;
}

// Windows 2000 sends the same mip as (11,1) on BLT and as
// handle 12 on ColorFill and SetRenderTarget.
static void test_mip_targets9(void)
{
    static Frame f;
    enum { A = 2*FB_SIZE, B = A+0x20000, C = A+0x30000, D = A+0x40000 };
    const DWORD handles[] = {11,12,13};
    for (unsigned align = 0; align < 4; ++align)
    for (unsigned kind = 0; kind < 4; ++kind) {
        memset(&f, 0, sizeof f);
        f.argb = f.fp_targets = TRUE;
        f.target.rgb565 = !kind;
        unsigned format = !kind ? RS8_565 : kind == 1 ? RS8_X8888 : kind == 2 ? RS8_8888 : RS8_ABGR16F;
        unsigned step = !kind ? 2 : kind == 3 ? 8 : 4;
        assert(keep_color9(&f, 2, D, 128*step, 128, 128, format, FALSE));
        assert(keep_color9(&f, 11, A, 128*step, 128, 128, format, FALSE));
        RS8Image im = {.width=128, .height=128, .format=format};
        assert(rs8_append_level(&im,A,128*step));
        assert(rs8_append_level(&im,B,64*step+8));
        assert(rs8_append_level(&im,C,32*step));
        assert(!keep_mip_targets9(&f, 2, &im, handles));
        assert(!keep_mip_targets9(&f, 11, &im, (DWORD[]){2,12,13}));
        assert(!keep_mip_targets9(&f, 11, &im, (DWORD[]){11,12,2}));
        assert(!keep_mip_targets9(&f, 11, &im, (DWORD[]){11,12,12}));
        assert(!keep_mip_targets9(&f, 11, &im, (DWORD[]){11,12,0}));
        RS8Image alias = im;
        alias.offset[2] = B + 16;
        assert(!keep_mip_targets9(&f, 11, &alias, handles));
        assert(f.surfaces == 2 && !surface8(&f,12) && !surface8(&f,13));
        assert(keep_mip_targets9(&f, 11, &im, handles) && f.surfaces == 4);
        assert(surface8(&f,12) == mip_target9(&f,11,1) && surface8(&f,13) == mip_target9(&f,11,2));
        assert(!mip_target9(&f,0,1) && !mip_target9(&f,2,1) && !mip_target9(&f,11,0) &&
               !mip_target9(&f,11,3) && !mip_target9(&f,11,~0u) && !mip_target9(&f,12,1));
        DWORD blt[] = {0x10051, 2,0,0,128,128,0, 11,0,0,64,64,1, 1};
        DWORD fill[] = {0x10052, 13,0,0,32,32,0xff00ff00};
#define MIP9(data) block_send8(&f, data, sizeof data, align)
        rect_count9 = 0;
        assert(MIP9(blt) && last_rect9.target.base == B && last_rect9.target.pitch == 64*step+8 &&
               last_rect9.target.width == 64 && last_rect9.target.height == 64);
        assert(MIP9(fill) && last_rect9.target.base == C && last_rect9.target.width == 32);
        assert(target9(&f, SET_TARGET9, 0, 12) && f.pending_color == 12);
        blt[12] = 2;
        assert(!MIP9(blt) && rect_count9 == 2);
        blt[10] = blt[11] = 32;
        assert(MIP9(blt) && last_rect9.target.base == C);
        blt[12] = 3;
        assert(!MIP9(blt) && rect_count9 == 3);
        // A released sublevel cannot be read through the image table
        // after its handle is reassigned to a different render target.
        RS8Image *image = replace8(&f,11);
        assert(image);
        *image = im;
        DWORD read[] = {0x10051, 11,0,0,64,64,1, 2,0,0,64,64,0,1};
        assert(MIP9(read) && last_rect9.source.base == B);
        rect_count9 = 0;
        release_surface8(&f, 0, 0);
        release_surface8(&f, 11, C);
        assert(f.surfaces == 4);
        release_surface8(&f, 12, B);
        assert(f.surfaces == 3 && !mip_target9(&f,11,1) && !target9(&f, SET_TARGET9, 0, 12));
        assert(keep_color9(&f,12,B,64*step,64,64,format,FALSE));
        assert(!MIP9(read) && !rect_count9);
        read[4] = read[5] = 32;
        read[6] = 2;
        assert(MIP9(read) && last_rect9.source.base == C);
        if (align & 1) release_surface8(&f, 0, A);
        else release_surface8(&f, 11, align & 2 ? A : 0);
        assert(!surface8(&f,11) && !surface8(&f,13) && surface8(&f,12) && f.surfaces == 2);
        assert(!MIP9(fill) && rect_count9 == 1);
        release_surface8(&f, 0, B);
        assert(keep_color9(&f,11,A,128*step,128,128,format,FALSE));
        assert(keep_mip_targets9(&f,11,&im,handles) && f.surfaces == 4);
        assert(keep_color9(&f,11,C,32*step,32,32,format,FALSE));
        assert(f.surfaces == 2 && !surface8(&f,12) && !surface8(&f,13) && !mip_target9(&f,11,2));
        release_surface8(&f, 11, A);
        assert(surface8(&f,11)->base == C);
#undef MIP9
    }
    rect_count9 = 0;
}

// StretchRect names a sublevel of the registered local texture.
// A plain surface and a staging handle with the same dimensions
// are not interchangeable with that texture.
static void test_texture_blits9(void)
{
    static Frame f;
    enum { RT = 2*FB_SIZE, A = RT + 65536, B = A + 32768, C = B + 8192 };
    for (unsigned align = 0; align < 4; ++align)
    for (unsigned color = 0; color < 3; ++color) {
        unsigned step = color ? 4 : 2;
        unsigned format = !color ? RS8_565 : color == 1 ? RS8_X8888 : RS8_8888;
        memset(&f, 0, sizeof f);
        f.argb = TRUE;
        f.target.rgb565 = !color;
        assert(keep_color9(&f, 25, RT, 128*step, 128, 96, format, FALSE));
        RS8Image *tex = replace8(&f, 31);
        assert(tex);
        *tex = (RS8Image){.width=64, .height=48, .format=format};
        assert(rs8_append_level(tex, A, 64*step+8));
        assert(rs8_append_level(tex, B, 32*step+4));
        assert(rs8_append_level(tex, C, 16*step));
        DWORD blit[] = {0x10051, 31,1,2,15,11,0, 25,3,4,115,76,0, 2};
#define TCOPY9() block_send8(&f, blit, sizeof blit, align)
        rect_count9 = 0;
        unsigned count = f.surfaces;
        for (unsigned level = 0; level < 3; ++level) {
            blit[6] = level;
            assert(TCOPY9() && rect_count9 == level+1);
            assert(last_rect9.version == ND2_RECT_VERSION);
            assert(last_rect9.operation == ND2_RECT_LINEAR && last_rect9.bits == step*8);
            assert(last_rect9.source.base == (level == 0 ? A : level == 1 ? B : C));
            assert(last_rect9.source.width == (64u >> level) && last_rect9.source.height == (48u >> level));
            assert(last_rect9.source.pitch == rs8_pitch_at(tex, level));
            assert(last_rect9.source.x == 1 && last_rect9.source.y == 2);
            assert(last_rect9.color == (14u | 9u<<16) && last_rect9.target.base == RT);
            assert(f.surfaces == count && !surface8(&f,31));
        }
        blit[13] = 1;
        assert(TCOPY9() && last_rect9.operation == ND2_RECT_POINT);
        blit[10] = 17;
        blit[11] = 13;
        assert(TCOPY9() && last_rect9.operation == ND2_RECT_COPY);
        rect_count9 = 0;
        blit[6] = 3;
        assert(!TCOPY9());
        blit[6] = ~0u;
        assert(!TCOPY9());
        blit[6] = 2;
        blit[4] = 17;
        assert(!TCOPY9());
        blit[4] = 15;
        blit[12] = 1;
        assert(!TCOPY9());
        blit[12] = 0;
        tex->format = color == 1 ? RS8_8888 : RS8_X8888;
        assert(!TCOPY9());
        f.opaque_blit = TRUE;
        if (color) {
            assert(TCOPY9() && last_rect9.version == ND2_RECT_OPAQUE &&
                   last_rect9.operation == ND2_RECT_COPY && last_rect9.source.base == C);
            rect_count9 = 0;
        } else assert(!TCOPY9());
        f.opaque_blit = FALSE;
        tex->format = format;
        tex->offset[2] = VRAM - 4;
        assert(!TCOPY9());
        tex->offset[2] = C;
        unsigned slot = (unsigned)(tex - f.images);
        f.volume_depth[slot] = 1;
        assert(!TCOPY9());
        f.volume_depth[slot] = 0;
        f.mip_filter[slot] = 1;
        assert(!TCOPY9());
        f.mip_filter[slot] = 0;
        assert(!rect_count9);
        blit[6] = 0;
        *tex = (RS8Image){.width=4096, .height=16, .format=format};
        assert(rs8_append_level(tex, A, 4096*step));
        blit[4] = 4096;
        assert(TCOPY9() && last_rect9.version == ND2_RECT_TEXTURE &&
               last_rect9.source.pitch == 4096*step && last_rect9.operation == ND2_RECT_POINT);
        if (color) {
            tex->format = color == 1 ? RS8_8888 : RS8_X8888;
            assert(!TCOPY9());
            f.opaque_blit = TRUE;
            assert(TCOPY9() && last_rect9.version == ND2_RECT_OPAQUE_TEXTURE &&
                   last_rect9.operation == ND2_RECT_POINT && last_rect9.source.width == 4096);
            f.opaque_blit = FALSE;
            tex->format = format;
        }
        blit[4] = 4097;
        assert(!TCOPY9());
        blit[4] = 15;
        rect_count9 = 0;
        forget8(&f, 31, 0);
        assert(!TCOPY9() && !rect_count9);
#undef TCOPY9
    }
    // Texture sampling, native 565 and high-precision UNORM support
    // alone do not authorize a packed attachment on a 32-bit display.
    memset(&f, 0, sizeof f);
    f.fp_targets = f.unorm_targets = TRUE;
    assert(!keep_color9(&f, 25, RT, 256, 128, 16, RS8_565, FALSE));
    f.offscreen565 = TRUE;
    assert(!keep_color9(&f, 25, RT, 252, 128, 16, RS8_565, FALSE));
    assert(keep_color9(&f, 25, RT, 256, 128, 16, RS8_565, FALSE));
    Surface8 *packed = surface8(&f, 25);
    assert(packed && !packed->alpha && packed->fp == RS8_565 && valid_target9(&f, packed, 0, 0));
    packed->sample_type = 2;
    assert(!valid_target9(&f, packed, 0, 0));
    f.samples565 = TRUE;
    assert(valid_target9(&f, packed, A, 256));
    assert(!valid_target9(&f, packed, RT, 256));
    assert(!valid_target9(&f, packed, A, 252));
    packed->fp = RS8_R16F;
    assert(!valid_target9(&f, packed, A, 256));
    packed->fp = RS8_565;
    f.offscreen565 = FALSE;
    assert(!valid_target9(&f, packed, 0, 0));
    packed->sample_type = 0;
    assert(!valid_target9(&f, packed, 0, 0));
    f.target.rgb565 = f.offscreen565 = TRUE;
    assert(keep_color9(&f, 25, RT, 256, 128, 16, RS8_565, FALSE));
    assert(!surface8(&f, 25)->fp);
    for (unsigned format = RS8_A2B10G10R10; format <= RS8_ABGR32F; ++format) {
        unsigned step = rs8_target_bytes(format);
        memset(&f, 0, sizeof f);
        f.fp_targets = TRUE;
        if (format < RS8_R16F) {
            assert(!keep_color9(&f, 25, RT, 128*step, 128, 16, format, FALSE));
            f.unorm_targets = TRUE;
            assert(!keep_color9(&f, 25, RT, 128*step-4, 128, 16, format, FALSE));
        }
        assert(keep_color9(&f, 25, RT, 128*step, 128, 16, format, FALSE));
        RS8Image *tex = replace8(&f, 31);
        assert(tex);
        *tex = (RS8Image){.width=4096, .height=16, .format=format};
        assert(rs8_append_level(tex, A, 4096*step));
        assert(rs8_append_level(tex, A+4096*16*step, 2048*step));
        DWORD p[] = {0x10051, 31,0,0,2048,8,1, 25,0,0,128,16,0, 2};
        rect_count9 = 0;
        assert(block_send8(&f, p, sizeof p, 0) && rect_count9 == 1);
        assert(last_rect9.version == ND2_RECT_FLOAT_TEXTURE && last_rect9.bits == format &&
               last_rect9.source.base == A+4096*16*step && last_rect9.source.pitch == 2048*step);
        if (format < RS8_R16F) {
            Surface8 *t = surface8(&f, 25);
            assert(t && t->fp == format && !!t->alpha == (format != RS8_G16R16));
            t->sample_type = 2;
            assert(!valid_target9(&f, t, 0, 0));
            t->sample_type = 0;
            f.unorm_targets = FALSE;
            assert(!valid_target9(&f, t, 0, 0));
            assert(!block_send8(&f, p, sizeof p, 0) && rect_count9 == 1);
            f.unorm_targets = TRUE;
        }
        f.fp_targets = FALSE;
        assert(!block_send8(&f, p, sizeof p, 0) && rect_count9 == 1);
    }
}

static void test_blits9(void)
{
    static Frame f;
    enum { VID = 3*FB_SIZE, SYS = 0x00500000 };
    test_depth_textures9();
    test_depth_blits9();
    test_texture_blits9();
    test_mip_targets9();
    DWORD local, other;
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        unsigned step = (a & 1) ? 4 : 2;
        f.dd_local = &local;
        f.handle = 12;
        f.target.base = VID;
        f.target.pitch = 64 * step;
        f.target.rgb565 = step == 2;
        f.target.draw.width = f.target.draw.height = 64;
        attach_initial8(&f);
        assert(keep_surface8(&f, 15, FB_SIZE, 640*step, 640, 480, FALSE));
        assert(keep_surface8(&f, 16, VID+65536, 128, 64, 64, TRUE));
        // The first flip happens with an unrelated small target still bound.
        // The front and back handles alternate after each present.
        assert(flip_registered8(&f, 0, FB_SIZE, 14, 15, 640*step, 640, 480));
        assert(surface8(&f, 14)->base == 0 && surface8(&f, 15)->base == FB_SIZE);
        assert(flip_registered8(&f, FB_SIZE, 0, 15, 14, 640*step, 640, 480));
        assert(surface8(&f, 14)->base == 0 && surface8(&f, 15)->base == FB_SIZE);
        assert(f.target.base == VID && f.target.draw.width == 64 && f.handle == 12);
        surface8(&f, 15)->plain = TRUE;
        assert(!target9(&f, SET_TARGET9, 0, 15) && !select_target8(&f, 15, 0));
        surface8(&f, 15)->plain = FALSE;
        RS8Image image = {.width=47, .height=49, .format=step == 2 ? RS8_565 : RS8_X8888};
        assert(rs8_append_level(&image, SYS, 48*step));
        assert(stage_image9(&local, 11, &image));
        Staging9 *entry = *staged9(&local, 11);
        DWORD fill[] = {0x10052, 12, 4,3,56,58, 0xff87a3db};
        DWORD upload[] = {0x10060, 11, 3,2,44,47,0, 12, 10,7,51,52,0, 0};
        DWORD blit[] = {0x10051, 12, 2,3,62,61,0, 15, 234,30,362,158,0, 2};
#define SEND9(buf) block_send8(&f, buf, sizeof(buf), a)
        for (unsigned n = 0; n < sizeof fill; ++n) assert(!block_send8(&f, fill, n, a));
        for (unsigned n = 0; n < sizeof upload; ++n) assert(!block_send8(&f, upload, n, a));
        for (unsigned n = 0; n < sizeof blit; ++n) assert(!block_send8(&f, blit, n, a));
        f.dirty = TRUE;
        f.reload_target = FALSE;
        reject_exchange = XPDM_STORE;
        assert(!SEND9(fill) && f.dirty && !f.reload_target);
        reject_exchange = 0;
        assert(SEND9(fill) && !f.dirty && f.reload_target);
        assert(last_rect9.operation == ND2_RECT_FILL && last_rect9.bits == 8*step &&
               last_rect9.color == (step == 2 ? 0x851b : 0xff87a3db) && last_rect9.width == 52 &&
               last_rect9.height == 55 && last_rect9.target.base == VID && last_rect9.target.x == 4);
        assert(!SEND9(upload));
        entry->plain = TRUE;
        f.dd_local = &other;
        assert(!SEND9(upload));
        f.dd_local = &local;
        assert(SEND9(upload) && transfers9 == 1);
        assert(copies9[0].source == SYS+(2*48+3)*step && copies9[0].destination == VID+(7*64+10)*step &&
               copies9[0].bytes == 41*step && copies9[0].rows == 45);
        transfers9 = 0;
        assert(SEND9(blit) && last_rect9.operation == ND2_RECT_LINEAR && last_rect9.color == (60 | 58<<16));
        assert(last_rect9.source.x == 2 && last_rect9.source.y == 3 && last_rect9.target.y == 30 &&
               last_rect9.width == 128 && last_rect9.height == 128);
        blit[13] = 1;
        assert(SEND9(blit) && last_rect9.operation == ND2_RECT_POINT);
        blit[10] = 234+60;
        blit[11] = 30+58;
        assert(SEND9(blit) && last_rect9.operation == ND2_RECT_COPY);
        // Resolved pages may flip without their hidden samples. A
        // partial fill must reach the same crop on every sample.
        Surface8 *small = surface8(&f, 12), *large = surface8(&f, 15);
        DWORD n = step == 2 ? 2 : 4;
        DWORD plane = 64*64*step, big = 640*480*step;
        for (unsigned i = 0; i < 2; ++i) {
            small->alpha = !i;
            large->alpha = i;
            f.argb = step == 4;
            assert(!SEND9(blit));
            f.opaque_blit = TRUE;
            if (step == 4) {
                assert(SEND9(blit) && last_rect9.version == ND2_RECT_OPAQUE &&
                       last_rect9.operation == ND2_RECT_COPY);
                blit[10]++;
                blit[13] = 2;
                assert(SEND9(blit) && last_rect9.version == ND2_RECT_OPAQUE &&
                       last_rect9.operation == ND2_RECT_LINEAR);
                blit[10]--;
                blit[13] = 1;
                f.argb = FALSE;
                assert(!SEND9(blit));
            } else assert(!SEND9(blit));
            f.opaque_blit = FALSE;
        }
        small->alpha = large->alpha = FALSE;
        for (unsigned pass = 0; pass < 2; ++pass) {
            if (pass) n = 9;
            unsigned planes = pass ? 3 : n;
            small->sample_type = n;
            small->sample_base = VID + 0x20000;
            large->sample_type = n;
            large->sample_base = VID + 0x80000;
            rect_count9 = 0;
            assert(SEND9(fill) && rect_count9 == 1+planes && last_rect9.target.x == 4 && last_rect9.target.y == 3 &&
                   last_rect9.target.base == small->sample_base + (planes-1)*plane);
            assert(last_rect9.operation == (n == 9 ? ND2_RECT_FILL | ND2_RECT_REPEAT9 : ND2_RECT_FILL));
            assert(!SEND9(upload));
            assert(SEND9(blit) && rect_count9 == 2*(1+planes) &&
                   last_rect9.source.base == small->sample_base + (planes-1)*plane &&
                   last_rect9.target.base == large->sample_base + (planes-1)*big);
            assert(last_rect9.operation == (n == 9 ? ND2_RECT_COPY | ND2_RECT_PAIR9 : ND2_RECT_COPY));
            rect_count9 = 0;
            small->sample_type = 3;
            assert(!SEND9(fill) && !SEND9(blit) && !rect_count9);
            small->sample_type = 0;
            assert(SEND9(blit) && rect_count9 == 1+planes && last_rect9.source.base == small->base);
            assert(last_rect9.operation == (n == 9 ? ND2_RECT_COPY | ND2_RECT_REPEAT9 : ND2_RECT_COPY));
            small->sample_type = n;
            small->sample_base = VID + plane - 4;
            rect_count9 = 0;
            assert(!SEND9(fill) && !rect_count9);
            small->sample_base = VRAM - planes*plane + 4;
            assert(!SEND9(fill) && !rect_count9);
            small->sample_type = small->sample_base = large->sample_type = large->sample_base = 0;
        }
#define REJECT9(buf, i, bad) do { DWORD save = buf[i]; buf[i] = bad; assert(!SEND9(buf)); buf[i] = save; } while (0)
        REJECT9(fill,0,82); REJECT9(fill,0,0x20052); REJECT9(fill,1,16); REJECT9(fill,2,56);
        REJECT9(fill,3,~0u); REJECT9(fill,4,65); REJECT9(upload,1,12); REJECT9(upload,6,1);
        REJECT9(upload,12,1); REJECT9(upload,10,52); REJECT9(upload,13,1);
        REJECT9(blit,1,16); REJECT9(blit,5,65); REJECT9(blit,12,1); REJECT9(blit,13,3);
#undef REJECT9
        entry->image.offset[0] = 0x7ffeff00;
        assert(!SEND9(upload));
        entry->image.width = 640;
        entry->image.levels = 0;
        assert(rs8_append_level(&entry->image, SYS, 640*step));
        assert(SEND9(upload) && copies9[0].in_pitch == 640*step);
        transfers9 = 0;
        if (step == 4) {
            // Equal pitches do not imply equal formats. RGB blits
            // do not convert between XRGB and ARGB.
            f.argb = TRUE;
            assert(keep_color9(&f, 12, VID, 64*step, 64, 64, RS8_8888, FALSE));
            assert(!SEND9(upload) && !transfers9 && !SEND9(blit));
            entry->image.format = RS8_8888;
            assert(SEND9(upload) && transfers9 == 1);
            transfers9 = 0;
            assert(keep_color9(&f, 15, FB_SIZE, 640*step, 640, 480, RS8_8888, TRUE));
            assert(SEND9(blit) && last_rect9.bits == 32);
            assert(keep_color9(&f, 12, VID, 64*step, 64, 64, RS8_X8888, FALSE));
            assert(!SEND9(upload) && !transfers9 && !SEND9(blit));
        }
        // A packed 4:2:2 source stays at two bytes per pixel when
        // drawing to XRGB or ARGB. Preserve odd crop coordinates.
        DWORD video[] = {0x10051, 17, 1,3,61,61,0, 12, 1,1,63,63,0, 2};
        DWORD base = VID + 0x20000;
        assert(!keep_color9(&f, 17, base, 136, 64, 64, ND2_RECT_YUY2, TRUE));
        f.yuv_blit = TRUE;
        assert(!keep_color9(&f, 17, base, 136, 64, 64, ND2_RECT_YUY2, FALSE));
        assert(!keep_color9(&f, 17, base, 136, 63, 64, ND2_RECT_YUY2, TRUE));
        assert(!keep_color9(&f, 17, base, 124, 64, 64, ND2_RECT_YUY2, TRUE));
        assert(!keep_color9(&f, 17, 0, 136, 64, 64, ND2_RECT_YUY2, TRUE));
        assert(!SEND9(video));
        for (unsigned i = 0; i < 2; ++i) {
            DWORD format = i ? ND2_RECT_UYVY : ND2_RECT_YUY2;
            assert(keep_color9(&f, 17, base, 136, 64, 64, format, TRUE));
            assert(!target9(&f, SET_TARGET9, 0, 17) && !select_target8(&f, 17, 0));
            assert(SEND9(video) && last_rect9.version == format && last_rect9.bits == step*8 &&
                   last_rect9.operation == ND2_RECT_LINEAR && last_rect9.source.x == 1 &&
                   last_rect9.source.y == 3 && last_rect9.source.pitch == 136 &&
                   last_rect9.source.base == base && last_rect9.color == (60 | 58<<16));
            video[7] = 15;
            video[13] = 0;
            assert(SEND9(video) && last_rect9.version == format && last_rect9.operation == ND2_RECT_POINT);
            video[7] = 17;
            assert(!SEND9(video));
            video[7] = 12;
            video[13] = 2;
        }
        f.yuv_blit = FALSE;
        assert(!SEND9(video));
        f.yuv_blit = TRUE;
        surface8(&f, 12)->sample_type = 2;
        assert(!SEND9(video));
        surface8(&f, 12)->sample_type = 0;
        assert(keep_color9(&f, 17, VID, 136, 64, 64, ND2_RECT_YUY2, TRUE) && !SEND9(video));
        assert(!keep_color9(&f, 17, base, 136, 65, 64, ND2_RECT_UYVY, TRUE) && !surface8(&f,17));
        assert(keep_color9(&f, 17, base, 136, 64, 64, ND2_RECT_UYVY, TRUE));
        assert(keep_surface8(&f, 17, base, 64*step, 64, 64, FALSE) && !surface8(&f,17)->yuv);
        release_staging9(&local);
        assert(!staged_count9 && !SEND9(upload));
#undef SEND9
    }
}

// Build raw NT5 descriptors independently of the image / mip helpers.
// DXT widths are reported in bytes and heights in rows of 4x4 blocks.
static StoredChain9 byte_chain9(unsigned base, unsigned w, unsigned h, unsigned block)
{
    StoredChain9 chain = {0};
    for (;;) {
        unsigned bytes = block ? ((w+3)/4)*block : w, rows = block ? (h+3)/4 : h;
        unsigned pitch = (bytes+3)&~3u;
        assert(chain.count < RS8_WIDE_LODS);
        chain.level[chain.count++] = (StoredLevel9){base,bytes,rows,pitch};
        if (w == 1 && h == 1) return chain;
        base += pitch*rows + 16;
        w = w > 1 ? w/2 : 1;
        h = h > 1 ? h/2 : 1;
    }
}

static void test_pair_rows9(void)
{
    enum { SYS = 0x100000, VID = FB_SIZE + 256 };
    for (unsigned f = RS8_YUY2; f <= RS8_GRGB; ++f) {
        RS8Image src = {.format=f,.width=5,.height=2,.levels=2,.offset={SYS,SYS+24},.pitch={12,4}};
        RS8Image dst = {.format=f,.width=5,.height=2,.levels=2,.offset={VID,VID+32},.pitch={16,4}};
        Upload9 row;
        assert(rs8_image_layout(&src, SYS, SYS+28, 0) && rs8_image_valid(&dst, VID, VID+36));
        assert(upload_region9(&row,&src,0,&dst,0,(RS8Rect){3,1,5,2},3,1));
        assert(row.source == SYS+16 && row.destination == VID+20 && row.bytes == 8 && row.rows == 1);
        assert(!upload_region9(&row,&src,0,&dst,0,(RS8Rect){3,1,5,2},1,0));
        assert(!upload_region9(&row,&src,0,&dst,0,(RS8Rect){0,0,3,1},2,0));
        assert(!upload_region9(&row,&src,0,&dst,0,(RS8Rect){2,1,5,2},0,0));
        assert(upload_region9(&row,&src,0,&dst,0,(RS8Rect){2,1,5,2},2,0));
        assert(row.source == SYS+16 && row.destination == VID+4 && row.bytes == 8);
        assert(upload_region9(&row,&src,0,&dst,0,(RS8Rect){2,1,4,2},0,0));
        assert(row.source == SYS+16 && row.destination == VID && row.bytes == 4);
        assert(!upload_region9(&row,&src,0,&dst,0,(RS8Rect){0,0,4,2},1,0));
        assert(upload_region9(&row,&src,1,&dst,1,(RS8Rect){0,0,1,1},0,0));
        assert(row.source == SYS+24 && row.destination == VID+32 && row.bytes == 4);
        dst.levels = 1;
        assert(texture_lock_offset9(&dst,3,1,5,2) == VID+22);
        assert(!texture_lock_offset9(&dst,3,1,6,2));
    }
}

// NT5 reports the source without a pixel format. Keep the 65536-byte
// first row and each smaller pitch in bytes until TEXBLT identifies it.
static void test_float_rows9(Staging9 *entry)
{
    test_pair_rows9();
    enum { SYS = 0x100000, VID = FB_SIZE + 256 };
    const unsigned formats[] = {RS8_ABGR16F, RS8_G32R32F, RS8_ABGR32F};
    for (unsigned i = 0; i < sizeof formats/sizeof *formats; ++i) {
        unsigned fmt = formats[i], bytes = i == 2 ? 16 : 8, end = SYS;
        StoredChain9 raw = {0};
        RS8Image src, dst = {.width=4096,.height=2,.format=fmt};
        for (unsigned w = 4096; w; w >>= 1) {
            unsigned rows = w == 4096 ? 2 : 1;
            raw.level[raw.count++] = (StoredLevel9){end,w,rows,w*bytes};
            end += rows*w*bytes;
        }
        staged_rows9(entry,&raw);
        assert(texture_source9(&src,entry,fmt) && src.levels == 13);
        assert(rs8_image_valid(&src,SYS,end) && !rs8_image_valid(&src,SYS,end-1));
        for (unsigned m = 0; m < 13; ++m) {
            assert(rs8_pitch_at(&src,m) == (4096u >> m)*bytes);
            assert(rs8_offset_at(&src,m) == raw.level[m].base);
        }
        assert(rs8_append_level(&dst,VID,4096*bytes));
        Upload9 u;
        assert(upload_region9(&u,&src,0,&dst,0,(RS8Rect){4093,1,4096,2},3,1));
        assert(u.source == SYS+8189*bytes && u.destination == VID+4099*bytes);
        assert(u.bytes == 3*bytes && u.rows == 1 && u.in_pitch == 4096*bytes && u.out_pitch == u.in_pitch);
        assert(texture_lock_offset9(&dst,4095,1,4096,2) == VID+8191*bytes);
        entry->rows[0].pitch++;
        assert(!texture_source9(&src,entry,fmt));
        entry->rows[0].pitch = 4095*bytes;
        assert(texture_source9(&src,entry,fmt) && !rs8_image_valid(&src,SYS,end));
        entry->row_count = 0;
        entry->image = (RS8Image){.width=4096,.height=2};
        assert(rs8_append_level(&entry->image,SYS,16384));
        assert(!texture_source9(&src,entry,fmt));
    }
    puts("Direct3D 9: untyped float mip chains, 32768/65536-byte pitches and partial uploads OK");
}

static void test_block_rows9(Frame *f)
{
    const unsigned sizes[] = {4,8,12,16,20,28,32,128,256,508,512,1024,2048,4096};
    enum { SYS = 0x100000, VID = FB_SIZE + 256, N = sizeof sizes / sizeof *sizes };
    DWORD local = 0;
    RS8Image empty = {0}, image;
    assert(stage_image9(&local,17,&empty));
    Staging9 *entry = *staged9(&local,17);
    test_float_rows9(entry);
    for (unsigned b = 8; b <= 16; b *= 2) {
        DWORD format = b == 8 ? RS8_DXT1 : RS8_DXT5;
        for (unsigned i = 0; i < N; ++i) for (unsigned j = 0; j < N; ++j) {
            unsigned w = sizes[i], h = sizes[j];
            StoredChain9 chain = byte_chain9(SYS,w,h,b);
            staged_rows9(entry,&chain);
            assert(texture_source9(&image,entry,format) && image.width == w && image.height == h);
            assert(rs8_image_valid(&image,0x10000,0x7fff0000u) && image.levels == chain.count);
            assert(staged_mips9(&local,w,h,format) && !staged_mips9(&local,w,h,RS8_L8));
            for (unsigned k = 0; k < chain.count; ++k) {
                assert(rs8_offset_at(&image,k) == chain.level[k].base);
                assert(rs8_pitch_at(&image,k) == chain.level[k].pitch);
            }
            entry->rows[chain.count-1].height++;
            assert(!texture_source9(&image,entry,format));
        }
    }
    StoredChain9 gray = byte_chain9(SYS,8,8,0);
    staged_rows9(entry,&gray);
    assert(texture_source9(&image,entry,RS8_L8) && image.levels == 4);
    assert(!texture_source9(&image,entry,RS8_DXT1));
    const DWORD full[] = {0x10026,18,17, 0,0, 0,0,8,8, 0};
    const DWORD sub[] = {0x10026,18,17, 4,4, 4,4,8,8, 0};
    f->dd_local = &local;
    for (unsigned fmt = RS8_DXT1; fmt <= RS8_DXT5; ++fmt) {
        unsigned b = fmt == RS8_DXT1 ? 8 : 16;
        StoredChain9 rows = byte_chain9(SYS,8,8,b);
        staged_rows9(entry,&rows);
        RS8Image *dest = replace8(f,18);
        *dest = (RS8Image){.width=8,.height=8,.format=fmt,.levels=1,.offset={VID},.pitch={2*b}};
        assert(texture_lock_offset9(dest,4,4,8,8) == VID+3*b);
        assert(!texture_lock_offset9(dest,3,4,8,8) && !texture_lock_offset9(dest,4,4,9,8));
        f->mip_bytes[dest-f->images] = 7*b;
        assert(block_send8(f,full,sizeof full,1) && transfers9 == 4 && dest->levels == 4);
        assert(copies9[3].source == rows.level[3].base && copies9[3].destination == VID+6*b);
        assert(block_send8(f,sub,sizeof sub,2) && transfers9 == 4);
        assert(copies9[0].source == SYS+3*b && copies9[0].destination == VID+3*b);
        assert(copies9[1].bytes == b && copies9[1].rows == 1);
        transfers9 = 0;
        entry->rows[3].base = 0x7fff0000-b+4;
        assert(!block_send8(f,full,sizeof full,0) && !transfers9);
        forget8(f,18,VID);
    }
    assert(stage_image9(&local,17,&empty) && !entry->row_count);
    release_staging9(&local);
    assert(!staged_count9);
    memset(f,0,sizeof *f);
    printf("Direct3D 9: %u compressed chains through 4096x4096, five FOURCC locks and partial uploads OK\n", 2u*N*N);
}

// Exercise repeated ContextCreate without a second CreateSurfaceEx.
// Colliding handles on other DD locals must stay private.
static void test_managed_buffers9(Frame *f)
{
    enum { VB = 10, IB = 266, V = 0x340000, I = 0x450000 };
    DWORD local = 0, other = 0, addr;
    RS8Image tmp, src = {.width=8, .height=8, .levels=1, .offset={V}, .pitch={32}};
    assert(!staged_count9);
    assert(!stage_buffer9(NULL, VB, V, 256) && !stage_buffer9(&local, 0, I, 6));
    assert(stage_buffer9(&local, VB, V, 256) && stage_buffer9(&local, IB, I, 6));
    assert(stage_buffer9(&other, VB, I, 128) && staged_count9 == 3);
    assert(!texture_source9(&tmp, *staged9(&local, VB), RS8_8888));
    assert(!staged_mips9(&local, 8, 8, RS8_8888));
    for (unsigned reset = 0; reset < 3; ++reset) {
        memset(f, 0, sizeof *f);
        f->dd_local = &local;
        restore_buffers9(f);
        assert(f->used == 2 && !f->stream.vb && !f->stream.ib);
        assert(stream_range8(f, VB, 192, 64, &addr) && addr == V + 192);
        assert(stream_range8(f, IB, 2, 4, &addr) && addr == I + 2);
        assert(!stream_range8(f, VB, 193, 64, &addr));
        assert(!stream_range8(f, IB, 2, 5, &addr));
        assert(!stream_range8(f, VB, UINT32_MAX, 1, &addr));
        assert(!binding8(f, 0, VB, 4, &f->packet.image));
        f->stream.vb = VB;
        f->stream.ib = IB;
    }
    // Replacement, invalid mappings and unmap between contexts.
    assert(stage_image9(&local, VB, &src));
    assert(stage_buffer9(&local, IB, 0x7ffefffc, 6));
    memset(f, 0, sizeof *f);
    f->dd_local = &local;
    restore_buffers9(f);
    assert(!f->used && !*staged9(&local, IB));
    assert(texture_source9(&tmp, *staged9(&local, VB), RS8_8888));
    assert(stage_buffer9(&local, VB, V, 256));
    assert(stage_buffer9(&local, VB, 0, 256));
    restore_buffers9(f);
    assert(!f->used && staged_count9 == 1);
    release_staging9(&local);
    f->dd_local = &other;
    restore_buffers9(f);
    assert(f->used == 1 && stream_range8(f, VB, 0, 128, &addr) && addr == I);
    release_staging9(&other);
    memset(f, 0, sizeof *f);
    f->dd_local = &other;
    restore_buffers9(f);
    assert(!f->used && !staged_count9);
    memset(f, 0, sizeof *f);
    puts("Direct3D 9: managed VB/IB across Reset, DD local isolation and handle reuse OK");
}

static void test_upload9(void)
{
    static Frame f;
    test_managed_buffers9(&f);
    test_block_rows9(&f);
    enum { IN = 0x340000, OUT = FB_SIZE + 1024 };
    DWORD local = 0, other = 0;
    RS8Image incoming = {.width=8, .height=8, .levels=4, .offset={IN,IN+512,IN+640,IN+728}, .pitch={36,20,8,4}};
    assert(stage_image9(&local, 10, &incoming) && stage_image9(&other, 10, &incoming));
    assert(staged_count9 == 2);
    RS8Image *source = &(*staged9(&local, 10))->image;
    RS8Image *dest = replace8(&f, 11);
    *dest = (RS8Image){.width=8, .height=8, .format=RS8_8888, .levels=3,
                       .offset={OUT,OUT+1024,OUT+2048}, .pitch={64,32,16}};
    assert(!binding8(&f, 0, 10, 4, &f.packet.image)); // VA overlaps the numeric heap range
#define UP9(...) token8(&f, NULL, (DWORD[]){0x10026, __VA_ARGS__}, 40)
    assert(!UP9(11,10, 0,0, 0,0,8,8, 0));
    f.dd_local = &local;
    release_staging9(&other);
    assert(!*staged9(&other, 10) && staged_count9 == 1);
    assert(UP9(11,10, 3,1, 3,1,7,6, 0) && transfers9 == 3);
    assert(copies9[0].source == IN + 48 && copies9[0].destination == OUT + 76);
    assert(copies9[0].bytes == 16 && copies9[0].rows == 5);
    assert(copies9[1].source == IN + 516 && copies9[1].destination == OUT + 1028);
    assert(copies9[1].bytes == 12 && copies9[1].rows == 3);
    assert(copies9[2].source == IN + 640 && copies9[2].destination == OUT + 2048);
    assert(copies9[2].bytes == 8 && copies9[2].rows == 2);
    transfers9 = 0;
    assert(!UP9(10,11, 0,0, 0,0,8,8, 0) && !UP9(11,10, 1,0, 0,0,8,8, 0));
    assert(!UP9(11,10, 0,0, 0,0,8,9, 0) && !UP9(11,10, 0,0, 0,0,8,8, 1));
    source->format = RS8_565;
    assert(!UP9(11,10, 0,0, 0,0,8,8, 0));
    source->format = RS8_8888;
    source->offset[3] = 0x7fff0000u;
    assert(!UP9(11,10, 0,0, 0,0,8,8, 0) && !transfers9);
    source->offset[3] -= 4;
    dest->width = dest->height = 4;
    assert(UP9(11,10, 0,0, 0,0,8,8, 0) && transfers9 == 3);
    assert(copies9[0].source == IN + 512 && copies9[2].source == 0x7ffefffc);
    assert(copies9[0].bytes == 16 && copies9[2].bytes == 4);
    source->format = dest->format = RS8_DXT1;
    source->pitch[0] = 16;
    source->pitch[1] = source->pitch[3] = 8;
    source->offset[3] -= 4;
    assert(UP9(11,10, 0,0, 0,0,8,8, 0) && transfers9 == 3);
    for (unsigned i = 0; i < 3; ++i) assert(copies9[i].bytes == 8 && copies9[i].rows == 1);
    *source = (RS8Image){.width=11, .height=7, .format=RS8_8888, .levels=4,
                         .offset={IN,IN+512,IN+768,IN+832}, .pitch={48,32,16,4}};
    *dest = (RS8Image){.width=11, .height=7, .format=RS8_8888, .levels=4,
                       .offset={OUT,OUT+1024,OUT+2048,OUT+3072}, .pitch={64,32,16,4}};
    assert(UP9(11,10, 0,0, 0,0,11,7, 0) && transfers9 == 4);
    assert(copies9[1].bytes == 20 && copies9[1].rows == 3);
    assert(copies9[2].bytes == 8 && copies9[2].rows == 1);
    assert(UP9(11,10, 10,6, 10,6,11,7, 0) && transfers9 == 4);
    assert(copies9[1].source == IN+512+80 && copies9[1].destination == OUT+1024+80);
    for (unsigned i = 0; i < 4; ++i) assert(copies9[i].bytes == 4 && copies9[i].rows == 1);
    assert(!UP9(11,10, 10,5, 9,5,11,7, 0));
    assert(!UP9(11,10, 0,0, 0,0,12,7, 0));
    // Full managed chains can be backed by a single local surface.
    // Scope the allocation by DD local and support a reduced SetLOD.
    assert(staged_mips9(&local, 11, 7, RS8_8888) && staged_mips9(&local, 5, 3, RS8_8888));
    assert(!staged_mips9(&other, 11, 7, RS8_8888) && !staged_mips9(&local, 11, 7, RS8_565));
    assert(!staged_mips9(&local, 6, 4, RS8_8888) && !staged_mips9(&local, 1, 1, RS8_8888));
    source->levels = 3;
    assert(!staged_mips9(&local, 11, 7, RS8_8888));
    source->levels = 4;
    *dest = (RS8Image){.width=11, .height=7, .format=RS8_8888, .levels=1,
                       .offset={OUT}, .pitch={48}};
    unsigned slot = (unsigned)(dest - f.images);
    RS8Image layout = *dest;
    unsigned bytes = mip_storage9(&layout);
    assert(bytes == 48*7 + 20*3 + 8 + 4 && layout.levels == 4);
    assert(rs8_image_valid(&layout, OUT, OUT + bytes));
    assert(!rs8_image_valid(&layout, OUT, OUT + bytes - 1));
    assert(UP9(11,10, 0,0, 0,0,11,7, 0) && transfers9 == 1);
    f.mip_bytes[slot] = bytes - 1;
    transfers9 = 0;
    assert(!UP9(11,10, 0,0, 0,0,11,7, 0) && !transfers9 && dest->levels == 1);
    f.mip_bytes[slot] = bytes;
    assert(UP9(11,10, 0,0, 0,0,10,7, 0) && transfers9 == 1 && dest->levels == 1);
    fail_upload9 = TRUE;
    assert(!UP9(11,10, 0,0, 0,0,11,7, 0) && dest->levels == 1);
    fail_upload9 = FALSE;
    assert(binding8(&f, 0, 11, 4, &f.packet.image) && f.packet.image.levels == 1);
    assert(UP9(11,10, 0,0, 0,0,11,7, 0) && transfers9 == 4 && dest->levels == 4);
    assert(binding8(&f, 0, 11, 4, &f.packet.image) && f.packet.image.levels == 4);
    assert(copies9[1].destination == OUT+336 && copies9[3].destination == OUT+bytes-4);
    assert(replace8(&f, 11) == dest && !f.mip_bytes[slot]);
    *dest = (RS8Image){.width=5, .height=3, .format=RS8_8888, .levels=1, .offset={OUT}, .pitch={32}};
    f.mip_bytes[slot] = 32*3 + 8 + 4;
    assert(UP9(11,10, 0,0, 0,0,11,7, 0) && transfers9 == 3 && dest->levels == 3);
    assert(copies9[0].source == IN+512 && copies9[2].source == IN+832);
    layout = (RS8Image){.width=2048, .height=128, .format=RS8_DXT1, .levels=1,
                        .offset={OUT}, .large.pitch={4096}};
    bytes = mip_storage9(&layout);
    assert(layout.levels == 12 && rs8_offset_at(&layout, 11) + 8 == OUT+bytes);
    assert(rs8_image_valid(&layout, OUT, OUT+bytes));
    layout = (RS8Image){.width=4096, .height=4096, .format=RS8_DXT5};
    assert(rs8_append_level(&layout,OUT,16384));
    bytes = mip_storage9(&layout);
    assert(layout.levels == 13 && rs8_offset_at(&layout, 12) + 16 == OUT+bytes);
    assert(rs8_image_valid(&layout, OUT, OUT+bytes) && !rs8_image_valid(&layout, OUT, OUT+bytes-1));
    layout.width = layout.height = 2048;
    assert(!mip_chain9(&layout,2048,2048,RS8_DXT5) && !rs8_image_valid(&layout, OUT, OUT+bytes));
    assert(stage_image9(&local, 10, NULL));
    assert(!UP9(11,10, 0,0, 0,0,8,8, 0) && !staged_count9);
    assert(stage_image9(&local, 10, &incoming));
    memset(&f, 0, sizeof f); // Context reset does not destroy a managed source.
    assert(*staged9(&local, 10));
    release_staging9(NULL);
    assert(!staged_count9 && !*staged9(&local, 10));
#undef UP9
    puts("Direct3D 9: pitched uploads, partial rectangles, matched mip tails and compressed blocks OK");
}

static void test_ps9(void)
{
    static Frame f;
    f.fill = 3;
    vertex_init8(&f);
    register_buffer8(&f, 1, 0x50000, 112);
#define PS9(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), 3)
    assert(PS9(0x10039, 7, 1, 7, 7, 7, 7));
    assert(PS9(0x10049, 0x10104, 0x10050, 0, 1, 0, 28));
    assert(PS9(0x10036, 17, 44, 0xffff0101u, 81, 0xa00f0007, 4, 3, 2, 1,
               1, 0x800f0000, 0xa0e40007, 0xffff));
    assert(PS9(0x10036, 18, 20, 0xffff0101u, 1, 0x800f0000, 0xa0e40007, 0xffff));
    assert(PS9(0x10038, 17, 0x10034, 4, 0, 1) && f.packet.op == RS8_PS_DRAW);
    assert(f.global_ps[7][2] == 7 && f.pixel.constants[7][2] == 2);
    // Only the packet sent to a matching host may use the private mode.
    // State reads, captures and subsequent draws must see the original.
    DWORD token = rs8_glide_tag(4, -1);
    assert(PS9(0x10008, 7, 1, 0x10008, 47, token, 0x10034, 4, 0, 1));
    assert(sent_style.z == 1 && sent_style.bias == token);
    f.glide_depth = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.z == RS8_GLIDE_Z + 4 && sent_style.bias == 65535);
    assert(f.packet.style.z == 1 && f.packet.style.bias == token);
    DWORD swap = rs8_glide_swap(2, 0);
    assert(PS9(0x10008, 47, swap));
    assert(!f.glide_swap && f.packet.style.bias == swap);
    f.glide_timing = TRUE;
    assert(PS9(0x10008, 47, token, 0x10008, 47, swap, 0x10034, 4, 0, 1));
    assert(f.glide_swap == swap && sent_style.z == RS8_GLIDE_Z + 4 && sent_style.bias == 65535);
    assert(f.packet.style.bias == token);
    // Recording and replay cannot arm a swap or disturb a pending one.
    assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, rs8_glide_swap(0, 1), 0x10027, 1, 4, 0));
    assert(f.glide_swap == swap && f.packet.style.bias == token);
    f.glide_swap = 0;
    assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0));
    assert(!f.glide_swap && f.packet.style.bias == token);
    assert(PS9(0x10008, 47, RS8_GLIDE_PAGE_TAG));
    assert(!f.glide_swap && f.packet.style.bias == RS8_GLIDE_PAGE_TAG);
    assert(PS9(0x10008, 47, RS8_GLIDE_PAGE_STEP));
    assert(!f.glide_swap && f.packet.style.bias == RS8_GLIDE_PAGE_STEP);
    f.glide_pages = TRUE;
    assert(PS9(0x10008, 47, token, 0x10008, 47, RS8_GLIDE_PAGE_STEP));
    assert(f.glide_swap == RS8_GLIDE_PAGE_STEP && f.packet.style.bias == token);
    assert(PS9(0x10008, 47, token, 0x10008, 47, RS8_GLIDE_PAGE_TAG | 1));
    assert(f.glide_swap == (RS8_GLIDE_PAGE_TAG | 1) && f.packet.style.bias == token);
    assert(PS9(0x10008, 47, RS8_GLIDE_PAGE_TAG));
    assert(f.glide_swap == RS8_GLIDE_PAGE_TAG && f.packet.style.bias == token);
    f.glide_swap = 0;
#ifdef RS_XPDM_GLIDE_8888
    // The desktop and ordinary XRGB draws are unchanged. Only an
    // explicit request on a matching non-MSAA chain preserves alpha.
    {
        BOOL alpha = f.alpha_target, argb = f.argb, rgb565 = f.target.rgb565;
        f.argb = TRUE;
        f.alpha_target = f.target.rgb565 = FALSE;
        assert(PS9(0x10008, 47, RS8_GLIDE_8888_TAG));
        assert(!f.glide_rgba && !alpha_target8(&f) && f.packet.style.bias == RS8_GLIDE_8888_TAG);
        // Window activation is local to a single copy surface. Never
        // capture it as a state block or grant flip/beam privileges.
        DWORD base = f.target.base, depth = f.target.depth;
        BOOL pages = f.glide_pages, timing = f.glide_timing;
        f.glide_timing = f.glide_pages = FALSE;
        f.target.depth = 0;
        f.target.base = FB_SIZE;
        assert(PS9(0x10008, 47, RS8_GLIDE_WINDOW_TAG) && !f.glide_rgba);
        f.glide_window_base = FB_SIZE + 256;
        assert(PS9(0x10008, 47, RS8_GLIDE_WINDOW_TAG) && !f.glide_rgba);
        f.glide_window_base = FB_SIZE;
        f.sampling.type = 2;
        assert(PS9(0x10008, 47, RS8_GLIDE_WINDOW_TAG) && !f.glide_rgba);
        f.sampling.type = 0;
        assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_WINDOW_TAG, 0x10027, 1, 4, 0));
        assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_rgba);
        assert(PS9(0x10008, 47, token, 0x10008, 47, RS8_GLIDE_WINDOW_TAG));
        assert(f.glide_rgba && alpha_target8(&f) && f.glide_z24 && f.glide_prefog && f.packet.style.bias == token);
        assert(PS9(0x10008, 47, RS8_GLIDE_PAGE_TAG, 0x10008, 47, RS8_GLIDE_8888_TAG));
        assert(!f.glide_pages && !f.glide_timing && !f.glide_swap && target_version8(&f) == XPDM_VERSION);
        f.glide_rgba = f.glide_z24 = f.glide_prefog = FALSE;
        f.glide_window_base = 0;
        f.glide_timing = timing;
        f.glide_pages = pages;
        f.target.base = base;
        f.target.depth = depth;
        f.glide_chain32 = TRUE;
        assert(PS9(0x10008, 47, RS8_GLIDE_SS2A8_TAG) && !f.glide_rgba && !f.glide_samples);
        f.glide_chain2a8 = TRUE;
        assert(PS9(0x10008, 47, RS8_GLIDE_SS4A8_TAG) && !f.glide_rgba && !f.glide_samples);
        f.glide_chain4 = TRUE;
        assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_SS4A8_TAG, 0x10027, 1, 4, 0));
        assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_rgba && !f.glide_samples);
        assert(PS9(0x10008, 47, RS8_GLIDE_SS4A8_TAG) && f.glide_rgba && f.glide_samples == 4);
        assert(PS9(0x10008, 47, RS8_GLIDE_SS2A8_TAG) && f.glide_samples == 4);
        f.glide_rgba = f.glide_samples = f.reload_target = f.glide_chain4 = FALSE;
        assert(PS9(0x10008, 47, RS8_GLIDE_SS8A8_TAG) && !f.glide_rgba && !f.glide_samples);
        f.glide_chain8 = TRUE;
        assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_SS8A8_TAG, 0x10027, 1, 4, 0));
        assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_rgba && !f.glide_samples);
        assert(PS9(0x10008, 47, RS8_GLIDE_SS8A8_TAG) && f.glide_rgba && f.glide_samples == 8);
        assert(PS9(0x10008, 47, RS8_GLIDE_SS4A8_TAG) && f.glide_samples == 8);
        f.glide_rgba = f.glide_samples = f.reload_target = f.glide_chain8 = FALSE;
        f.sampling.type = 2;
        assert(PS9(0x10008, 47, RS8_GLIDE_SS2A8_TAG) && !f.glide_rgba && !f.glide_samples);
        f.sampling.type = 0;
        assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_SS2A8_TAG, 0x10027, 1, 4, 0));
        assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_rgba && !f.glide_samples);
        assert(PS9(0x10008, 47, RS8_GLIDE_SS2A8_TAG) && f.glide_rgba && f.glide_samples &&
               f.reload_target && alpha_target8(&f));
        f.glide_rgba = f.glide_samples = f.reload_target = FALSE;
        f.sampling.type = 2;
        assert(PS9(0x10008, 47, RS8_GLIDE_8888_TAG));
        assert(!f.glide_rgba && !alpha_target8(&f));
        f.sampling.type = 0;
        assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_8888_TAG, 0x10027, 1, 4, 0));
        assert(!f.glide_rgba && !alpha_target8(&f));
        assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0));
        assert(!f.glide_rgba);
        assert(PS9(0x10008, 47, token, 0x10008, 47, RS8_GLIDE_8888_TAG));
        assert(f.glide_rgba && f.packet.style.bias == token && alpha_target8(&f));
        assert(PS9(0x10008, 47, RS8_GLIDE_SS2A8_TAG) && f.glide_rgba && !f.glide_samples);
        f.glide_chain2a8 = FALSE;
        assert(!f.alpha_target && target_version8(&f) == XPDM_VERSION);
        f.glide_front_base = f.target.base;
        f.glide_front = TRUE;
        assert(target_version8(&f) == XPDM_VERSION_FRONT8888);
        f.packed_depth = SURFACE_D24S8;
        assert(target_version8(&f) == XPDM_VERSION_FRONT8888_D24S8);
        f.glide_front = FALSE;
        BOOL packed = f.d24s8, output9 = f.output9;
        DWORD ref = f.stencil_state.reference, blend = f.packet.style.blend, mask = f.color_write;
        f.d24s8 = f.output9 = TRUE;
        DWORD ctl = rs8_glide_control(0x53, 0x350000, 3, 8, 5);
        for (unsigned i = 0; i < 256; ++i) {
            DWORD word = (ctl & ~0xff00u) | (i << 8);
            unsigned x = (i >> 3) & 7, y = i & 7;
            assert(rs8_glide_control_valid(word) ==
                   (i < 192 && x != 2 && x != 3 && y != 2 && y != 3));
        }
        assert(PS9(0x10008, 57, ctl));
        assert(!f.glide_control && f.stencil_state.reference == 0x53);
        f.glide_z24 = TRUE;
        assert(PS9(0x10008, 57, ctl));
        assert(f.glide_control == ctl && f.stencil_state.reference == 0x53);
        assert(PS9(0x10008, 57, ctl | RS8_GLIDE_PREFOG_BIT));
        assert(!f.glide_control && f.stencil_state.reference == 0x53);
        f.glide_prefog = TRUE;
        assert(PS9(0x10008, 57, ctl | RS8_GLIDE_PREFOG_BIT));
        assert(f.glide_control == (ctl | RS8_GLIDE_PREFOG_BIT) && f.stencil_state.reference == 0x53);
        assert(PS9(0x10008, 57, ctl));
        f.glide_prefog = FALSE;
        f.color_write = 15;
        f.packet.style.blend = 1;
        assert(PS9(0x10034, 4, 0, 1));
        assert(sent_style.z == RS8_GLIDE_Z + 4 && sent_style.bias == 0x35ffff);
        assert((f.packed_output.output.channels & ~255u) == rs8_alpha_channels(3, 8, 5));
        assert(f.packet.style.bias == token);
        assert(PS9(0x10008, 57, ctl | 0xc000));
        assert(!f.glide_control && f.stencil_state.reference == 0x53);
        assert(PS9(0x10034, 4, 0, 1));
        assert(sent_style.z == 1 && sent_style.bias == token);
        f.glide_z24 = FALSE;
        f.d24s8 = packed;
        f.output9 = output9;
        f.stencil_state.reference = ref;
        f.packet.style.blend = blend;
        f.color_write = mask;
        f.packed_depth = 0;
        f.glide_front = f.glide_rgba = f.glide_chain32 = FALSE;
        f.argb = argb;
        f.alpha_target = alpha;
        f.target.rgb565 = rgb565;
    }
#endif
    DWORD dithered = rs8_glide_mip_tag(2, -7, 2 | (1 << 2));
    assert(rs8_glide_mip_tag(4, -1, 0) == token && !rs8_glide_selectors(token));
    assert(!rs8_glide_selectors(rs8_glide_mip_tag(5, 0, 1)));
    assert(!rs8_glide_selectors(rs8_glide_mip_tag(1, 0, 3)));
    assert(PS9(0x10008, 47, dithered, 0x10019, 12 << 16, 1, 0x10019, 18 << 16, 1, 0x10034, 4, 0, 1));
    assert(sent_style.z == 1 && sent_style.stage.v == 1);
    f.glide_mips = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.stage.v == (1 | RS8_MIP_DITHER) && sent_style.z == RS8_GLIDE_Z + 2 &&
           sent_style.bias == 65529 && f.packet.style.stage.v == 1 && f.packet.style.bias == dithered);
    // The masked bias carries the matrix alongside the two mipmap
    // selectors. Preserve the exact Windows state on every path.
    BOOL rgb565 = f.target.rgb565;
    DWORD matrix = rs8_glide_dither_tag(dithered, 1);
    f.target.rgb565 = TRUE;
    assert(PS9(0x10008, 26, 1, 0x10008, 47, matrix, 0x10034, 4, 0, 1));
    assert(sent_style.dither == 1 && sent_style.bias == matrix && sent_style.z == 1);
    f.glide_dither = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.dither == RS8_GLIDE_2X2 && sent_style.stage.v == (1 | RS8_MIP_DITHER) &&
           sent_style.z == RS8_GLIDE_Z + 2 && sent_style.bias == 65529);
    assert(f.packet.style.dither == 1 && f.packet.style.bias == matrix && f.packet.style.z == 1);
    // Alpha and depth share the auxiliary plane. Neither a plain
    // D3D8 bias nor an unnegotiated token may redirect a depth write.
    unsigned factors = (3 << 2) | (7 << 6) | 2;
    unsigned base = rs8_glide_dither_tag(rs8_glide_mip_tag(1, 0, 2), 1);
    unsigned aux = rs8_glide_alpha_tag(base, factors);
    assert(aux && rs8_glide_alpha_base(aux) == base && !rs8_glide_alpha_base(matrix));
    assert(!rs8_glide_alpha_tag(matrix, factors) && !rs8_glide_alpha_tag(base, 8 << 6));
    assert(PS9(0x10008, 23, 8, 0x10008, 47, aux, 0x10034, 4, 0, 1));
    assert(sent_style.z == 1 && sent_style.bias == aux && sent_style.dither == 1);
    f.glide_alpha = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.z == RS8_GLIDE_ALPHA && sent_style.bias == factors &&
           sent_style.dither == RS8_GLIDE_2X2 && sent_style.stage.v == (1 | RS8_MIP_DITHER));
    assert(f.packet.style.z == 1 && f.packet.style.bias == aux && f.packet.style.dither == 1);
    f.target.rgb565 = FALSE;
    assert(PS9(0x10034, 4, 0, 1) && sent_style.z == 1 && sent_style.bias == aux);
    f.target.rgb565 = TRUE;
    assert(PS9(0x10008, 23, 4, 0x10034, 4, 0, 1) && sent_style.z == 1 && sent_style.bias == aux);
    assert(PS9(0x10008, 23, 8, 0x10008, 47, aux ^ 0x400, 0x10034, 4, 0, 1));
    assert(sent_style.z == 1 && sent_style.bias == (aux ^ 0x400));
    assert(PS9(0x10008, 23, 4, 0x10008, 47, matrix));
    f.glide_alpha = FALSE;
    f.target.rgb565 = FALSE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.dither == 1 && sent_style.bias == matrix);
    f.target.rgb565 = TRUE;
    assert(PS9(0x10008, 26, 0, 0x10034, 4, 0, 1) && !sent_style.dither && sent_style.bias == matrix);
    assert(PS9(0x10008, 26, RS8_GLIDE_2X2, 0x10008, 47, 2, 0x10034, 4, 0, 1));
    assert(sent_style.dither == 1 && sent_style.bias == 2 && f.packet.style.dither == RS8_GLIDE_2X2);
    assert(!rs8_glide_dither_mode(rs8_glide_dither_tag(2, 2)));
    assert(!rs8_glide_dither_mode(rs8_glide_dither_tag(0, 3)));
    assert(PS9(0x10008, 26, 1, 0x10008, 7, 0, 0x10008, 47, rs8_glide_dither_tag(0, 2), 0x10034, 4, 0, 1));
    assert(sent_style.dither == RS8_GLIDE_4X4 && !sent_style.z && !sent_style.bias);
    // Never accept a pattern from STENCILREF. A feature probe, the
    // owning narrow surface and a complete control are all required.
    unsigned eq565 = RS8_GLIDE_EQ565 | (8 << 2) | (9 << 6) | (2 << 12) | (1 << 14);
    assert(PS9(0x10008, 57, eq565, 0x10034, 4, 0, 1) && sent_style.dither == RS8_GLIDE_4X4);
    f.glide_eq = TRUE;
    assert(PS9(0x10008, 57, eq565, 0x10034, 4, 0, 1) && sent_style.dither == (eq565 | 2048));
    assert(PS9(0x10008, 57, eq565 | 1024, 0x10034, 4, 0, 1) && sent_style.dither == RS8_GLIDE_4X4);
    assert(PS9(0x10008, 57, eq565 | (3<<12), 0x10034, 4, 0, 1) && sent_style.dither == RS8_GLIDE_4X4);
    assert(PS9(0x10008, 57, 0, 0x10034, 4, 0, 1) && sent_style.dither == RS8_GLIDE_4X4);
    f.glide_eq = FALSE;
    // A random BOOL, a 32-bit surface or an old host cannot opt in.
    unsigned tag15 = RS8_GLIDE_1555 | factors;
    assert(PS9(0x10008, 26, tag15, 0x10008, 47, RS8_GLIDE_1555_TAG, 0x10034, 4, 0, 1));
    assert(!f.glide_1555 && sent_style.dither == 1 && sent_style.bias == RS8_GLIDE_1555_TAG);
    f.glide_chain15 = TRUE;
    assert(PS9(0x10008, 47, RS8_GLIDE_1555_TAG) && !f.glide_1555);
    allow_1555 = TRUE;
    f.target.rgb565 = FALSE;
    assert(PS9(0x10008, 47, RS8_GLIDE_1555_TAG) && !f.glide_1555);
    f.target.rgb565 = TRUE;
    assert(PS9(0x10008, 47, RS8_GLIDE_1555_TAG) && f.glide_1555);
    assert(PS9(0x10008, 26, 1, 0x10008, 57, tag15, 0x10008, 47, matrix, 0x10034, 4, 0, 1));
    assert(sent_style.dither == (tag15 | 1024) && f.packet.style.dither == 1);
    assert(PS9(0x10008, 57, RS8_GLIDE_1555 | (9 << 2), 0x10008, 26, 0, 0x10034, 4, 0, 1));
    assert(sent_style.dither == tag15);
    f.glide_eq = TRUE;
    unsigned eq15 = RS8_GLIDE_1555 | (eq565 & 65535);
    assert(PS9(0x10008, 57, eq15, 0x10034, 4, 0, 1) && sent_style.dither == eq15);
    assert(PS9(0x10008, 57, eq565, 0x10034, 4, 0, 1) && sent_style.dither == eq15);
    assert(PS9(0x10008, 57, tag15, 0x10034, 4, 0, 1) && sent_style.dither == tag15);
    f.glide_eq = FALSE;
    f.glide_chain2 = TRUE;
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2_TAG) && !f.glide_samples);
    f.glide_1555 = FALSE;
    assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_SS2_TAG, 0x10027, 1, 4, 0));
    assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_samples);
    f.sampling.type = 2;
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2_TAG) && !f.glide_samples);
    f.sampling.type = 0;
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2_TAG) && f.glide_samples && f.reload_target);
    assert(PS9(0x10008, 47, RS8_GLIDE_1555_TAG) && !f.glide_1555);
    assert(sample_flags8(&f, TRUE) == RS8_AA2);
    f.reload_target = FALSE;
    assert(PS9(0x10008, 26, 0, 0x10008, 47, matrix, 0x10034, 4, 0, 1));
    assert((f.packet.op & RS8_AA) == (RS8_AA2 | (3u << RS8_AA_SHIFT)));
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2A1_TAG) && !f.glide_1555);
    f.glide_samples = FALSE;
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2A1_TAG) && !f.glide_1555 && !f.glide_samples);
    f.glide_chain2a1 = TRUE;
    allow_1555 = FALSE;
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2A1_TAG) && !f.glide_1555 && !f.glide_samples);
    allow_1555 = TRUE;
    assert(PS9(0x10027, 0, 4, 0, 0x10008, 47, RS8_GLIDE_SS2A1_TAG, 0x10027, 1, 4, 0));
    assert(PS9(0x10027, 3, 4, 0, 0x10027, 2, 4, 0) && !f.glide_1555 && !f.glide_samples);
    assert(PS9(0x10008, 47, RS8_GLIDE_SS2A1_TAG) && f.glide_1555 && f.glide_samples && f.reload_target);
    f.reload_target = FALSE;
    assert(PS9(0x10008, 26, 1, 0x10008, 57, tag15, 0x10008, 47, matrix, 0x10034, 4, 0, 1));
    assert(sent_style.dither == (tag15 | 1024) && (f.packet.op & RS8_AA) == (RS8_AA2 | (3u << RS8_AA_SHIFT)));
    assert(PS9(0x10008, 26, 0));
    f.glide_samples = f.glide_1555 = FALSE;
    for (unsigned n = 4; n <= 8; n *= 2) {
        DWORD tag = n == 8 ? RS8_GLIDE_SS8_TAG : RS8_GLIDE_SS4_TAG;
        DWORD a1 = n == 8 ? RS8_GLIDE_SS8A1_TAG : RS8_GLIDE_SS4A1_TAG;
        assert(PS9(0x10008, 47, tag) && !f.glide_samples);
        if (n == 8) f.glide_chain8 = TRUE;
        else f.glide_chain4 = TRUE;
        f.sampling.type = 2;
        assert(PS9(0x10008, 47, tag) && !f.glide_samples);
        f.sampling.type = 0;
        assert(PS9(0x10008, 47, tag) && f.glide_samples == n && f.reload_target);
        for (unsigned i = 0; i < 16; ++i) {
            assert(PS9(0x10008, 162, 0xfffffff0u | i));
            unsigned flags = RS8_AA4 | (i << RS8_AA_SHIFT);
            assert(sample_flags8(&f, TRUE) == flags && sample_flags8(&f, FALSE) == flags);
        }
        f.glide_samples = f.reload_target = FALSE;
        assert(PS9(0x10008, 47, a1) && f.glide_samples == n && f.glide_1555);
        f.glide_samples = f.glide_1555 = f.reload_target = FALSE;
    }
    f.glide_chain8 = FALSE;
    f.sample_mask = ~0u;
    f.reload_target = FALSE;
    f.glide_samples = f.glide_chain2 = f.glide_chain2a1 = f.glide_chain4 = FALSE;
    f.glide_1555 = f.glide_chain15 = allow_1555 = FALSE;
    f.glide_control = 0;
    f.target.rgb565 = rgb565;
    assert(PS9(0x10008, 26, 0, 0x10008, 47, rs8_glide_mip_tag(0, 0, 1), 0x10034, 4, 0, 1));
    assert(!sent_style.z && !sent_style.bias && sent_style.stage.v == (1 | RS8_MIP_FLOOR));
    assert(PS9(0x10008, 7, 1, 0x10019, 18 << 16, 0));
    assert(PS9(0x10008, 47, 7, 0x10034, 4, 0, 1));
    assert(sent_style.z == 1 && sent_style.bias == 7 && sent_style.stage.v == 1);
    assert(PS9(0x10008, 7, 0, 0x10008, 47, 0));
    assert(PS9(0x10039, 7, 1, 8, 8, 8, 8, 0x10034, 4, 0, 1) && f.pixel.constants[7][2] == 2);
    assert(PS9(0x10027, 0, 5, 0, 0x10039, 7, 1, 1, 1, 1, 1, 0x10027, 1, 5, 0));
    assert(PS9(0x10027, 4, 5, 0, 0x10039, 7, 1, 3, 3, 3, 3, 0x10027, 3, 5, 0));
    assert(PS9(0x10038, 18, 0x10034, 4, 0, 1) && f.pixel.constants[7][2] == 8);
    assert(!PS9(0x10036, 19, 20, RS8_PS20, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff));
    assert(!PS9(0x10019, 15, 9));
    f.ps13 = f.ps14 = f.ps20 = TRUE;
    assert(!PS9(0x10036, 28, 20, RS8_PS2X, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff));
    // The private colour word exists only while sending a negotiated
    // ps_1_4 draw. State blocks and ordinary draws keep the DP2 values.
    unsigned old_color = f.packet.style.stage.color;
    unsigned tag = rs8_glide_tmu_tag(0, 0, 0);
    unsigned descriptor = rs8_tmu_word(0x1c67f, 5, 3, 0);
    assert(!f.address_modes && !f.has_border && !f.glide_tmu);
    f.address_modes = TRUE;
    assert(PS9(0x10019, 15 << 16, descriptor, 0x10008, 47, tag));
    assert(PS9(0x10036, 217, 20, RS8_PS14, 1, 0x800f0000, 0xa0e40000, 0xffff));
    assert(PS9(0x10038, 217, 0x10034, 4, 0, 1));
    assert(sent_style.stage.color == old_color && sent_style.bias == tag);
    f.glide_tmu = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.stage.color == descriptor && !sent_style.bias);
    assert(f.packet.style.stage.color == old_color && f.packet.style.bias == tag &&
           f.border[0] == descriptor);
    // Without negotiation, an active fog state and a point size are
    // still just D3D state. A negotiated draw also keeps the TMU word.
    unsigned ft = rs8_glide_fog_tag(2, -5, 0, 1, 2 | RS8_GLIDE_ADD2);
    assert(PS9(0x10049, 0xe4, 0x10008, 28, 1, 0x10008, 47, ft, 0x10034, 4, 0, 1));
    assert(f.packet.op == RS8_PS14_DRAW && sent_style.bias == ft && sent_style.fog == 1);
    f.glide_fog = TRUE;
    assert(PS9(0x10034, 4, 0, 1));
    assert(sent_style.fog == (2 | RS8_GLIDE_ADD2) && !sent_style.z && !sent_style.bias);
    assert(PS9(0x10008, 7, 1, 0x10034, 4, 0, 1));
    assert(f.packet.op == (RS8_PS14_DRAW | RS8_GLIDE_FOG));
    assert(sent_style.fog == (2 | RS8_GLIDE_ADD2) && sent_style.bias == 65531 &&
           sent_style.z == RS8_GLIDE_Z + 2 && sent_style.stage.color == descriptor);
#ifdef RS_XPDM_GLIDE_8888
    {
        Frame previous = f;
        f.glide_chain32 = f.glide_rgba = f.glide_z24 = f.glide_prefog = TRUE;
        f.output9 = f.argb = TRUE;
        f.target.rgb565 = FALSE;
        f.color_write = 7;
        DWORD c = rs8_glide_control(0x5a, 0x2a0000, 1, 2, 1);
        assert(PS9(0x10008, 27, 1, 0x10008, 19, 2, 0x10008, 20, 3, 0x10008, 57, c | RS8_GLIDE_PREFOG_BIT));
        assert(PS9(0x10034, 4, 0, 1));
        assert(sent_style.fog == (2 | RS8_GLIDE_ADD2 | RS8_FOG_PREFOG));
        assert(sent_style.destination == 3 && f.packet.style.fog == 1 &&
               (f.packet.op & (RS8_OUTPUT9 | RS8_ARGB)) == (RS8_OUTPUT9 | RS8_ARGB));
        assert(PS9(0x10008, 20, 2, 0x10034, 4, 0, 1));
        assert(sent_style.fog == (2 | RS8_GLIDE_ADD2));
        assert(PS9(0x10008, 20, 3, 0x10008, 57, c, 0x10034, 4, 0, 1));
        assert(sent_style.fog == (2 | RS8_GLIDE_ADD2));
        f = previous;
    }
#endif
    f.target.rgb565 = TRUE;
    for (unsigned i = 1; i <= 2; ++i) {
        DWORD packed = rs8_glide_dither_tag(ft, i);
        assert(PS9(0x10008, 26, 1, 0x10008, 47, packed, 0x10034, 4, 0, 1));
        assert(sent_style.dither == (i == 1 ? RS8_GLIDE_2X2 : RS8_GLIDE_4X4));
        assert(sent_style.fog == (2 | RS8_GLIDE_ADD2) && sent_style.bias == 65531 &&
               sent_style.z == RS8_GLIDE_Z + 2 && sent_style.stage.color == descriptor);
        assert(f.packet.style.dither == 1 && f.packet.style.bias == packed);
    }
    f.target.rgb565 = rgb565;
    assert(PS9(0x10008, 26, 0, 0x10008, 47, ft));
    assert(f.packet.style.fog == 1 && f.packet.style.bias == ft &&
           f.packet.style.stage.color == old_color && !f.packet.fog_table);
    assert(PS9(0x10049, 0x10104, 0x10034, 4, 0, 1));
    assert(f.packet.op == RS8_PS14_DRAW && sent_style.fog == 1 && sent_style.bias == ft);
    // Windows 2000 software VP sends WINFO even when the projection
    // remains at identity in the driver. State blocks must neither
    // retain a transient command address nor leak the active W range.
    assert(PS9(0x10008, 35, 2, 0x1001d, 0, 0x3f800000) && !f.fog_mode && !f.w_fog);
    f.table_fog = TRUE;
    assert(!PS9(0x10008, 35, 4) && !f.fog_mode);
    assert(!PS9(0x1001d, 0) && !f.w_fog);
    assert(PS9(0x10027, 0, 24, 0, 0x10008, 35, 3, 0x1001d, 0, 0x3f800000, 0x10027, 1, 24, 0));
    assert(!f.fog_mode && !f.w_fog);
    assert(PS9(0x10027, 3, 24, 0, 0x10034, 4, 0, 1));
    assert(f.fog_mode == 3 && f.w_fog && f.packet.op == (RS8_PS14_DRAW | RS8_TABLE_FOG));
    assert(sent_style.fog && f.packet.style.fog == 1 && f.packet.style.bias == ft);
    // The WGL adapter can reuse the existing DP2 W-fog command with
    // a Glide Z token. State blocks still contain the original values.
    unsigned eye_tag = rs8_glide_tmu_tag(1, -5, 0);
    assert(PS9(0x10008, 47, eye_tag, 0x10034, 4, 0, 1));
    assert(f.packet.op == (RS8_PS14_DRAW | RS8_TABLE_FOG));
    assert(sent_style.z == RS8_GLIDE_Z + 1 && sent_style.bias == 65531 && sent_style.fog);
    assert(sent_style.stage.color == descriptor && f.packet.style.stage.color == old_color);
    assert(f.packet.style.z == 1 && f.packet.style.bias == eye_tag && f.packet.style.fog == 1);
    assert(PS9(0x10008, 47, ft));
    assert(PS9(0x1001d, 0x3f800000, 0x3f800000, 0x10008, 28, 0, 0x10034, 4, 0, 1));
    assert(!f.w_fog && f.packet.op == RS8_PS14_DRAW && !sent_style.fog);
    assert(PS9(0x10027, 3, 24, 0, 0x10027, 4, 24, 0) && f.w_fog);
    assert(PS9(0x10024, 0x80000003, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0) && !f.w_fog);
    assert(PS9(0x10008, 35, 0));
    f.table_fog = FALSE;
    assert(PS9(0x10008, 7, 0, 0x10008, 28, 0, 0x10008, 47, tag));
    f.glide_fog = FALSE;
    assert(PS9(0x10038, 18, 0x10034, 4, 0, 1));
    assert(sent_style.stage.color == old_color && sent_style.bias == tag);
    assert(PS9(0x10037, 217, 0x10019, 15 << 16, 0, 0x10008, 47, 0));
    // has_border is sticky. Reset it with the mock device features
    // before the independent D3D9 border capability test below.
    assert(f.has_border && !f.border[0]);
    f.has_border = f.address_modes = f.glide_tmu = FALSE;
    DWORD multi[] = {0x10036, 219, 44, RS8_PS20, 0x02000001, 0x800f0000, 0xa0e40000,
                     0x02000001, 0x800f0800, 0x80e40000, 0x02000001, 0x800f0801, 0x80e40000, 0xffff};
    assert(!block_send8(&f, multi, sizeof multi, 1));
    f.mrt = TRUE;
    assert(block_send8(&f, multi, sizeof multi, 1) && PS9(0x10037, 219));
    assert(!PS9(0x10039, 31, 2, 1, 2, 3, 4, 5, 6, 7, 8));
    assert(!PS9(0x10036, 19, 28, RS8_PS20, 0x05000051, 0xa00f001f, 1, 2, 3, 0xffff));
    assert(!PS9(0x10036, 19, 20, RS8_PS20, 0x0004fffe, 0x800f0800, 0xa0e40000, 0xffff));
    assert(PS9(0x10036, 19, 92, RS8_PS20, 0x0001fffe, 0x0000ffff,
               0x0200001f, 0x80000000, 0xb00f0007, 0x0200001f, 0x90000000, 0xa00f080f,
               0x05000051, 0xa00f001f, 9, 8, 7, 6,
               0x03000042, 0x800f000b, 0xb0e40007, 0xa0e4080f,
               0x02000001, 0x800f0800, 0x80e4000b, 0xffff));
    assert(PS9(0x10038, 19) && f.active_ps->ps20 && f.active_ps->samples == 0x8000);
    assert(!PS9(0x10034, 4, 0, 1));
    assert(!PS9(0x10019, 16, 9));
    RS8Image *im = replace8(&f, 9);
    *im = (RS8Image){1,1,RS8_565,1,.offset={FB_SIZE},.pitch={4}};
    assert(PS9(0x10039, 31, 1, 1, 2, 3, 4, 0x10019, 15, 9));
    assert(PS9(0x10027, 0, 6, 0, 0x10039, 31, 1, 7, 6, 5, 4, 0x10019, 15 | (18 << 16), 2,
               0x10027, 1, 6, 0));
    assert(f.global_ps[31][0] == 1 && PS9(0x10027, 3, 6, 0));
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == RS8_PS20_DRAW && f.binding.layers == 8);
    RS8PS20Code *page = &((PixelFunction20 *)f.active_ps)->page;
    assert(page->size == 13 && page->stages[7].coord == 7 && page->stages[15].mip == 3);
    assert(f.pixel.program == address8(page) && page->maps[15] == address8(im));
    assert(page->constants[31][0] == 9 && f.global_ps[31][0] == 7);
    assert(PS9(0x10019, (15 << 16) | 15, 0xffffffffu) && !f.has_border);
    f.address_modes = TRUE;
    assert(!PS9(0x10019, (13 << 16) | 15, 0x10004u));
    assert(PS9(0x10019, (13 << 16) | 15, 4, 0x10019, (14 << 16) | 15, 5,
               0x10019, (15 << 16) | 15, 0x98675432u, 0x10034, 4, 0, 1));
    assert(page->stages[15].u == 0x54320004u && page->stages[15].v == 0x98670005u);
    assert(PS9(0x10019, (29 << 16) | 15, 1, 0x10008, 194, 1) && !f.has_srgb && !f.srgb_write);
    f.srgb = TRUE;
    assert(!PS9(0x10019, 13 << 16, 1 | RS8_SRGB_READ));
    assert(!PS9(0x10019, 14 << 16, 4 | RS8_SRGB_CHANNELS_V));
    f.srgb_channels = TRUE;
    assert(PS9(0x10019, (29 << 16) | 15, 1, 0x10034, 4, 0, 1));
    assert(page->stages[15].u == 0x54320104u && page->stages[15].v == 0x98670805u);
    assert(PS9(0x10019, (29 << 16) | 15, 0, 0x10034, 4, 0, 1));
    assert(page->stages[15].u == 0x54320004u && page->stages[15].v == 0x98670005u);
    f.srgb_channels = FALSE;
    assert(PS9(0x10027, 0, 8, 0, 0x10019, (29 << 16) | 15, 1, 0x10008, 194, 1, 0x10027, 1, 8, 0));
    assert(PS9(0x10027, 3, 8, 0, 0x10034, 4, 0, 1));
    assert(page->stages[15].u == 0x54320104u && f.srgb_write && (f.packet.op & RS8_SRGB_WRITE));
    // An old host ignores the new states. With the capability present
    // retain the last two mantissa bits even on sampler 15 with a border.
    assert(PS9(0x10019, 19 << 16, 0x3f000000, 0x10019, (20 << 16) | 15, 7) && !f.has_lod);
    f.sampler_lod = TRUE;
    assert(!PS9(0x10019, 19 << 16, 0x7fc00000));
    assert(!PS9(0x10019, (19 << 16) | 15, 0xff800000));
    assert(!PS9(0x10019, 18 << 16, 0x40000001));
    assert(PS9(0x10027, 0, 9, 0, 0x10019, 19 << 16, 0x40123456,
               0x10019, (19 << 16) | 15, 0xbf800003, 0x10027, 1, 9, 0));
    assert(!f.lod_bias[0] && !f.lod_bias[15]);
    assert(PS9(0x10019, (20 << 16) | 15, ~0u, 0x10027, 3, 9, 0, 0x10034, 4, 0, 1));
    assert(rs8_bias_word(page->stages[0].u, page->stages[0].mip) == 0x40123456);
    assert(page->stages[15].u == 0x5432df04u && page->stages[15].v == 0x98670005u);
    assert(page->stages[15].mip == 0xbf800003 && rs8_max_mip(page->stages[15].u) == 11);
    assert(PS9(0x10019, 19 << 16, 0, 0x10019, (19 << 16) | 15, 0,
               0x10019, (20 << 16) | 15, 0, 0x10027, 2, 9, 0, 0x10034, 4, 0, 1));
    assert(page->stages[15].mip == 3 && page->stages[15].u == 0x54320104u);
    // Record maximum anisotropy separately from MIN. Replaying it on
    // point sampling must leave point sampling unchanged.
    assert(PS9(0x10019, (21 << 16) | 15, 8, 0x10019, (17 << 16) | 15, 3,
               0x10034, 4, 0, 1));
    assert(!f.max_aniso[15] && page->stages[15].min == 2);
    f.anisotropy = 8;
    assert(!PS9(0x10019, (17 << 16) | 15, 4));
    assert(PS9(0x10027, 0, 10, 0, 0x10019, 21 << 16, 4, 0x10019, (21 << 16) | 15, ~0u,
               0x10027, 1, 10, 0));
    assert(!f.max_aniso[0] && !f.max_aniso[15]);
    assert(PS9(0x10019, 17 << 16, 3, 0x10019, (17 << 16) | 15, 1,
               0x10027, 3, 10, 0, 0x10034, 4, 0, 1));
    assert(page->stages[0].min == 6 && page->stages[15].min == 1);
    assert(PS9(0x10019, (17 << 16) | 15, 3, 0x10019, 21 << 16, 1, 0x10034, 4, 0, 1));
    assert(page->stages[0].min == 3 && page->stages[15].min == 10);
    assert(f.max_aniso[15] == 8);
    f.anisotropy = 16;
    assert(PS9(0x10019, (21 << 16) | 15, 13, 0x10034, 4, 0, 1));
    assert(page->stages[15].min == 15);
    assert(PS9(0x10019, (21 << 16) | 15, ~0u, 0x10034, 4, 0, 1));
    assert(f.max_aniso[15] == 16 && page->stages[15].min == RS8_MIN_LIMIT);
    assert(PS9(0x10019, 17 << 16, 1, 0x10019, (17 << 16) | 15, 1,
               0x10027, 2, 10, 0, 0x10034, 4, 0, 1));
    assert(PS9(0x2a, 1, 0x40800000, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_SRGB_WRITE));
    assert(PS9(0x2a, 2, 0, 0, 0) && f.packet.op == RS8_CLEAR);
    assert(PS9(0x10019, (29 << 16) | 15, 0, 0x10008, 194, 0, 0x10027, 2, 8, 0, 0x10034, 4, 0, 1));
    assert(page->stages[15].u == 0x54320004u && !(f.packet.op & RS8_SRGB_WRITE));
    // Capture only U at the first sampler after it has already carried
    // a border. Replaying it must use the current colour, not the old one.
    assert(PS9(0x10019, 13 << 16, 4, 0x10019, 14 << 16, 1, 0x10019, 15 << 16, 0x11223344u, 0x10034, 4, 0, 1));
    assert(f.packet.style.stage.u == 0x33440004u && f.packet.style.stage.v == 0x11220001u);
    assert(PS9(0x10027, 0, 7, 0, 0x10019, 13 << 16, 2, 0x10027, 1, 7, 0,
               0x10027, 4, 7, 0, 0x10019, 13 << 16, 1, 0x10034, 4, 0, 1));
    assert(f.packet.style.stage.u == 1 && f.packet.style.stage.v == 1);
    assert(PS9(0x10019, 15 << 16, 0xa0b0c0d0u, 0x10027, 3, 7, 0, 0x10034, 4, 0, 1));
    assert(f.packet.style.stage.u == 0xc0d00004u && f.packet.style.stage.v == 0xa0b00001u);
    assert(PS9(0x10019, 12 << 16, 1, 0x10019, (12 << 16) | 15, 1, 0x10027, 2, 7, 0));
    assert(!PS9(0x10036, 19, 20, RS8_PS20, 0x02000001, 0x800f0800, 0xa0e40020, 0xffff));
    assert(f.active_ps && f.active_ps->handle == 19);
    assert(PS9(0x10037, 19) && !f.active_ps);
    assert(PS9(0x10038, 18, 0x10034, 4, 0, 1) && f.packet.op == RS8_PS_DRAW);
    // Earlier hosts must never see a new modifier. The same color
    // channel state must also survive a recorded block and a clear.
    assert(PS9(0x10008, 168, 0, 0x10008, 171, 2));
    assert(f.color_write == 15 && f.blend_op == 1);
    f.output_ops = TRUE;
    assert(!PS9(0x10008, 171, 0) && !PS9(0x10008, 171, 6));
    assert(PS9(0x10027, 0, 7, 0, 0x10008, 168, 0xf1, 0x10008, 171, 3, 0x10027, 1, 7, 0));
    assert(f.color_write == 15 && f.blend_op == 1);
    assert(PS9(0x10027, 3, 7, 0, 0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT));
    assert(f.packet.output == 0x31);
    assert(PS9(0x2a, 3, 0, 0x3f800000, 0) && f.packet.op == RS8_CLEAR && f.packet.clear_z == 0x3f800000);
    assert(PS9(0x10034, 4, 0, 1) && f.packet.output == 0x31);
    assert(PS9(0x10008, 175, 0x3f800000, 0x10008, 195, 0xbf800000, 0x10008, 193, 0));
    assert(!f.output_state.slope && !f.output_state.bias && f.output_state.factor == UINT32_MAX);
    f.output9 = TRUE;
    assert(!PS9(0x10008, 175, 0xff800000) && !PS9(0x10008, 195, 0x7fc00000));
    assert(PS9(0x10027, 0, 9, 0, 0x10008, 175, 0xc0000000, 0x10008, 195, 0x3e000000,
               0x10008, 193, 0xff334455, 0x10027, 1, 9, 0));
    assert(!f.output_state.bias && !f.output_state.slope);
    assert(PS9(0x10027, 3, 9, 0, 0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9));
    assert(f.packet.output == address8(&f.output_state) && f.output_state.channels == 0x31);
    assert(f.output_state.bias == 0x3e000000 && f.output_state.slope == 0xc0000000 &&
           f.output_state.factor == 0xff334455);
    assert(PS9(0x10008, 195, 0, 0x10008, 175, 0, 0x10008, 27, 1, 0x10008, 19, 14, 0x10034, 4, 0, 1));
    assert(f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9));
    assert(PS9(0x10008, 19, 2, 0x10008, 27, 0));
    assert(PS9(0x10008, 168, 15, 0x10034, 4, 0, 1) && f.packet.op == RS8_PS_DRAW);
    f.alpha_target = TRUE;
    assert(PS9(0x10008, 168, 7, 0x10034, 4, 0, 1));
    assert(f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT | RS8_ARGB) && (f.packet.output & 15) == 7);
    assert(PS9(0x10008, 168, 15, 0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_ARGB));
    assert(PS9(0x10008, 206, 1, 0x10008, 207, 5, 0x10008, 208, 7, 0x10008, 209, 2));
    assert(!f.separate_alpha && f.alpha_op == 1 && f.alpha_source == 2 && f.alpha_dest == 1);
    f.alpha_blend = TRUE;
    assert(!PS9(0x10008, 207, 0) && !PS9(0x10008, 207, 13) && !PS9(0x10008, 208, 16));
    assert(!PS9(0x10008, 209, 6) && !PS9(0x10008, 209, 0));
    assert(PS9(0x10027, 0, 11, 0, 0x10008, 206, 1, 0x10008, 207, 14, 0x10008, 208, 2,
               0x10008, 209, 3, 0x10027, 1, 11, 0));
    assert(!f.separate_alpha && f.alpha_op == 1);
    assert(PS9(0x10027, 3, 11, 0, 0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_ARGB));
    assert(PS9(0x10008, 27, 1, 0x10034, 4, 0, 1));
    assert(f.packet.op == (RS8_PS_DRAW | RS8_ARGB | RS8_OUTPUT9) && f.output_state.channels == 0x2e33f);
    assert(PS9(0x10008, 168, 7, 0x10034, 4, 0, 1) && f.packet.output == 0x37);
    assert(PS9(0x10008, 168, 15));
    f.alpha_target = FALSE;
    assert(PS9(0x10008, 27, 1, 0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT));
    assert(!PS9(0x2a, 4, 0, 0, 0));
    assert(PS9(0x10008, 52, 1) && !PS9(0x10034, 4, 0, 1));
    assert(PS9(0x10008, 52, 0, 0x10008, 57, 23) && !f.stencil_state.reference);
    f.d24s8 = TRUE;
    for (unsigned i = 53; i <= 56; ++i) {
        assert(!PS9(0x10008, i, 0) && !PS9(0x10008, i, 9));
    }
    assert(PS9(0x10027, 0, 10, 0, 0x10008, 52, 1, 0x10008, 53, 2, 0x10008, 54, 3,
               0x10008, 55, 4, 0x10008, 56, 5, 0x10008, 57, 0x1a7, 0x10008, 58, 0xff3f,
               0x10008, 59, 0xfffffff0, 0x10027, 1, 10, 0));
    assert(!f.stencil && f.stencil_state.func == 8 && f.stencil_state.write_mask == 255);
    f.d24fs8 = TRUE;
    f.packed_depth = SURFACE_D24FS8;
    assert(PS9(0x10008, 52, 1, 0x10034, 4, 0, 1));
    assert(f.packed_output.depth.func && f.packed_output.depth.write_mask == 255);
    assert(PS9(0x10008, 52, 0));
    f.d32 = TRUE;
    f.packed_depth = SURFACE_D32;
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9 | RS8_D24S8));
    assert(!f.packed_output.depth.func);
    assert(!PS9(0x2a, 4, 0, 0, 0));
    assert(PS9(0x10008, 52, 1) && !PS9(0x10034, 4, 0, 1));
    assert(PS9(0x10008, 52, 0));
    f.d32f = TRUE;
    f.packed_depth = SURFACE_D32F;
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9 | RS8_D24S8));
    assert(!f.packed_output.depth.func);
    assert(!PS9(0x2a, 4, 0, 0, 0));
    assert(PS9(0x10008, 52, 1) && !PS9(0x10034, 4, 0, 1));
    assert(PS9(0x10008, 52, 0));
    f.packed_depth = SURFACE_D24X8;
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9 | RS8_D24S8));
    assert(!f.packed_output.depth.func && f.packed_output.depth.d24s8 == 1);
    assert(PS9(0x10008, 52, 1) && !PS9(0x10034, 4, 0, 1));
    assert(PS9(0x10008, 52, 0));
    f.packed_depth = SURFACE_D24S8;
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9 | RS8_D24S8));
    assert(f.packet.output == address8(&f.packed_output) && !f.packed_output.depth.func);
    assert(PS9(0x10027, 3, 10, 0, 0x2a, 7, 0, 0x3f800000, 0x123));
    assert(f.packet.op == (RS8_CLEAR | RS8_D24S8) && f.packet.clear_stencil == 0x23);
#ifdef RS_XPDM_GLIDE_8888
    assert(f.packet.clear == 7); // A D3D clear ignores the current stencil mask.
    f.glide_chain32 = f.glide_rgba = TRUE;
    assert(PS9(0x10008, 168, 9, 0x2a, 7, 0, 0x3f800000, 0x123));
    assert(f.packet.op == (RS8_CLEAR | RS8_ARGB | RS8_D24S8));
    assert(f.packet.clear == rs8_glide_clear(7, 9, 0xf0));
    assert(PS9(0x10008, 168, 15));
    f.glide_chain32 = f.glide_rgba = FALSE;
#endif
    assert(PS9(0x10034, 4, 0, 1) && f.stencil);
    RS8Depth9 ds = {1, 5, 2, 3, 4, 0xa7, 0x3f, 0xf0};
    assert(!memcmp(&ds, &f.packed_output.depth, sizeof ds) && f.packed_output.output.channels == 0x3f);
    f.alpha_target = TRUE;
    assert(PS9(0x10034, 4, 0, 1) && f.packet.op == (RS8_PS_DRAW | RS8_OUTPUT9 | RS8_D24S8 | RS8_ARGB));
    assert(f.packed_output.output.channels == 0x2e33f && !memcmp(&ds, &f.packed_output.depth, sizeof ds));
    assert(PS9(0x10008, 206, 0, 0x10034, 4, 0, 1) && f.packed_output.output.channels == 0x3f);
    assert(PS9(0x10008, 185, 1, 0x10008, 188, 6) && !f.two_sided_enabled && f.ccw_pass == 1);
    f.two_sided = TRUE;
    for (unsigned i = 186; i <= 189; ++i)
        assert(!PS9(0x10008, i, 0) && !PS9(0x10008, i, 9));
    assert(PS9(0x10008, 185, 1, 0x10034, 4, 0, 1));
    assert(f.packed_output.depth.d24s8 == 0x11181);
    assert(PS9(0x10027, 0, 12, 0, 0x10008, 186, 4, 0x10008, 187, 6,
               0x10008, 188, 7, 0x10008, 189, 2, 0x10027, 1, 12, 0));
    assert(f.ccw_func == 8 && f.ccw_zfail == 1);
    assert(PS9(0x10027, 3, 12, 0, 0x10034, 4, 0, 1));
    ds.d24s8 = 0x76421;
    assert(!memcmp(&ds, &f.packed_output.depth, sizeof ds));
#ifdef RS_XPDM_STENCIL4
    f.d24x4s4 = TRUE;
    f.packed_depth = SURFACE_D24X4S4;
    assert(PS9(0x2a, 4, 0, 0, 0x123) && f.packet.clear == 4 && f.packet.clear_stencil == 3);
    assert(PS9(0x10034, 4, 0, 1));
    RS8Depth9 four = {0x76421, 5, 2, 3, 4, 7, 15, RS8_STENCIL4};
    assert(!memcmp(&four, &f.packed_output.depth, sizeof four));
    f.d15s1 = TRUE;
    f.packed_depth = SURFACE_D15S1;
    assert(PS9(0x2a, 4, 0, 0, 0x123) && f.packet.clear_stencil == 1);
    assert((f.packet.op & (RS8_D24S8 | RS8_D15S1)) == RS8_D15S1);
    assert(PS9(0x10034, 4, 0, 1));
    assert((f.packet.op & (RS8_D24S8 | RS8_D15S1)) == RS8_D15S1);
    RS8Depth9 one = {0x76421, 5, 2, 3, 4, 1, 1, 0};
    assert(!memcmp(&one, &f.packed_output.depth, sizeof one));
    f.packed_depth = SURFACE_D24S8;
    assert(PS9(0x10034, 4, 0, 1) && !memcmp(&ds, &f.packed_output.depth, sizeof ds));
#endif
    assert(PS9(0x10008, 52, 0, 0x10034, 4, 0, 1));
    assert(f.packed_output.depth.d24s8 == 1 && !f.packed_output.depth.func);
    assert(PS9(0x10008, 52, 1, 0x10008, 185, 0, 0x10034, 4, 0, 1));
    ds.d24s8 = 1;
    assert(!memcmp(&ds, &f.packed_output.depth, sizeof ds));
    assert(!PS9(0x10036, 28, 20, RS8_PS20, 0x02000001, 0x800f0800, 0x80e4001f, 0xffff));
    f.ps2b = TRUE;
    // NT5 can normalize a 2.x shader to 2.0 before the DP2 call.
    // Keep a genuine short 2.0 program inline on the same device.
    assert(PS9(0x10036, 28, 20, RS8_PS20, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff));
    PixelFunction8 **short_ps = find_pixel8(&f, 28, FALSE);
    assert(short_ps && ((PixelFunction20 *)*short_ps)->page.size == 3);
    assert(PS9(0x10036, 28, 20, RS8_PS20, 0x02000001, 0x800f0800, 0x80e4001f, 0xffff));
    assert(((PixelFunction20 *)*short_ps)->page.size == RS8_PS2X);
    PixelFunction8 *kept = *short_ps;
    assert(!PS9(0x10036, 28, 20, RS8_PS20, 0x02000001, 0x800f0800, 0x80e40020, 0xffff));
    assert(!PS9(0x10036, 28, 20, RS8_PS2X, 0x02000001, 0x800f0800, 0x80e40020, 0xffff));
    assert(*short_ps == kept);
    // A full-length shader crosses both extra-page boundaries. The
    // runtime can discard the DP2 stream as soon as CREATE returns.
    DWORD long_ps[5*511 + 8] = {0x10036, 28, sizeof long_ps - 12, RS8_PS2X};
    unsigned cur = 4;
    for (unsigned k = 0; k < 511; ++k) {
        DWORD mad[] = {0x04000004, 0x800f001f, 0xa0e40000, 0xa0e40001, k ? 0x80e4001f : 0xa0e40002};
        memcpy(long_ps + cur, mad, sizeof mad);
        cur += 5;
    }
    DWORD end[] = {0x02000001, 0x800f0800, 0x80e4001f, 0xffff};
    memcpy(long_ps + cur, end, sizeof end);
    DWORD error;
    assert(commands(&f, (BYTE *)long_ps, sizeof long_ps, NULL, &error));
    long_ps[3] = RS8_PS20;
    assert(commands(&f, (BYTE *)long_ps, sizeof long_ps, NULL, &error));
    memset(long_ps, 0xcc, sizeof long_ps);
    assert(PS9(0x10038, 28, 0x10034, 4, 0, 1) && f.active_ps && f.active_ps->ps20);
    PixelFunction2X *full = (PixelFunction2X *)f.active_ps;
    RS8PS2XHeader h;
    memcpy(&h, full->fn.page.code, sizeof h);
    assert(f.pixel.program == address8(&full->fn.page) && full->fn.page.size == RS8_PS2X);
    assert(h.words == 511*5 + 3 && full->words[h.words-1] == 0x80e4001f);
    for (unsigned i = 0; i < 3; ++i)
        assert(h.address[i] == address8(full->words + i*RS8_PS2X_PAGE));
    // Direct3D can demote the version to 2.0 before the driver sees
    // a predicated program. Its predicate operand counts in the length.
    DWORD ps2a[] = {
        0x10036, 28, 0, RS8_PS20,
        0x0301005e, 0xb00f1000, 0xa0e40000, 0xa0e40001,
        0x02000001, 0x800f001f, 0xa0e40002,
        0x13000001, 0x800f001f, 0xbde41000, 0xa0e40003,
        0x02000001, 0x800f0800, 0x80e4001f, 0xffff
    };
    ps2a[2] = sizeof ps2a - 12;
    assert(!commands(&f, (BYTE *)ps2a, sizeof ps2a, NULL, &error));
    assert(f.active_ps == &full->fn.shader);
    f.ps2a = TRUE;
    assert(commands(&f, (BYTE *)ps2a, sizeof ps2a, NULL, &error));
    assert(PS9(0x10038, 28) && f.active_ps && f.active_ps->ps20);
    full = (PixelFunction2X *)f.active_ps;
    assert(full->fn.page.size == RS8_PS2A_BLOCK);
    memcpy(&h, full->fn.page.code, sizeof h);
    assert(h.words == 14 && !memcmp(ps2a + 4, full->words, 4 * h.words));
    DWORD control[] = {
        0x10036, 28, 0, RS8_PS20, // system runtime may lower ps_2_x to 2.0
        0x05000030, 0xf00f000e, 2,0,0,0,
        0x0200002f, 0xe00f080e, 0,
        0x02000001, 0x800f0000, 0xa0e40001,
        0x01000026, 0xf0e4000e, 0x01000028, 0xe0e4080f,
        0x03000002, 0x800f0000, 0x80e40000, 0xa0e40000,
        43,39, 0x02000001, 0x800f0800, 0x80e40000, 0xffff
    };
    control[2] = sizeof control - 12;
    assert(!commands(&f, (BYTE *)control, sizeof control, NULL, &error));
    assert(!PS9(0x1005d,15,1,3,0,0,0) && !PS9(0x1005e,15,1,1));
    assert(f.active_ps == &full->fn.shader);
    f.ps_static = TRUE;
    assert(commands(&f, (BYTE *)control, sizeof control, NULL, &error));
    assert(PS9(0x10038,28) && f.active_ps);
    full = (PixelFunction2X *)f.active_ps;
    assert(full->fn.page.size == RS8_PS2F_BLOCK);
    assert(!PS9(0x1005d,15,1,3,0,0) && !PS9(0x1005e,15,2,0,1));
    assert(!PS9(0x1005d,16,1,0,0,0,0) && !PS9(0x1005e,0,~0u,0));
    assert(PS9(0x10027,0,27,0, 0x1005d,14,2,9,8,7,6,3,2,1,0,
               0x1005e,14,2,1,1, 0x10027,1,27,0));
    assert(!f.ps_int[15][0] && !f.ps_bool[15]);
    assert(PS9(0x10027,3,27,0, 0x10034,4,0,1));
    RS8PS2FlowHeader flow;
    memcpy(&flow, full->fn.page.code, sizeof flow);
    assert(flow.constants.booleans == (1u << 15) && f.ps_bool[14] && f.ps_int[14][0] == 9);
    assert(flow.constants.count[14] == 2 && flow.constants.count[15] == 3 && f.ps_int[14][3] == 6);
    assert(PS9(0x1005e,15,1,0, 0x1005d,15,1,5,0,0,0, 0x10034,4,0,1));
    memcpy(&flow, full->fn.page.code, sizeof flow);
    assert(!flow.constants.booleans && flow.constants.count[15] == 5 && flow.constants.count[14] == 2);
    control[5] = 0xf00f0010;
    assert(!commands(&f,(BYTE *)control,sizeof control,NULL,&error));
    assert(f.active_ps == &full->fn.shader);
    DWORD varying[] = {
        0x10036, 28, 0, RS8_PS20,
        0x0200001f,0x80000000,0xb00f0000,
        0x02010029,0xb0000000,0xa0000001,
        0x02000001,0x800f0000,0xa0e40001,42,
        0x02000001,0x800f0000,0xa0e40002,43,
        0x0200005b,0x800f0001,0x80e40000,
        0x02000001,0x800f0800,0x80e40001,0xffff
    };
    varying[2] = sizeof varying - 12;
    assert(!commands(&f,(BYTE *)varying,sizeof varying,NULL,&error));
    assert(f.active_ps == &full->fn.shader);
    f.ps_dynamic = TRUE;
    assert(commands(&f,(BYTE *)varying,sizeof varying,NULL,&error));
    assert(PS9(0x10038,28) && f.active_ps);
    full = (PixelFunction2X *)f.active_ps;
    assert(full->fn.page.size == RS8_PS2D_BLOCK);
    varying[8] = 0xb0e40000; // if_comp operands must be scalar
    assert(!commands(&f,(BYTE *)varying,sizeof varying,NULL,&error));
    assert(f.active_ps == &full->fn.shader);
    assert(PS9(0x10038, 0, 0x10037, 28));
    // An SM3 program cannot bind on an older host. DEF and DEFI
    // override only the draw. Recording a block still updates c223.
    DWORD three[] = {
        0x10036,29,0,RS8_PS30,
        0x05000051,0xa00f00df,4,3,2,1,
        0x05000030,0xf00f000f,2,1,~0u,0,
        0x0200001f,0x80000005,0x900f0008,
        0x0200001f,0x80010005,0x900f0009,
        0x02000001,0x800f001f,0xa0e400df,
        0x0200001b,0xf0e40800,0xf0e4000f,
        0x04000002,0x800f001f,0x80e4001f,0x90e42008,0xf0e40800,29,
        0x02000001,0x800f0800,0x80e4001f,0xffff
    };
    three[2] = sizeof three - 12;
    assert(!commands(&f,(BYTE *)three,sizeof three,NULL,&error));
    assert(!PS9(0x10039,223,1,5,6,7,8));
    f.sm3 = TRUE;
    assert(commands(&f,(BYTE *)three,sizeof three,NULL,&error));
    assert(PS9(0x10038,29, 0x10039,223,1,5,6,7,8));
    assert(!PS9(0x10039,224,1,1,2,3,4));
    assert(PS9(0x10027,0,29,0, 0x10039,223,1,9,10,11,12, 0x10027,1,29,0));
    assert(f.global_ps[223][0]==5 && PS9(0x10027,3,29,0));
    assert(PS9(0x1005d,15,1,7,4,3,2, 0x10008,27,1, 0x10008,20,2));
    for (unsigned k=12; k<=13; ++k) {
        assert(PS9(0x10008,19,k, 0x10034,4,0,1));
        assert(sent_style.source == k-7 && sent_style.destination == 18-k);
        assert(f.packet.style.source == k && f.packet.style.destination == 2);
    }
    assert(PS9(0x10008,19,2, 0x10034,4,0,1));
    assert(sent_style.source == 2 && sent_style.destination == 2);
    PixelFunction30 *sm = (PixelFunction30 *)f.active_ps;
    assert(sm->base.fn.page.size == RS8_PS30);
    RS8PS30Header h3;
    memcpy(&h3,sm->base.fn.page.code,sizeof h3);
    assert(h3.base.program.words == 21 && h3.base.program.address[0] == address8(sm->base.words));
    assert(h3.high == address8(f.local_ps30) && f.local_ps30[191][0]==4);
    assert(f.global_ps[223][0]==9 && f.ps_int[15][0]==7);
    assert(h3.base.constants.count[15]==2 && h3.loop.first[15]==1 && h3.loop.step[15]==~0u);
    // No sampler is bound. The command range, semantic set and
    // application of state blocks are independent of the sample mask.
    assert(PS9(0x20008,198,1,205,8) && !f.upper_wrap[0] && !f.upper_wrap[7]);
    f.wrap_sm3 = TRUE;
    assert(PS9(0x10027,0,31,1, 0x20008,198,1,205,0xfffffff8, 0x10027,1,31,1));
    assert(!f.upper_wrap[0] && !f.upper_wrap[7]);
    assert(PS9(0x10027,3,31,0, 0x10034,4,0,1));
    assert(rs8_wrap_flags(&sm->base.fn.page.stages[8]) == 1);
    assert(rs8_wrap_flags(&sm->base.fn.page.stages[15]) == 8);
    assert(!rs8_wrap_flags(&sm->base.fn.page.stages[7]));
    assert(!rs8_wrap_flags(&f.sampler20[15-RS8_PS14_SAMPLERS]));
    assert(PS9(0x20008,198,0,205,0, 0x10034,4,0,1));
    assert(!rs8_wrap_flags(&sm->base.fn.page.stages[8]));
    assert(!rs8_wrap_flags(&sm->base.fn.page.stages[15]));
    assert(PS9(0x10038,0,0x10037,29));
    puts("Direct3D 9: ps_3_0 DP2, c223, indexed loops and paired blend states OK");
    free_blocks8(&f);
    free_pixels8(&f);
#undef PS9
    puts("Direct3D 9: pixel DEF scope and global constants in state blocks OK");
}

// A mesh can retain many more declarations than vertex programs.
// Exercise sparse odd handles, including reuse at the allocation limit.
static void test_decl_table9(void)
{
    static Frame f;
    f.fill = 3;
    const unsigned limit = sizeof f.decl / sizeof *f.decl;
    const DWORD step = 0x9e3779bau;
    const DWORD last = 1u + (limit - 1) * step;
    const DWORD spare = 1u + limit * step;
    DWORD make[] = {0x10047, 1, 3, 0, 0x90003, 16<<16, 0xa0004, 20<<16, 0x10a0004};
    for (unsigned i = 0; i < (limit > 128 ? limit : 129); ++i) {
        make[1] = 1u + i * step;
        assert(block_send8(&f, make, sizeof make, i & 3));
    }
    assert(f.decl_count == limit && !f.function_count && !f.vs_count);
    make[1] = spare;
    assert(!block_send8(&f, make, sizeof make, 2) && f.decl_count == limit);
    assert(block_send8(&f, (DWORD[]){0x10049, last}, 8, 3) && f.stream.fvf == 0xc4);
    // Reject a malformed replacement without disturbing the selected layout.
    DWORD replace[] = {0x10047, last, 4, 0, 2, 12<<16, 0x30002, 24<<16, 0xa0004, 28<<16, 17};
    assert(!block_send8(&f, replace, sizeof replace, 2));
    assert(f.decl_count == limit && f.declaration == last && f.stream.fvf == 0xc4);
    replace[10] = 0x50001;
    assert(block_send8(&f, replace, sizeof replace, 1));
    assert(f.decl_count == limit && f.declaration == last && f.stream.fvf == 0x152);
    assert(block_send8(&f, (DWORD[]){0x10048, 1}, 8, 2));
    assert(!block_send8(&f, (DWORD[]){0x10049, 1}, 8, 2));
    assert(f.declaration == last && f.stream.fvf == 0x152);
    assert(block_send8(&f, make, sizeof make, 0) && f.decl_count == limit);
    for (unsigned i = limit; i; --i) {
        DWORD key = 1u + i * step;
        assert(block_send8(&f, (DWORD[]){0x10049, key}, 8, i & 3));
        assert(f.stream.fvf == (key == last ? 0x152 : 0xc4));
    }
    assert(block_send8(&f, (DWORD[]){0x10048, 1u + step}, 8, 0));
    assert(!f.declaration && !f.stream.fvf && f.decl_count == limit - 1 && !f.decl[limit - 1]);
    free_programs8(&f);
    free_programs8(&f);
    for (unsigned i = 0; i < limit; ++i) assert(!f.decl[i]);
    printf("Direct3D 9: %u declarations, full table, replacement, deletion and reuse OK\n", limit);
}

static void test_layout9(void)
{
    static Frame f;
    f.fill = 3;
    register_buffer8(&f, 7, 0x70000, 4096);
#define TOKEN9(...) token8(&f, NULL, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    // Inline and explicit declarations must put the index DWORD
    // directly after the final explicit weight, before the normal.
    for (unsigned n = 0; n < 4; ++n) for (unsigned color = 0; color < 2; ++color) {
        unsigned fvf = (color ? 0x8016 : 0x1016) + 2*n;
        BOOL b2 = color && n == 1;
        assert(fvf_input9(fvf, 1) == (n ? 12*256+(b2 ? 5 : n) : 0));
        assert(fvf_input9(fvf, 2) == (12+4*n)*256 + (color && !b2 ? 5 : 6));
        assert(fvf_input9(fvf, 3) == (16+4*n)*256+3);
    }
    assert(fvf_input9(0x1c, 1) == 12*256+4 && !fvf_input9(0x1c, 2));
    assert(fvf_input9(0x1c, 3) == 28*256+3);
    assert(fvf_input9(0x1e, 1) == 12*256+4 && fvf_input9(0x1e, 2) == 28*256+1);
    assert(fvf_input9(0x101e, 2) == 28*256+6 && fvf_input9(0x801e, 2) == 28*256+5);
    assert(fvf_input9(0x801e, 3) == 32*256+3 && !fvf_input9(0x901e, 1));
    assert(TOKEN9(0x10047, 41, 4, 0, 2, 12<<16, 0x10002, 24<<16, 0x20005, 28<<16, 0x30002));
    assert(TOKEN9(0x10049, 41) && f.stream.fvf == 0x101c);
    assert(block_send8(&f, (DWORD[]){0x10048, 41}, 8, 2) && !f.decl_count);
    // XYZB2 | LASTBETA_D3DCOLOR. A programmable shader still
    // receives the declared D3DCOLOR, not the fixed-function float.
    f.matrix_palette = TRUE;
    assert(TOKEN9(0x10047, 41, 4, 0, 2, 12<<16, 0x10004, 16<<16, 0x20005, 20<<16, 0xa0004));
    assert(TOKEN9(0x10049, 41) && f.stream.fvf == 0x1048);
    assert(f.decl[0]->element[1].field == 12*256+5 && f.decl[0]->element[2].field == 16*256+6);
    assert(block_send8(&f, (DWORD[]){0x10048, 41}, 8, 1) && !f.decl_count);
    f.matrix_palette = FALSE;
    // Windows 2000 sends FLOAT4 rather than D3DCOLOR with VS3 SWVP
    // and no pixel shader. Only accept this layout with a new host.
    assert(!TOKEN9(0x10047, 9, 2, 0, 0x90003, 16<<16, 0xa0003));
    f.sm3 = TRUE;
    assert(TOKEN9(0x10047, 9, 2, 0, 0x90003, 16<<16, 0xa0003));
    assert(TOKEN9(0x10049, 9) && f.stream.fvf == (0x44 | RS8_FVF_DIFFUSE4));
    assert(TOKEN9(0x10050, 0, 7, 0, 32) && TOKEN9(0x10034, 4, 0, 1));
    assert(f.packet.op == RS8_DRAW && f.packet.fvf == (0x44 | RS8_FVF_DIFFUSE4));
    assert(TOKEN9(0x10008, 9, 2) && TOKEN9(0x10008, 136, 1));
    assert(TOKEN9(0x10034, 4, 0, 1) && f.packet.op == (RS8_DRAW | RS8_CLIP_TL));
    assert(sent_style.shade == RS8_SHADE_PERSPECTIVE && f.packet.style.shade == 2);
    assert(!TOKEN9(0x10008, 9, RS8_SHADE_PERSPECTIVE));
    assert(TOKEN9(0x10008, 136, 0) && TOKEN9(0x10008, 9, 1));
    assert(TOKEN9(0x10034, 4, 0, 1) && f.packet.op == RS8_DRAW && sent_style.shade == 1);
    assert(TOKEN9(0x10008, 9, 2));
    assert(block_send8(&f, (DWORD[]){0x10048, 9}, 8, 1));
    f.sm3 = FALSE;
    // XYZRHW, diffuse and specular, then a vertex stream at byte 12.
    assert(TOKEN9(0x10047, 3, 3, 0, 0x90003, 16<<16, 0xa0004, 20<<16, 0x10a0004));
    assert(f.decl_count == 1 && TOKEN9(0x10049, 3) && f.stream.fvf == 0xc4);
    assert(TOKEN9(0x10050, 0, 7, 12, 24) && TOKEN9(0x10034, 4, 1, 1));
    assert(f.packet.op == RS8_DRAW && f.packet.fvf == 0xc4 && f.packet.vertices == 0x70024);
    // NT5 SWVP can leave mesh frequency tokens pending when it returns
    // to a normal byte-addressed XYZRHW draw. These are already expanded.
    assert(!TOKEN9(0x1005f, 0, 1));
    f.vs20 = TRUE;
    assert(TOKEN9(0x3005f, 0, 0x40000004, 1, 0x80000001, 2, 0x80000002));
    unsigned delivered = pushes;
    assert(TOKEN9(0x1003b, 5, 1648, 2) && pushes == delivered + 4);
    assert(TOKEN9(0x10033, 7, 2) && TOKEN9(0x1003c, 4, 1228, 0, 4, 40, 2));
    assert(pushes == delivered + 8 && f.frequency[0] == 4 && f.frequency[2] == 2);
    // The same transformed VB can also arrive in element units when
    // the driver advertises post-transform clipping. Submit it once.
    assert(TOKEN9(0x10035, 4, 0, 0, 4, 0, 2) && pushes == delivered + 12);
    assert(TOKEN9(0x10034, 5, 0, 2) && pushes == delivered + 16);
    assert(f.frequency[0] == 4 && f.frequency[2] == 2);
    assert(TOKEN9(0x3005f, 0, 1, 1, 1, 2, 1));
    f.vs20 = FALSE;
    // Software VP has already clipped this XYZRHW stream.
    f.clipping = TRUE;
    f.clip_mask = 32;
    assert(TOKEN9(0x10034, 4, 1, 1) && f.packet.op == RS8_DRAW);
    f.user_clip = f.output9 = TRUE;
    assert(TOKEN9(0x10034, 4, 1, 1) && f.packet.op == RS8_DRAW);
    assert(!TOKEN9(0x10047, 2, 1, 0, 2) && !TOKEN9(0x10049, 5));
    assert(!TOKEN9(0x10047, 3, 1, 0, 17)); // no END element
    assert(!TOKEN9(0x10047, 3, 1, 1, 2)); // second stream
    assert(!TOKEN9(0x10047, 3, 1, 0, 0x102)); // tessellation
    assert(!TOKEN9(0x10047, 3, 1, 248<<16, 2)); // extent
    assert(!TOKEN9(0x10047, 3, 2, 0, 2, 12<<16, 2)); // duplicate semantic
    assert(!TOKEN9(0x10047, 3, 2, 0, 2, 8<<16, 0xa0004)); // overlap
    assert(!TOKEN9(0x10047, 3, 2, 0, 2, 12<<16, 0x90003));
    assert(!TOKEN9(0x10047, 3, UINT32_MAX));
    assert(f.declaration == 3 && f.stream.fvf == 0xc4);
    assert(TOKEN9(0x10047, 5, 4, 0, 2, 12<<16, 0x30002, 24<<16, 0xa0004, 28<<16, 0x50001));
    assert(TOKEN9(0x10049, 5) && f.stream.fvf == 0x152);
    assert(TOKEN9(0x10049, 0x102) && f.stream.fvf == 0x102);
    assert(TOKEN9(0x1002c,5,0x3f800000,0,0,0) && TOKEN9(0x10034,4,1,1));
    assert(f.packet.op == (RS8_MODEL | RS8_USER_CLIP | RS8_OUTPUT9));
    assert(f.packet.output == address8(&f.packed_output) && f.planes.mask == 32 &&
           f.planes.equation[5][0] == 0x3f800000 && !f.packed_output.depth.d24s8);
    assert(TOKEN9(0x10008,152,64) && !TOKEN9(0x10034,4,1,1));
    assert(TOKEN9(0x20008,152,32,136,0) && TOKEN9(0x10034,4,1,1));
    assert(f.packet.op == RS8_MODEL && f.clip_mask == 32);
    f.user_clip = FALSE;
    assert(TOKEN9(0x10008,136,1) && !TOKEN9(0x10034,4,1,1));
    f.clip_mask = 0;
    assert(TOKEN9(0x10049, 0) && !f.stream.fvf && !TOKEN9(0x10034, 4, 1, 1));
    assert(TOKEN9(0x10049, 3) && f.stream.fvf == 0xc4);
    assert(block_send8(&f, (DWORD[]){0x10048, 3}, 8, 1));
    assert(f.decl_count == 1 && !f.stream.fvf && !TOKEN9(0x10049, 3));
    assert(TOKEN9(0x10049, 5) && f.stream.fvf == 0x152);
    free_programs8(&f);
    free_programs8(&f);
    assert(!f.decl_count);
#undef TOKEN9
    puts("Direct3D 9: separate declarations, transformed and fixed inputs OK");
}

static void test_tween_layout(void)
{
    static Frame f;
    f.fill = 3;
    register_buffer8(&f, 21, 0x21000, 512);
#define MORPH(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), 3)
    // An older host must not accept this fixed-function declaration.
    const DWORD decl8[] = {0x1002d, 5, 32, 0, 0x20000000, 0x40020000, 0x40020003, 0x50010000,
                           0x4002000f, 0x40020010, 0x40040005, UINT32_MAX};
    assert(!block_send8(&f, decl8, sizeof decl8, 1));
    f.vertex_tween = TRUE;
    assert(block_send8(&f, decl8, sizeof decl8, 1));
    assert(MORPH(0x1002f, 5, 0x10031, 0, 21, 56));
    assert(f.stream.fvf == 0x52 && f.gather.count == 3 && f.tween_layout == RS8_TWEEN_MASK);
    assert(f.gather.field[2].offset == 52 && f.gather.field[3].offset == 28 && f.gather.field[4].offset == 40);
    assert(MORPH(0x20008, 151, 255, 170, 0x3e800000, 0x10034, 4, 0, 1));
    assert(sent_gather == (3 | RS8_TWEEN_MASK) && f.packet.stride == 28 && f.packet.bytes == 84 &&
           f.packet.tween_factor == 0x3e800000 && !f.packet.weights && f.gather.count == 3);
    assert(!MORPH(0x1002d, 7, 16, 0, 0x20000000, 0x40020000, 0x40020010, UINT32_MAX));
    assert(!MORPH(0x1002d, 7, 16, 0, 0x20000000, 0x40020000, 0x4001000f, UINT32_MAX));
    assert(MORPH(0x1002f, 2) && !f.gather.count && !f.tween_layout && !MORPH(0x10034, 4, 0, 1));
    assert(MORPH(0x1002f, 5) && !MORPH(0x10008, 170, 0x7f800000, 0x10034, 4, 0, 1));
    assert(!MORPH(0x10008, 151, 1, 0x10034, 4, 0, 1));
    assert(MORPH(0x10008, 151, 0, 0x10034, 4, 0, 1) && sent_gather == 3);

    // Replacing or deleting the live declaration also unbinds its fields.
    assert(!MORPH(0x1002d, 5, 16, 0, 0x20000000, 0x40020000, 0x40020010, UINT32_MAX));
    assert(f.gather.count == 3 && f.tween_layout == RS8_TWEEN_MASK);
    assert(block_send8(&f, decl8, sizeof decl8, 1));
    assert(!f.active_vs && !f.stream.fvf && !f.gather.count && !f.tween_layout);
    assert(MORPH(0x1002f, 5) && f.gather.count == 3 && MORPH(0x1002e, 5));
    assert(!f.active_vs && !f.stream.fvf && !f.gather.count && !f.tween_layout);

    // A single-stream DDI9 tween does not require shader model 2.
    assert(MORPH(0x10047, 11, 3, 0, 2, 12<<16, 0x30002, 24<<16, 0x1030002,
                 0x10049, 11, 0x10031, 0, 21, 36, 0x20008, 151, 255, 170, 0x3f000000,
                 0x10034, 4, 0, 1));
    assert(sent_gather == (2 | RS8_TWEEN_NORMAL) && f.packet.stride == 24);
    assert(MORPH(0x10008, 151, 0));

    // DDI9. Leave the two extra streams unbound with tweening off.
    f.vs20 = TRUE;
    assert(MORPH(0x10047, 3, 4, 0, 2, 12<<16, 0x30002, 4, 0x1030002, 7 | (4<<16), 0x1000002,
                 0x10049, 3, 0x10050, 0, 21, 0, 24));
    assert(f.stream.fvf == 0x12 && f.gather.count == 2 && !f.active_vs);
    assert(MORPH(0x10034, 4, 0, 1) && sent_gather == 2);
    assert(MORPH(0x10027, 0, 33, 1, 0x20008, 151, 255, 170, 0x3f400000, 0x10027, 1, 33, 0));
    assert(MORPH(0x10027, 3, 33, 0) && !MORPH(0x10034, 4, 0, 1));
    register_buffer8(&f, 24, 0x24000, 12);
    register_buffer8(&f, 27, 0x27000, 48);
    assert(MORPH(0x20050, 4, 24, 0, 0, 7, 27, 0, 16, 0x10034, 4, 0, 1));
    assert(sent_gather == (2 | RS8_TWEEN_MASK) && f.packet.stride == 24 && f.packet.bytes == 72);
    assert(f.gather.field[2].stream == 7 && f.gather.field[3].stream == 4 && f.packet.tween_factor == 0x3f400000);
    assert(f.gather.source[4].bytes == 12 && f.gather.source[7].bytes == 48);
    assert(!MORPH(0x10034, 4, 1, 1));
    assert(MORPH(0x10008, 151, 0, 0x10034, 4, 1, 1) && sent_gather == 2 &&
           !f.gather.source[4].bytes && !f.gather.source[7].bytes);
    assert(MORPH(0x10027, 3, 33, 0, 0x10034, 4, 0, 1) && sent_gather == (2 | RS8_TWEEN_MASK));
    // The identical secondary inputs remain accessible to a vs_2_0 shader.
    assert(MORPH(0x1004a, 9, 32, 0xfffe0200, 0x0200001f, 0x80010000, 0x900f0003,
                 0x02000001, 0xc00f0000, 0x90e40003, 0xffff, 0x1004c, 9, 0x10034, 4, 0, 1));
    assert(sent_gather == 1 && f.gather.field[0].stream == 7 && f.active_vs && !f.tween_layout);
    assert(MORPH(0x1004c, 0, 0x10034, 4, 0, 1) && sent_gather == (2 | RS8_TWEEN_MASK));
    free_blocks8(&f);
    free_programs8(&f);
    puts("RS-GPU: DDI 8 and 9 tween declarations, state restore, split streams and VS rebinding OK");
#undef MORPH
}

static void test_streams9(void)
{
    static Frame f;
    f.fill = 3;
    f.vs20 = TRUE;
    for (unsigned j = 0; j < 8; ++j) register_buffer8(&f, 20+j, 0x20000 + 4096*j, 512);
    register_buffer8(&f, 40, 0x90000, 1024);
#define SEND_STREAM9(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), 1)
    // Fixed-function input reordered across buffers. The buffer on
    // stream seven repeats a single colour at byte 4.
    assert(SEND_STREAM9(0x10047, 3, 3, 0, 2, 3, 0x50001, 7, 0xa0004, 0x10049, 3));
    assert(f.stream.fvf == 0x142 && f.gather.count == 3);
    assert(SEND_STREAM9(0x30050, 0, 20, 4, 16, 3, 23, 12, 12, 7, 27, 4, 0, 0x10033, 40, 2));
    assert(SEND_STREAM9(0x10035, 4, -2, 3, 6, 4, 2));
    assert(f.packet.op == (RS8_MODEL | RS8_GATHER) && f.packet.start == (DWORD)-3);
    assert(f.packet.bytes == 144 && f.packet.stride == 24);
    assert(f.gather.field[1].stream == 7 && f.gather.field[2].stream == 3);
    assert(f.gather.source[0].base == 0x20014 && f.gather.source[0].bytes == 92);
    assert(f.gather.source[3].base == 0x23018 && f.gather.source[3].bytes == 68);
    assert(f.gather.source[7].base == 0x27004 && f.gather.source[7].bytes == 4);
    assert(!SEND_STREAM9(0x10035, 4, -4, 3, 6, 4, 2));
    assert(!SEND_STREAM9(0x10050, 8, 27, 0, 4) && !SEND_STREAM9(0x10032, 1, 16));
    assert(!SEND_STREAM9(0x10047, 3, 1, 8, 2));
    // A shader needs only its declared inputs. An unused attribute on
    // stream three must not force us to pin that source after release.
    release_buffer8(&f, 23, 0x23000);
    assert(!SEND_STREAM9(0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x1004a, 5, 56, 0xfffe0200,
                        0x0200001f, 0x80000000, 0x900f0003, 0x0200001f, 0x8000000a, 0x900f0001,
                        0x02000001, 0xc00f0000, 0x90e40003, 0x02000001, 0xd00f0000, 0x90e40001, 0xffff,
                        0x1004c, 5, 0x10034, 5, 1, 2));
    assert(f.gather.count == 2 && f.gather.field[0].stream == 7 && !f.gather.source[3].bytes);
    assert(f.packet.op == (RS8_VS_DRAW | RS8_GATHER) && f.packet.stride == 16);
    assert(f.active_vs->code.input[1] == 5 && f.active_vs->code.input[3] == 4*256 + 3);
    // Source zero describes the mesh. Four copies share two colours.
    // Check the prefix, a negative base, and the last legal colour byte.
    assert(SEND_STREAM9(0x10050, 7, 27, 504, 4));
    DWORD rate[] = {0x2005f, 0, 0x40000004, 7, 0x80000002};
    assert(token8(&f, NULL, rate, sizeof rate));
    assert(f.frequency[0] == 4 && f.frequency[7] == 2);
    unsigned before = pushes;
    assert(!SEND_STREAM9(0x10034, 5, 0, 2));
    assert(!SEND_STREAM9(0x10035, 4, 0, 0, 4, 4, 16384));
    assert(!SEND_STREAM9(0x1005f, 8, 1) && !SEND_STREAM9(0x1005f, 7, 0));
    assert(!SEND_STREAM9(0x1005f, 0, 0x80000001) && !SEND_STREAM9(0x1005f, 7, 0x40000001));
    assert(!SEND_STREAM9(0x1005f, 0, 0x40000000) && !SEND_STREAM9(0x1005f, 7, 0x80000000));
    assert(!SEND_STREAM9(0x1005f, 0, 0x40010000) && !SEND_STREAM9(0x1005f, 7, 3));
    assert(!SEND_STREAM9(0x2005f, 0, 1, 7, 0xc0000001) && f.frequency[0] == 4);
    assert(SEND_STREAM9(0x10050, 7, 27, 505, 4) && !SEND_STREAM9(0x10035, 4, -2, 3, 6, 4, 2));
    assert(SEND_STREAM9(0x10050, 7, 27, 504, 4) && pushes == before);
    assert(SEND_STREAM9(0x10035, 4, -2, 3, 6, 4, 2) && pushes == before + 4);
    assert(f.gather.source[7].base == 0x271fc && f.gather.source[7].bytes == 4);
    assert(!f.gather.source[7].stride && f.gather.source[0].base == 0x20014);
    assert(f.gather.source[0].bytes == 92 && f.gather.source[0].stride == 16);
    // Source frequency is state, independent of buffer binding.
    assert(SEND_STREAM9(0x10027, BLOCK_BEGIN, 23, 1, 0x2005f, 0, 1, 7, 1,
                        0x10027, BLOCK_END, 23, 1) && f.frequency[0] == 4 && f.frequency[7] == 2);
    assert(SEND_STREAM9(0x10027, BLOCK_CAPTURE, 23, 1, 0x2005f, 0, 1, 7, 1));
    assert(!f.frequency[0] && !f.frequency[7]);
    assert(SEND_STREAM9(0x10027, BLOCK_EXECUTE, 23, 1, 0x10027, BLOCK_DELETE, 23, 1));
    assert(f.frequency[0] == 4 && f.frequency[7] == 2);
    assert(SEND_STREAM9(0x1005f, 0, 1) && !SEND_STREAM9(0x10035, 4, 0, 0, 1, 4, 1));
    assert(SEND_STREAM9(0x1005f, 7, 1));
    assert(SEND_STREAM9(0x10050, 7, 27, 508, 0, 0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x10050, 7, 27, 509, 0) && !SEND_STREAM9(0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x10050, 7, 27, 0, 2) && !SEND_STREAM9(0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x10031, 7, 27, 4) && SEND_STREAM9(0x10034, 5, 0, 2));
    release_buffer8(&f, 27, 0x27000);
    register_buffer8(&f, 27, 0x27000, 512);
    assert(!SEND_STREAM9(0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x1004c, 0, 0x10049, 2) && !f.gather.count);
    assert(SEND_STREAM9(0x10031, 0, 20, 12, 0x10034, 5, 0, 2));
    assert(f.packet.vertices == 0x20000 && !(f.packet.op & RS8_GATHER));
    // One FLOAT3 also supplies the final two components as TEXCOORD0
    // and the last word as D3DCOLOR. The packed stride is twice the
    // source stride. Include a nonzero byte offset and base vertex.
    assert(!SEND_STREAM9(0x10047, 7, 3, 0, 2, 8<<16, 0xa0004, 4<<16, 0x50001));
    f.vertex_formats = TRUE;
    assert(SEND_STREAM9(0x10047, 7, 3, 0, 2, 8<<16, 0xa0004, 4<<16, 0x50001, 0x10049, 7));
    assert(f.gather.count == 3 && f.stream.fvf == 0x142);
    assert(SEND_STREAM9(0x10050, 0, 20, 452, 12, 0x10034, 5, 1, 2));
    assert(f.packet.op == (RS8_MODEL | RS8_GATHER) && f.packet.stride == 24);
    assert(f.gather.source[0].base == 0x201d0 && f.gather.source[0].bytes == 48);
    assert(f.gather.field[1].offset == 8 && f.gather.field[2].offset == 4);
    assert(SEND_STREAM9(0x10050, 0, 20, 453, 12) && !SEND_STREAM9(0x10034, 5, 1, 2));
    assert(SEND_STREAM9(0x10050, 0, 20, 0, 8) && !SEND_STREAM9(0x10034, 5, 0, 2));
    assert(SEND_STREAM9(0x10032, 0, 12));
    Vertices user = {.v = (const BYTE *)(uintptr_t)0x34000, .bytes = 60};
    DWORD up[] = {0x10034, 5, 1, 2};
    assert(token8(&f, &user, up, sizeof up) && sent.user && sent.packed_stride == 24);
    assert(f.gather.source[0].base == 0x3400c && f.gather.source[0].bytes == 48);
    --user.bytes;
    assert(!token8(&f, &user, up, sizeof up));
    // A vertex shader reads the distinct types directly from offset
    // zero, without copying or changing the order of the source.
    assert(SEND_STREAM9(0x10047, 7, 2, 0, 2, 0, 0xa0004,
                        0x10050, 0, 20, 12, 12, 0x1004c, 5, 0x10034, 5, 0, 2));
    assert(!f.gather.count && f.packet.op == RS8_VS_DRAW && f.packet.stride == 12);
    assert(f.active_vs->code.input[1] == 5 && f.active_vs->code.input[3] == 3);
    // Still reject unaligned offsets, duplicate semantics and
    // transformed declarations with aliasing or multiple streams.
    assert(!SEND_STREAM9(0x10047, 7, 2, 0, 2, 6<<16, 0xa0004));
    assert(!SEND_STREAM9(0x10047, 7, 2, 0, 2, 0, 2));
    assert(!SEND_STREAM9(0x10047, 7, 2, 0, 0x90003, 12<<16, 0xa0004));
    assert(!SEND_STREAM9(0x10047, 7, 2, 0, 0x90003, 1, 0xa0004));
    assert(!SEND_STREAM9(0x10047, 7, 2, 16<<16, 0xa0004, 0, 0x90003));
    assert(SEND_STREAM9(0x10034, 5, 0, 2) && f.packet.op == RS8_VS_DRAW);
    free_programs8(&f);
#undef SEND_STREAM9
    puts("Direct3D 9: separate sources, shared offsets, user data, zero stride, sparse inputs and release OK");
}

static void test_functions20(void)
{
    static Frame f;
    DWORD shader[] = {
        0x1004a, 3, 0, 0xfffe0200, 0x0001fffe, 0xffffffff,
        0x0200001f, 0x80000000, 0x900f0005,
        0x05000051, 0xa00f00ff, 9, 8, 7, 6,
        0x05000030, 0xf00f000f, 2, 5, 1, 0,
        0x0200002f, 0xe00f080f, 0,
        0x02000001, 0xc00f0000, 0x90e40005,
        0x02000001, 0xd00f0000, 0xa0e400ff, 0xffff
    };
    shader[2] = sizeof shader - 12;
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        f.fill = 3;
        register_buffer8(&f, 9, 0x90000, 1024);
#define VS20(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), a)
        assert(!block_send8(&f, shader, sizeof shader, a) && !f.function_count);
        assert(!VS20(0x1004d, 0, 1, 1, 2, 3, 4) && !VS20(0x10053, 0, 1, 1));
        assert(!VS20(0x10030, 96, 1, 1, 2, 3, 4));
        f.vs20 = TRUE;
        for (unsigned i = 1; i < sizeof shader; ++i)
            assert(!block_send8(&f, shader, i, a) && !f.function_count);
        assert(block_send8(&f, shader, sizeof shader, a));
        assert(VS20(0x1004c, 3, 0x10049, 2, 0x10050, 0, 9, 0, 12));
        assert(f.active_vs && f.active_vs->code.size == RS8_VS20 && f.active_vs->code.input[5] == 3);
        assert(VS20(0x10027, 0, 19, 1,
                    0x10030, 254, 2, 101, 102, 103, 104, 5, 4, 3, 2,
                    0x1004d, 14, 2, 3, 7, -1, 0, 4, 0, 1, 0,
                    0x10053, 14, 2, 8, 1, 0x10027, 1, 19, 1));
        assert(!f.constants20.bits[255][0] && !f.vs_int[14][0] && !f.vs_bool[15]);
        assert(VS20(0x10027, 3, 19, 0, 0x10034, 4, 0, 1));
        assert(f.packet.op == RS8_VS_DRAW && f.binding.constants == address8(&f.local_vs20));
        assert(f.local_vs20.bits[254][0] == 101 && f.local_vs20.bits[255][0] == 9);
        assert(f.constants20.bits[255][0] == 5 && f.vs_int[15][0] == 4 && f.vs_bool[15] == 1);
        RS8VS20Header h;
        memcpy(&h, f.active_vs->code.code, sizeof h);
        VertexFunction20 *s = (VertexFunction20 *)f.function;
        assert(h.words == 6 && h.address[0] == address8(s->words) && s->words[2] == 0x90e40005);
        assert(h.integers[14][2] == (unsigned)-1 && h.integers[15][0] == 2 && h.booleans == (1u << 14));
        assert(VS20(0x10053, 14, 1, 0, 0x10027, 4, 19, 0, 0x10053, 14, 1, 1));
        assert(VS20(0x10027, 3, 19, 0) && !f.vs_bool[14]);
        assert(!VS20(0x1004d, 15, 2, 1, 2, 3, 4, 5, 6, 7, 8) && !VS20(0x10053, 16, 1, 1));
        assert(!VS20(0x10030, 256, 1, 1, 2, 3, 4) && !VS20(0x1004d, 0, UINT32_MAX));
        assert(!VS20(0x10053, 0, 1) && !VS20(0x1004d, 0, 1, 1, 2, 3));
        static const unsigned reject[] = {4, 6, 8, 10, 16, 22, 24, 26, 30};
        for (unsigned j = 0; j < sizeof reject / sizeof reject[0]; ++j) {
            unsigned i = reject[j];
            DWORD old = shader[i];
            shader[i] = UINT32_MAX;
            assert(!block_send8(&f, shader, sizeof shader, a) && (void *)f.function == s);
            shader[i] = old;
        }
        // Request vs_2_x on the same live handle. Refuse an older
        // host without displacing the active vs_2_0. Predicate tokens
        // occupy one extra parameter, not sixteen.
        DWORD x[] = {
            0x1004a, 3, 0, RS8_VS2X,
            0x0200001f, 0x80000000, 0x900f0005,
            0x02000001, 0xc00f0000, 0x90e40005,
            0x0301005e, 0xb00f1000, 0x90e40005, 0xa0e400ff,
            0x13000001, 0x800f001f, 0xbde41000, 0xa0e400fe,
            0x02000001, 0xd00f0000, 0x80e4001f, 0xffff
        };
        x[2] = sizeof x - 12;
        assert(!block_send8(&f, x, sizeof x, a) && (void *)f.function == s);
        x[3] = RS8_VS20; // Normalised by the Windows 2000 runtime.
        assert(!block_send8(&f, x, sizeof x, a) && (void *)f.function == s);
        if (a & 1) x[3] = RS8_VS2X;
        f.vs2x = TRUE;
        for (unsigned j = 1; j < sizeof x; ++j)
            assert(!block_send8(&f, x, j, a) && (void *)f.function == s);
        assert(block_send8(&f, x, sizeof x, a) && f.function_count == 1);
        assert(VS20(0x10034, 4, 0, 1) && f.binding.constants == address8(&f.constants20));
        assert(f.active_vs && f.active_vs->code.size == RS8_VS2X);
        memcpy(&h, f.active_vs->code.code, sizeof h);
        assert(h.words == 14 && h.booleans == (1u << 15));
        DWORD three[] = {
            0x1004a, 3, 0, RS8_VS30,
            0x0200001f, 0x80000000, 0xe00f0009, // dcl_position o9
            0x0200001f, 0x80000000, 0x900f0005,
            0x0200001f, 0x8000000a, 0xe00f0002,
            0x05000051, 0xa00f00ff, 17, 18, 19, 20,
            0x02000001, 0xe00f0009, 0x90e40005,
            0x02000001, 0xe01f0002, 0xabe400ff, 0xffff
        };
        three[2] = sizeof three - 12;
        VertexFunction9 *old = f.function;
        assert(!block_send8(&f,three,sizeof three,a) && f.function == old);
        f.sm3 = TRUE;
        for (unsigned j=1; j<sizeof three; ++j)
            assert(!block_send8(&f,three,j,a) && f.function == old);
        three[12] = 0xe00f0009;
        assert(!block_send8(&f,three,sizeof three,a) && f.function == old);
        three[12] = 0xe00f0002;
        assert(block_send8(&f,three,sizeof three,a) && f.function_count == 1);
        assert(VS20(0x10034, 4, 0, 1) && f.binding.constants == address8(&f.local_vs20));
        assert(f.active_vs && f.active_vs->code.size == RS8_VS30 && f.active_vs->code.input[5] == 3);
        assert(f.local_vs20.bits[255][0] == 17 && f.constants20.bits[255][0] == 5);
        RS8VS30Header h3;
        memcpy(&h3, f.active_vs->code.code, sizeof h3);
        s = (VertexFunction20 *)f.function;
        assert(h3.base.words == 12 && h3.base.address[0] == address8(s->words));
        assert(h3.more[2] == address8(s->words+4096) && s->words[2] == 0xe00f0009);
        assert(!VS20(0x10019, 261, 10) && !VS20(0x10019, 256, 10));
        assert(!VS20(0x10019, (17 << 16) | 260, 3));
        assert(VS20(0x1004a, 3, 84, RS8_VS30,
                    0x0200001f, 0x80000000, 0x900f0005,
                    0x0200001f, 0x80000000, 0xe00f0009,
                    0x0200001f, 0x90000000, 0xa00f0803,
                    0x02000001, 0xe00f0009, 0x90e40005,
                    0x0300005f, 0x800f001f, 0xa0e4000a, 0xa0e40803,
                    0x02000001, 0x800f0010, 0x80e4001f, 0xffff));
        assert(!VS20(0x10034, 4, 0, 1));
        RS8Image *image = replace8(&f, 10);
        *image = (RS8Image){1,1,RS8_8888,1,.offset={FB_SIZE},.pitch={4}};
        f.ps20 = TRUE;
        assert(VS20(0x10019, 15, 12, 0x10019, 257, 13,
                    0x10027, 0, 32, 0, 0x10019, 260, 10, 0x10019, (18<<16) | 260, 2,
                    0x10027, 1, 32, 0));
        assert(!VS20(0x10034, 4, 0, 1));
        assert(VS20(0x10027, 3, 32, 0, 0x10034, 4, 0, 1));
        memcpy(&h3, f.active_vs->code.code, sizeof h3);
        assert(h3.maps[3] == address8(image) && h3.stages[3].mip == 3 && !h3.maps[0]);
        assert(f.tex20[9] == 12 && f.tex20[10] == 13);
        assert(VS20(0x1004c, 0, 0x1004b, 3) && !f.function && !f.function_count);
        free_blocks8(&f);
        free_programs8(&f);
#undef VS20
    }
    puts("Direct3D 9: vs_2_0 declarations, float/int/bool blocks, local definitions and handles OK");
}

static void test_functions9(void)
{
    static Frame f;
    DWORD shader[] = {
        0x1004a, 3, 84,
        0xfffe0101, 31, 0x80000000, 0x900f0005, 31, 0x8000000a, 0x900f0001,
        81, 0xa00f0003, 9, 8, 7, 6, 1, 0xc00f0000, 0x90e40005,
        1, 0xd00f0000, 0x90e40001, 0, 0xffff
    };
    assert(shader[2] + 12 == sizeof shader);
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        f.fill = 3;
        register_buffer8(&f, 9, 0x90000, 1024);
#define SHADER9(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), a)
        for (unsigned i = 0; i < sizeof shader; ++i)
            assert(!block_send8(&f, shader, i, a) && !f.function_count);
        assert(block_send8(&f, shader, sizeof shader, a));
        assert(SHADER9(0x1004c, 3) && !f.stream.fvf);
        // The extended input types need the second capabilities word.
        // Updating an active declaration must relink the shader.
        for (unsigned t = 8; t <= 16; ++t) {
            f.vertex_formats = FALSE;
            assert(!SHADER9(0x10047, 3, 2, 0, 0xa0000 | t, 8<<16, 2));
            f.vertex_formats = TRUE;
            assert(SHADER9(0x10047, 3, 2, 0, 0xa0000 | t, 8<<16, 2));
            assert(SHADER9(0x10049, 3) && f.active_vs && f.active_vs->code.input[1] == t+1);
            assert(!SHADER9(0x10047, 3, 2, 0, 0xa0011, 8<<16, 2));
            assert(f.active_vs->code.input[1] == t+1);
        }
        f.vertex_formats = FALSE;
        assert(SHADER9(0x10047, 3, 2, 0, 0xa0004, 8<<16, 2));
        assert(SHADER9(0x10049, 3) && f.active_vs && f.stream.fvf == 3);
        assert(f.active_vs->code.size == 6 && f.active_vs->code.input[1] == 5 &&
               f.active_vs->code.input[5] == 8*256 + 3);
        assert(SHADER9(0x10050, 0, 9, 16, 20) && SHADER9(0x10034, 4, 0, 1));
        assert(f.packet.op == RS8_VS_DRAW && f.binding.constants == address8(&f.local_vs));
        assert(SHADER9(0x10030, 3, 1, 1, 2, 3, 4) && SHADER9(0x10034, 4, 0, 1));
        assert(f.local_vs.bits[3][0] == 9 && f.constants.bits[3][0] == 1);
        // The same handle can name both a declaration and a function.
        assert(SHADER9(0x10027, 0, 19, 1, 0x10049, 3, 0x1004c, 3, 0x10027, 1, 19, 1));
        assert(SHADER9(0x10049, 2) && !f.stream.fvf && !SHADER9(0x10034, 4, 0, 1));
        assert(SHADER9(0x10049, 0x42) && f.active_vs && f.active_vs->code.input[1] == 12*256 + 5);
        assert(SHADER9(0x1004c, 0) && !f.active_vs && f.stream.fvf == 0x42);
        assert(SHADER9(0x10027, 3, 19, 0) && f.active_vs && f.active_vs->code.input[1] == 5);
        // Malformed replacement cannot poison a live binding.
        shader[9] = 0x900f0005;
        assert(!block_send8(&f, shader, sizeof shader, a) && f.function_count == 1);
        shader[9] = 0x900f0002; // valid semantic, but the code reads undeclared v1
        assert(!block_send8(&f, shader, sizeof shader, a) && f.function_count == 1);
        shader[9] = 0x900f0001;
        assert(!SHADER9(0x1004a, 3, UINT32_MAX) && !SHADER9(0x1004c, 7));
        assert(SHADER9(0x10034, 4, 0, 1) && f.packet.op == RS8_VS_DRAW);
        assert(SHADER9(0x10048, 3) && f.function && !f.stream.fvf && !f.active_vs);
        assert(SHADER9(0x1004b, 3) && !f.function_count && !f.function);
        assert(!SHADER9(0x10027, 3, 19, 0));
        free_blocks8(&f);
        free_programs8(&f);
#undef SHADER9
    }
    puts("Direct3D 9: split vs_1_1 functions, semantic matching, state blocks and local DEF OK");
}

static void test_targets9(void)
{
    static Frame f;
    binds = stores = reject_exchange = 0;
    f.handle = 11;
    f.zHandle = 12;
    f.target.base = FB_SIZE;
    f.target.pitch = 4096;
    f.packet.width = f.target.draw.width = 1024;
    f.packet.height = f.target.draw.height = 768;
    f.target.depth = 2*FB_SIZE;
    f.target.zPitch = 2048;
    f.dirty = f.inside = TRUE;
    attach_initial8(&f);
    assert(keep_surface8(&f, 31, 3*FB_SIZE, 512, 128, 128, FALSE));
    assert(keep_surface8(&f, 32, 4*FB_SIZE, 256, 128, 128, TRUE));
#define RT9(...) token8(&f, NULL, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    assert(!RT9(0x10055, 1, 31) && !RT9(0x10055, 4, 0) && RT9(0x10055, 1, 0));
    assert(!RT9(0x10055, 0, 12) && !RT9(0x10056, 31));
    assert(!f.pending_target && !RT9(0x10056, 25));
    // NT5 can reissue the current back buffer after a Present without
    // resending its viewport or scissor. Only an explicit SetRenderTarget
    // follows the rebind with full-size viewport, Z range and scissor.
    assert(RT9(0x1001c, 16, 24, 256, 192) &&
           RT9(0x10020, 0x3e800000, 0x3f400000) &&
           RT9(0x1004f, 50, 71, 192, 168));
    assert(RT9(0x10055, 0, 11) && RT9(0x10056, 12) && resolve_target9(&f));
    assert(f.tl.x == 16 && f.tl.y == 24 && f.tl.width == 256 && f.tl.height == 192);
    assert(f.tl.near_z == 0x3e800000 && f.tl.far_z == 0x3f400000);
    assert(f.rect.left == 50 && f.rect.top == 71 && f.rect.right == 192 && f.rect.bottom == 168);
    assert(f.packet.width == 1024 && f.packet.height == 768 && f.reload_target);
    assert(RT9(0x10055, 0, 11) && RT9(0x1001c, 0, 0, 1024, 768) &&
           RT9(0x10020, 0, 0x3f800000) &&
           RT9(0x1004f, 0, 0, 1024, 768) && resolve_target9(&f));
    assert(!f.tl.x && !f.tl.y && f.tl.width == 1024 && f.tl.height == 768 &&
           !f.tl.near_z && f.tl.far_z == 0x3f800000 && !f.rect.left && !f.rect.top &&
           f.rect.right == 1024 && f.rect.bottom == 768);
    // A different surface can have exactly the same dimensions. Compare
    // against the pending handle even before the first draw resolves it.
    assert(keep_surface8(&f, 29, 5*FB_SIZE, 4096, 1024, 768, FALSE));
    assert(RT9(0x1001c, 7, 8, 110, 112) &&
           RT9(0x1004f, 2, 3, 120, 126) && RT9(0x10055, 0, 29));
    assert(!f.tl.x && f.tl.width == 1024 && !f.rect.top && f.rect.right == 1024);
    assert(RT9(0x1001c, 7, 8, 110, 112) &&
           RT9(0x1004f, 2, 3, 120, 126) && RT9(0x10055, 0, 29));
    assert(f.tl.x == 7 && f.tl.width == 110 && f.rect.top == 3 && f.rect.right == 120);
    assert(RT9(0x10055, 0, 11) && resolve_target9(&f) && !binds && !stores && f.dirty);
    assert(!f.tl.y && f.tl.height == 768 && !f.rect.left && f.rect.bottom == 768);
    assert(RT9(0x10056, 32) && !resolve_target9(&f)); // new depth is smaller
    assert(!binds && !stores && f.dirty);
    assert(RT9(0x10055, 0, 31) && f.rect.right == 128 && f.rect.bottom == 128);
    assert(RT9(0x1001c, 7, 8, 110, 112) && RT9(0x1004f, 2, 3, 126, 124));
    assert(resolve_target9(&f) && binds == 1 && stores == 1 && f.handle == 31 && f.zHandle == 32);
    assert(f.tl.x == 7 && f.tl.width == 110 && f.rect.left == 2 && f.rect.bottom == 124);
    assert(RT9(0x10056, 0) && resolve_target9(&f) && !f.target.depth && f.tl.x == 7);
    assert(RT9(0x10055, 0, 0) && !resolve_target9(&f));
    assert(!RT9(0x1002a, 1, 0, 0, 0, 0, 0, 128, 128) && !f.dirty);
    assert(RT9(0x10055, 0, 11) && RT9(0x10056, 12));
    assert(RT9(0x2a, 3, 0, 0, 0) && f.dirty && f.target.depth == 2*FB_SIZE);
    assert(f.rect.left == 0 && f.rect.right == 1024 && f.tl.x == 0 && f.tl.height == 768);
    assert(!keep_surface8(&f, 33, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24S8));
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X8));
    f.d24s8 = TRUE;
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X8 + 1));
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 2048, 1024, 768, SURFACE_D24X8));
    assert(!keep_surface8(&f, 35, XPDM_BYTES - FB_SIZE + 4, 4096, 1024, 768, SURFACE_D24X8));
    assert(!keep_surface8(&f, 33, 3*FB_SIZE, 2048, 1024, 768, SURFACE_D24S8));
    assert(!keep_surface8(&f, 33, XPDM_BYTES - FB_SIZE + 4, 4096, 1024, 768, SURFACE_D24S8));
    assert(keep_surface8(&f, 33, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24S8));
    assert(RT9(0x10056, 33) && resolve_target9(&f) && f.packed_depth == SURFACE_D24S8);
    assert(last_store_version == XPDM_VERSION && last_bind_version == XPDM_VERSION_D24S8);
    // Clearing colour and Z leaves the stencil untouched. A full
    // clear of all three planes may skip the load from local memory.
    for (DWORD mask = 1; mask <= 7; ++mask) {
        f.dirty = FALSE;
        f.reload_target = TRUE;
        DWORD old = binds;
        assert(RT9(0x2a, mask, 0, 0, 0xab) && f.dirty && !f.reload_target);
        assert(binds == old + (mask != 7) && last_bind_version == XPDM_VERSION_D24S8);
    }
#ifdef RS_XPDM_STENCIL4
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X4S4));
    f.d24x4s4 = TRUE;
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X4S4 + 1));
    assert(!keep_surface8(&f, 35, 3*FB_SIZE, 2048, 1024, 768, SURFACE_D24X4S4));
    assert(keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X4S4));
    assert(RT9(0x10056, 35) && resolve_target9(&f) && f.packed_depth == SURFACE_D24X4S4);
    for (DWORD mask = 1; mask <= 7; ++mask) {
        f.dirty = FALSE;
        f.reload_target = TRUE;
        DWORD old = binds;
        assert(RT9(0x2a, mask, 0, 0, 0xab) && f.dirty && !f.reload_target);
        assert(binds == old + (mask != 7) && last_bind_version == XPDM_VERSION_D24S8);
        assert(f.packet.clear == mask && (!(mask & 4) || f.packet.clear_stencil == 11));
    }
    assert(!keep_surface8(&f, 36, 4*FB_SIZE, 2048, 1024, 768, SURFACE_D15S1));
    f.d15s1 = TRUE;
    assert(!keep_surface8(&f, 36, 4*FB_SIZE, 2044, 1024, 768, SURFACE_D15S1));
    assert(keep_surface8(&f, 36, 4*FB_SIZE, 2048, 1024, 768, SURFACE_D15S1));
    assert(RT9(0x10056, 36) && resolve_target9(&f) && f.packed_depth == SURFACE_D15S1);
    assert(last_store_version == XPDM_VERSION_D24S8 && last_bind_version == XPDM_VERSION);
    for (DWORD mask = 1; mask <= 7; ++mask) {
        f.dirty = FALSE;
        f.reload_target = TRUE;
        DWORD old = binds;
        assert(RT9(0x2a, mask, 0, 0, 0xab) && f.dirty && !f.reload_target);
        assert(binds == old + (mask != 7) && last_bind_version == XPDM_VERSION);
        assert(f.packet.clear == mask && (!(mask & 4) || f.packet.clear_stencil == 1));
    }
    assert(RT9(0x10056, 33) && resolve_target9(&f) && f.packed_depth == SURFACE_D24S8);
    assert(last_store_version == XPDM_VERSION && last_bind_version == XPDM_VERSION_D24S8);
    assert(RT9(0x2a, 4, 0, 0, 0xab) && f.packet.clear_stencil == 0xab);
#endif
    // Two handles with identical storage must retain distinct stencil rules.
    assert(keep_surface8(&f, 35, 3*FB_SIZE, 4096, 1024, 768, SURFACE_D24X8));
    assert(RT9(0x10056, 35) && resolve_target9(&f) && f.packed_depth == SURFACE_D24X8);
    assert(last_store_version == XPDM_VERSION_D24S8 && last_bind_version == XPDM_VERSION_D24S8);
    for (DWORD mask = 1; mask <= 7; ++mask) {
        f.dirty = FALSE;
        f.reload_target = TRUE;
        DWORD old = binds;
        if (mask & 4) {
            assert(!RT9(0x2a, mask, 0, 0, 0xab) && !f.dirty && f.reload_target && binds == old);
        } else {
            assert(RT9(0x2a, mask, 0, 0, 0xab) && f.dirty && !f.reload_target);
            assert(binds == old + (mask != 3) && !f.packet.clear_stencil);
            assert(f.packet.clear == (mask & 2 ? mask | 4 : mask));
        }
    }
    assert(RT9(0x10056, 33) && resolve_target9(&f) && f.packed_depth == SURFACE_D24S8);
    assert(RT9(0x2a, 4, 0, 0, 0xab) && f.packet.clear_stencil == 0xab);
    assert(RT9(0x10056, 12) && resolve_target9(&f) && !f.packed_depth);
    assert(last_store_version == XPDM_VERSION_D24S8 && last_bind_version == XPDM_VERSION);
    assert(!keep_color9(&f, 34, 5*FB_SIZE, 512, 128, 128, RS8_8888, FALSE));
    f.argb = TRUE;
    assert(!keep_color9(&f, 34, 0, 4096, 1024, 768, RS8_8888, FALSE));
    assert(keep_color9(&f, 34, 5*FB_SIZE, 512, 128, 128, RS8_8888, TRUE));
    assert(!RT9(0x10055, 0, 34));
    assert(keep_color9(&f, 34, 5*FB_SIZE, 512, 128, 128, RS8_8888, FALSE));
    assert(RT9(0x10055, 0, 34) && !f.alpha_target);
    reject_exchange = XPDM_BIND;
    assert(!resolve_target9(&f) && !f.alpha_target);
    reject_exchange = 0;
    assert(resolve_target9(&f) && f.alpha_target);
    assert(RT9(0x2a, 1, 0x407f80ff, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_ARGB));
    assert(RT9(0x10056, 33) && RT9(0x2a, 7, 0x10203040, 0, 8));
    assert(f.packet.op == (RS8_CLEAR | RS8_ARGB | RS8_D24S8));
    assert(keep_color9(&f, 34, 5*FB_SIZE, 512, 128, 128, RS8_X8888, FALSE));
    assert(RT9(0x10055, 0, 34) && resolve_target9(&f) && !f.alpha_target);
    assert(RT9(0x2a, 1, 0, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_D24S8));
#define MRT9(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), 3)
    // The same depth surface is larger than all four colour surfaces.
    f.mrt = TRUE;
    assert(!RT9(0x10055, 2, 33) && !RT9(0x10055, 4, 34));
    assert(RT9(0x10055, 3, 11) && !resolve_target9(&f)); // mismatched size
    assert(RT9(0x10055, 3, 31) && !resolve_target9(&f)); // aliases depth
    assert(RT9(0x10055, 3, 34) && !resolve_target9(&f)); // aliases colour
    for (unsigned i = 0; i < 3; ++i)
        assert(keep_color9(&f, 35+i, (6+i)*FB_SIZE, 512+i*4, 128, 128,
                           i == 1 ? RS8_X8888 : RS8_8888, FALSE));
    assert(RT9(0x10055, 3, 37) && resolve_target9(&f)); // sparse
    assert(f.extra_bound && !f.targets.extra[0].pitch && f.targets.extra[2].pitch == 520);
    assert(RT9(0x10055, 1, 37) && !resolve_target9(&f));
    assert(MRT9(0x10055, 1, 35, 0x10055, 2, 36) && resolve_target9(&f));
    assert(MRT9(0x10027, 0, 54, 0, 0x30008, 190, 6, 191, 0x12, 192, 9, 0x10027, 1, 54, 0));
    assert(!f.extra_write[0] && MRT9(0x10027, 3, 54, 0, 0x10027, 4, 54, 0));
    assert(RT9(0x2a, 1, 0, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_D24S8 | RS8_MRT));
    assert(f.targets.extra[0].flags == 22 && f.targets.extra[1].flags == 2 && f.targets.extra[2].flags == 25);
    assert(RT9(0x2a, 6, 0, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_D24S8));
    release_surface8(&f, 36, 0);
    assert(!resolve_target9(&f));
    assert(MRT9(0x10055, 2, 0, 0x10055, 3, 0, 0x10055, 1, 0) && !f.extra_bound && resolve_target9(&f));
    // An old device accepts the equal-width floating surface only.
    f.fp_targets = TRUE;
    assert(keep_color9(&f, 38, 9*FB_SIZE, 512, 128, 128, RS8_R32F, FALSE));
    assert(keep_color9(&f, 39, 10*FB_SIZE, 256, 128, 128, RS8_R16F, FALSE));
    assert(keep_color9(&f, 40, 11*FB_SIZE, 2048, 128, 128, RS8_ABGR32F, FALSE));
    assert(RT9(0x10055, 1, 38) && resolve_target9(&f) && f.fp_bound);
#ifdef RS_XPDM_MRT_SRGB
    // Keep the state set while moving X8 off slot zero. Old hosts
    // need the original packet when the primary target is R32F.
    f.srgb = TRUE;
    f.srgb_write = TRUE;
    assert(RT9(0x2a, 1, 0x59204080, 0, 0) && (f.packet.op & RS8_SRGB_WRITE));
    assert(RT9(0x10055, 0, 38) && RT9(0x10055, 1, 34));
    assert(RT9(0x2a, 1, 0x59204080, 0, 0) && !(f.packet.op & RS8_SRGB_WRITE));
    f.mrt_srgb = TRUE;
    assert(RT9(0x2a, 1, 0x59204080, 0, 0));
    assert(f.packet.op == (RS8_CLEAR | RS8_D24S8 | RS8_MRT | RS8_FLOAT_TARGETS | RS8_SRGB_WRITE));
    assert(!write_srgb8(&f, FALSE)); // a draw with only RT0
    assert(RT9(0x2a, 6, 0, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_D24S8));
    assert(RT9(0x10055, 1, 0) && RT9(0x10055, 3, 35));
    assert(RT9(0x2a, 1, 0x59204080, 0, 0) && (f.packet.op & RS8_SRGB_WRITE));
    assert(RT9(0x10055, 3, 0) && RT9(0x2a, 1, 0, 0, 0) && !(f.packet.op & RS8_SRGB_WRITE));
    assert(RT9(0x10055, 0, 34) && RT9(0x10055, 1, 38) && resolve_target9(&f));
    f.srgb_write = f.srgb = f.mrt_srgb = FALSE;
#endif
    assert(RT9(0x10055, 2, 39) && !resolve_target9(&f));
    f.independent_bits = TRUE;
    assert(RT9(0x10055, 3, 40) && resolve_target9(&f));
    assert(!f.formats[0] && f.formats[1] == RS8_R32F && f.formats[2] == RS8_R16F &&
           f.formats[3] == RS8_ABGR32F && f.targets.extra[2].flags == 25);
    assert(RT9(0x2a, 1, 0, 0, 0) && f.packet.op == (RS8_CLEAR | RS8_D24S8 | RS8_MRT | RS8_FLOAT_TARGETS));
    assert(keep_color9(&f, 40, 10*FB_SIZE+128, 2048, 128, 128, RS8_ABGR32F, FALSE));
    assert(!resolve_target9(&f)); // overlap despite differing pitches
    assert(keep_color9(&f, 40, 11*FB_SIZE, 2048, 128, 127, RS8_ABGR32F, FALSE));
    assert(!resolve_target9(&f)); // differing height
    assert(MRT9(0x10055, 2, 0, 0x10055, 3, 0, 0x10055, 1, 0) && resolve_target9(&f) && !f.fp_bound);
    assert(!keep_color9(&f, 34, 5*FB_SIZE, 512, 128, 128, RS8_565, FALSE));
    assert(!surface8(&f, 34));
    assert(RT9(0x10055, 0, 31));
    release_surface8(&f, 31, 0);
    assert(!resolve_target9(&f));
#undef MRT9
#undef RT9
    puts("Direct3D 9: deferred colour/depth pairs, viewport, NULL and stale handles OK");
}
