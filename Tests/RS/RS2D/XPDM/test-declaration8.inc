// DX8 program manager, lifetime and constant visibility across shader
// switches. Use real command bytes, including unaligned payloads.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void program_draws(void)
{
    static Frame f;
    f.fill = 3;
    register_buffer8(&f, 1, 0x70000, 128);
    const Vertices *v = NULL;
#define SEND(...) token8(&f, v, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    DWORD create[] = {
        0x1002d, 0x10000800, 40, 52,
        0x20000000, 0x40020000, 0x50010000, 0x40040005,
        0x82000000, 1, 2, 3, 4, UINT32_MAX,
        0xfffe0101u, 0x2fffe, 0x100, 0x200, 0,
        20, 0xc00f0000, 0x90e40000, 0xa0e40000,
        1, 0xd00f0000, 0x90e40005, 0xffff
    };
    DWORD handle = create[1], error = 0;
    BYTE bytes[sizeof create + 4];
    for (unsigned i = 0; i < 4; ++i) {
        memcpy(bytes + i, create, sizeof create);
        for (unsigned n = 0; n < sizeof create; ++n)
            assert(!commands(&f, bytes + i, n, NULL, &error));
        assert(commands(&f, bytes + i, sizeof create, NULL, &error));
        assert(SEND(0x10030, 0, 2, 9, 9, 9, 9, 8, 8, 8, 8));
        assert(SEND(0x1002f, handle) && f.active_vs);
        assert(f.active_vs->code.input[5] == 16 * 256 + 5 && f.active_vs->code.size == 7);
        assert(f.constants.bits[0][2] == 3 && f.constants.bits[1][0] == 8);
        assert(SEND(0x10031, 0, 1, 20) && SEND(0x10034, 4, 0, 2));
        assert(f.packet.op == RS8_VS_DRAW && f.binding.layers == 1);
        assert(SEND(0x10030, 0, 1, 6, 6, 6, 6) && f.constants.bits[0][0] == 6);
        assert(SEND(0x1002f, 0x42) && !f.active_vs && f.constants.bits[0][0] == 6);
        assert(SEND(0x1002f, handle) && f.constants.bits[0][0] == 1);
        // Size arithmetic, stream selection, bad register and opcode.
        static const DWORD bad[][2] = {{1,0}, {2,UINT32_MAX - 3}, {3,0xfffffffc},
            {4,0x20000001}, {5,0x40020010}, {6,0x50000000}, {7,0x40040000},
            {8,0x82000060}, {13,0}, {14,0xfffe0200}, {15,0x7ffffffe}, {19,25},
            {20,0x800f0000}, {21,0x90e40010}, {22,0xa0e4005d}, {26,0}};
        for (unsigned j = 0; j < sizeof bad / sizeof *bad; ++j) {
            memcpy(bytes + i, create, sizeof create);
            memcpy(bytes + i + 4 * bad[j][0], &bad[j][1], 4);
            assert(!commands(&f, bytes + i, sizeof create, NULL, &error) && f.active_vs);
        }
        assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_VS_DRAW);
        DWORD destroy[] = {0x1002e, handle};
        memcpy(bytes + i, destroy, sizeof destroy);
        assert(commands(&f, bytes + i, sizeof destroy, NULL, &error) && !f.active_vs && !f.stream.fvf);
        assert(!SEND(0x1002e, handle) && !SEND(0x10034, 4, 0, 1));
    }
    assert(!SEND(0x10030, 95, 2, 0, 0, 0, 0, 0, 0, 0, 0) &&
           !SEND(0x10030, 1, UINT32_MAX) && !SEND(0x10030, UINT32_MAX, 1, 0, 0, 0, 0));
    assert(SEND(0x10030, 95, 1, 3, 4, 5, 6) && f.constants.bits[95][3] == 6);
    assert(SEND(0x1002d, 5, 20, 0, 0x20000000, 0x40020000, 0x40040005, 0x40010007, UINT32_MAX));
    assert(SEND(0x1002f, 5) && f.stream.fvf == 0x142);
    assert(SEND(0x10031, 0, 1, 24) && SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_MODEL);
#ifdef RS_XPDM_GPU
    // The same declaration is reused after each render-state change.
    // A stale flag from the previous draw would change the next grid.
    assert(SEND(0x10008, 136, 0) && SEND(0x10034, 4, 0, 1));
    assert(f.packet.viewport_order == RS8_SCALE_MATRIX);
    assert(SEND(0x10008, 136, 1) && SEND(0x10034, 4, 0, 1));
    assert(!f.packet.viewport_order);
#endif
    assert(!SEND(0x1002d, 7, 16, 0, 0x20000000, 0x40020000, 0x40040009, UINT32_MAX));
    assert(!SEND(0x1002f, 7));
    // Exercise an input ending at byte 256 and the first invalid DWORD.
    VertexFunction8 wide = {0};
    DWORD span[] = {0x20000000, 0x500f0000, 0x500f0000, 0x500f0000,
                    0x500f0000, 0x50030000, 0x4000000f, UINT32_MAX};
    assert(vs_declare8(&wide, (const BYTE *)span, sizeof span));
    assert(wide.code.input[15] == ((252 << 8) | 1));
    span[5] += 0x10000;
    wide = (VertexFunction8){0};
    assert(!vs_declare8(&wide, (const BYTE *)span, sizeof span));
    free_programs8(&f);
    free_programs8(&f);
    assert(!f.active_vs && !find_vertex8(&f, 5, FALSE));
    // Definitions may cross word boundaries and overwrite declarations.
    DWORD sparse[] = {0x1002d, 23, 48, 68, 0x20000000, 0x40020000, 0x8400001f,
                11, 12, 13, 14, 21, 22, 23, 24, UINT32_MAX,
                0xfffe0101u, 81, 0xa00f0020, 31, 32, 33, 34,
                81, 0xa00f005f, 41, 42, 43, 44, 1, 0xc00f0000, 0x90e40000, 0xffff};
    assert(commands(&f, (BYTE *)sparse, sizeof sparse, NULL, &error));
    assert(SEND(0x1002f, 23) && f.constants.bits[31][3] == 14 &&
           f.constants.bits[32][0] == 31 && f.constants.bits[95][3] == 44);
    assert(SEND(0x10030, 32, 1, 1, 1, 1, 1) && SEND(0x1002f, 23) &&
           f.constants.bits[32][0] == 31);
    DWORD drop[] = {0x1002e, 23};
    assert(commands(&f, (BYTE *)drop, sizeof drop, NULL, &error) && !f.vs_count);
    drop[1] = handle;
    for (unsigned j = 0; j < VS_HANDLES; ++j) {
        create[1] = handle + j;
        create[8] = 0x82000000 + (j & 1 ? 64 : 63);
        assert(commands(&f, (BYTE *)create, sizeof create, NULL, &error));
        assert(SEND(0x1002f, create[1]) && f.constants.bits[create[8] & 127][2] == 3);
    }
    VertexFunction8 *moved = f.active_vs;
    assert(f.vs_count == VS_HANDLES && !SEND(0x1002d, 5, 12, 0, 0x20000000, 0x40020000, UINT32_MAX));
    assert(commands(&f, (BYTE *)drop, sizeof drop, NULL, &error) && f.vs_count == VS_HANDLES - 1 &&
           f.active_vs == moved && !f.vs[VS_HANDLES - 1]);
    assert(SEND(0x1002f, handle) && !f.active_vs && SEND(0x1002f, create[1]) && f.active_vs == moved);
    assert(commands(&f, (BYTE *)create, sizeof create, NULL, &error) && !f.active_vs &&
           f.vs_count == VS_HANDLES - 1);
    create[1] = handle;
    assert(commands(&f, (BYTE *)create, sizeof create, NULL, &error) && f.vs_count == VS_HANDLES);
    assert(commands(&f, (BYTE *)drop, sizeof drop, NULL, &error) && !f.vs[VS_HANDLES - 1]);
    free_programs8(&f);
    assert(!f.vs_count);
    pushes = 0;
    puts("Direct3D 8 DDI: vertex shader declarations, definitions, constants and handles OK");
#undef SEND
}
