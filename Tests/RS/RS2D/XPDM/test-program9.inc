// Exercise the DDI 9 stream with unaligned command-buffer snapshots.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static Upload9 copies9[RS8_WIDE_LODS];
static unsigned transfers9;
static BOOL transfer9(const Upload9 *copy, unsigned levels)
{
    assert(levels && levels <= RS8_WIDE_LODS);
    memcpy(copies9, copy, levels * sizeof(*copy));
    transfers9 = levels;
    return TRUE;
}

static void test_upload9(void)
{
    static Frame f;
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
    assert(PS9(0x10039, 7, 1, 8, 8, 8, 8, 0x10034, 4, 0, 1) && f.pixel.constants[7][2] == 2);
    assert(PS9(0x10027, 0, 5, 0, 0x10039, 7, 1, 1, 1, 1, 1, 0x10027, 1, 5, 0));
    assert(PS9(0x10027, 4, 5, 0, 0x10039, 7, 1, 3, 3, 3, 3, 0x10027, 3, 5, 0));
    assert(PS9(0x10038, 18, 0x10034, 4, 0, 1) && f.pixel.constants[7][2] == 8);
    free_blocks8(&f);
    free_pixels8(&f);
#undef PS9
    puts("Direct3D 9: pixel DEF scope and global constants in state blocks OK");
}

static void test_layout9(void)
{
    static Frame f;
    f.fill = 3;
    register_buffer8(&f, 7, 0x70000, 4096);
#define TOKEN9(...) token8(&f, NULL, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    // XYZRHW, diffuse and specular, then a vertex stream at byte 12.
    assert(TOKEN9(0x10047, 3, 3, 0, 0x90003, 16<<16, 0xa0004, 20<<16, 0x10a0004));
    assert(f.decl_count == 1 && TOKEN9(0x10049, 3) && f.stream.fvf == 0xc4);
    assert(TOKEN9(0x10050, 0, 7, 12, 24) && TOKEN9(0x10034, 4, 1, 1));
    assert(f.packet.op == RS8_DRAW && f.packet.fvf == 0xc4 && f.packet.vertices == 0x70024);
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
    assert(RT9(0x10055, 0, 31));
    release_surface8(&f, 31, 0);
    assert(!resolve_target9(&f));
#undef RT9
    puts("Direct3D 9: deferred colour/depth pairs, viewport, NULL and stale handles OK");
}
