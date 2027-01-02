// Exercise state blocks across command buffers. The lifetime of each host
// buffer ends immediately, just as the NT runtime can reuse a DP2 page.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL block_send8(Frame *f, const DWORD *src, DWORD length, unsigned align)
{
    BYTE buf[1024];
    DWORD error;
    assert(length + align <= sizeof buf);
    memcpy(buf + align, src, length);
    return commands(f, buf + align, length, NULL, &error);
}

// The same DP2 opcode carries D3DTFP (1..3) for DirectX 6/7 and
// D3DTEXF (0..2) for DirectX 8/9. State blocks store the wire value.
static void test_mip_runtime(void)
{
    static Frame f;
    for (unsigned v = 2; v <= 5; ++v) for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        f.legacy_dp2 = legacy_runtime7(v);
        unsigned base = v < 4 ? 1 : 0;
        for (unsigned m = 0; m < 3; ++m) {
            DWORD set[] = {0x30019, 18<<16, m+base, (18<<16)|1, m+base, (18<<16)|2, m+base};
            assert(block_send8(&f, set, sizeof set, a));
            assert(f.packet.style.stage.mip == m+1 && f.second.layer.stage.mip == m+1 &&
                   f.third.layer.stage.mip == m+1);
        }
        assert(!block_send8(&f, (DWORD[]){0x10019, 18<<16, base+3}, 12, a));
        assert(!block_send8(&f, (DWORD[]){0x10019, 18<<16, base-1}, 12, a));
        assert(f.packet.style.stage.mip == 3);
        DWORD save[] = {0x10027, 0, 7, 1, 0x10019, 18<<16, base, 0x10027, 1, 7, 1};
        assert(block_send8(&f, save, sizeof save, a) && f.packet.style.stage.mip == 3);
        DWORD apply[] = {0x10027, 3, 7, 0, 0x10027, 2, 7, 0};
        assert(block_send8(&f, apply, sizeof apply, a) && f.packet.style.stage.mip == 1);
        assert(!f.block_count);
        free_blocks8(&f);
    }
    puts("Direct3D 6/7/8/9: mip filters, three stages, state blocks and unaligned DP2 OK");
}

static void test_blocks8(void)
{
    static Frame f;
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        f.packet.width = 800;
        f.packet.height = 600;
        f.matrix_palette = TRUE;
        vertex_init8(&f);
        assert(f.extra_world[254][0] == 0x3f800000);
        f.extra_world[0][0] = 0;
        DWORD key = UINT32_MAX, light = 0xff334400;
#define PUSH_STATE8(...) block_send8(&f, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}), a)
        // A state block can change WRAPn without also recording the
        // texture coordinate index. Exercise both fields independently.
        assert(PUSH_STATE8(0x10008, 128, 1) && !f.has_wrap);
        f.coordinate_wrap = TRUE;
        f.ps20 = TRUE;
        // Unused bits in a legacy WRAP0 must not poison the command
        // buffer. The state following it must execute, too.
        assert(PUSH_STATE8(0x20008, 128, 0xfffffffe, 129, 5));
        assert(texture_ok(&f) && f.packet.style.stage.coord == 0xe0000000 && f.wrap[1] == 5);
        assert(PUSH_STATE8(0x20008, 128, 0xfffffffc, 129, 0));
        assert(texture_ok(&f) && f.packet.style.stage.coord == 0xc0000000);
        assert(PUSH_STATE8(0x10008, 128, 16) && texture_ok(&f) && !f.packet.style.stage.coord);
        assert(!PUSH_STATE8(0x10019, 11 << 16, 0x10000000));
        assert(PUSH_STATE8(0x10027, 0, key, 1, 0x30008, 128, 1, 129, 2, 135, 12, 0x10027, 1, key, 1));
        assert(texture_ok(&f) && !rs8_wrap_flags(&f.packet.style.stage));
        assert(PUSH_STATE8(0x10019, 11 << 16, 3, 0x10027, 3, key, 0));
        assert(texture_ok(&f) && f.packet.style.stage.coord == 0x10000003);
        assert(f.second.layer.stage.coord == 0x20000001 && f.sampler20[1].coord == 0xc0000007);
        assert(PUSH_STATE8(0x10008, 128, 0, 0x10027, 4, key, 0));
        assert(PUSH_STATE8(0x10019, 11 << 16, 2u << 16, 0x10008, 128, 2));
        assert(texture_ok(&f) && f.packet.style.stage.coord == 0x20020000);
        assert(PUSH_STATE8(0x10027, 3, key, 0, 0x10027, 2, key, 0));
        assert(texture_ok(&f) && f.packet.style.stage.coord == 2u << 16);
        assert(PUSH_STATE8(0x20008, 129, 0, 135, 0, 0x10019, 11 << 16, 0));
        assert(texture_ok(&f) && f.second.layer.stage.coord == 1 && f.sampler20[1].coord == 7);
        f.ps20 = FALSE;
        DWORD begin[] = {0x10027, 0, key, 1};
        for (unsigned i = 0; i < sizeof begin; ++i)
            assert(!block_send8(&f, begin, i, a) && !f.recording);
        assert(!PUSH_STATE8(39) && !PUSH_STATE8(0x10027, 1, key, 0) && !PUSH_STATE8(0x10027, 0, 0, 0));
        assert(!PUSH_STATE8(0x10027, 3, key, 0) && !PUSH_STATE8(0x10027, 5, key, 1));
        assert(PUSH_STATE8(0x10027, 0, key, 1));
        assert(!PUSH_STATE8(0x10027, 0, 2, 0) && !PUSH_STATE8(0x10027, 1, 2, 0));
        assert(!PUSH_STATE8(0x10027, 4, key, 0) && !PUSH_STATE8(0x10029, 1, 0));
        assert(!PUSH_STATE8(0x10008, 62, 1) && !f.inside);
        assert(!PUSH_STATE8(0x10019, 18 << 16, 3));
        assert(!PUSH_STATE8(0x10022, 1, 2) && !PUSH_STATE8(0x10022, 1, 3));
        assert(!PUSH_STATE8(0x10030, RS8_VS_CONSTANTS, 1, 1, 2, 3, 4));
        assert(!PUSH_STATE8(0x10039, 7, 2, 1, 2, 3, 4));
        assert(PUSH_STATE8(0x30008, 23, 4, 24, 0xabc, 156, 7));
        assert(PUSH_STATE8(0x30019, 12 << 16, 1, 14 << 16, 2, 18 << 16, 1));
        assert(PUSH_STATE8(0x1001c, 17, 18, 640, 480, 0x10020, 5, 13));
        assert(PUSH_STATE8(0x1004f, 7, 8, 793, 592, 0x10008, 174, 1));
        assert(!f.scissor && f.rect.right == 800 && f.rect.bottom == 600);
        assert(PUSH_STATE8(0x10021, 42, 0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 65));
        assert(PUSH_STATE8(0x10024, 0x80000101, 99,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0));
        assert(PUSH_STATE8(0x10024, 511, 65,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,37));
        assert(f.extra_world[254][0] == 0x3f800000);
        assert(PUSH_STATE8(0x1002f, 0x102, 0x10038, 0));
        assert(PUSH_STATE8(0x10030, RS8_VS_CONSTANTS - 1, 1, 1, 2, 3, 4));
        assert(PUSH_STATE8(0x10039, 7, 1, 5, 6, 7, 8));
        DWORD lamp[3 + sizeof(RS8Light) / 4] = {0x10022, light, 2, 3, 22};
        assert(block_send8(&f, lamp, sizeof lamp, a));
        lamp[4] = 88;
        assert(PUSH_STATE8(0x10022, light, 0, 0x10027, 1, key, 1));
        assert(!f.recording && f.block_count == 1 && !f.packet.style.compare_z && !f.tl.count);
        assert(!f.stream.fvf && !f.pixel.constants[7][0] && !f.extra_world[0][0]);
        assert(!PUSH_STATE8(0x10027, 0, key, 0));
        assert(PUSH_STATE8(0x10027, 3, key, 0));
        RS8Style *s = &f.packet.style;
        assert(s->compare_z == 4 && s->reference == 0xbc && f.point.sprite == 1);
        assert(s->stage.u == 1 && s->stage.v == 2 && s->stage.mip == 2);
        assert(f.tl.x == 17 && f.tl.y == 18 && f.tl.width == 640 && f.tl.height == 480);
        assert(f.scissor && f.rect.left == 7 && f.rect.top == 8 && f.rect.right == 793 && f.rect.bottom == 592);
        assert(f.tl.near_z == 5 && f.tl.far_z == 13 && f.tl.surface.diffuse[0] == 42);
        assert(f.stream.fvf == 0x102 && f.extra_world[0][0] == 0x3f800000);
        assert(f.extra_world[254][0] == 65 && f.extra_world[254][15] == 37);
        assert(f.constants.bits[RS8_VS_CONSTANTS - 1][3] == 4 && f.pixel.constants[7][3] == 8);
        assert(f.tl.count == 1 && f.tl.lights[0].diffuse[0] == 22);

        // Capture updates the same entries, including disabled sparse lights.
        assert(PUSH_STATE8(0x1004f, 17, 18, 20, 22, 0x10008, 174, 0));
        assert(block_send8(&f, lamp, sizeof lamp, a));
        assert(PUSH_STATE8(0x10022, light, 1, 0x10008, 23, 2, 0x10027, 4, key, 0));
        assert(PUSH_STATE8(0x10022, light, 0, 0x20008, 22, 3, 23, 8));
        f.tl.x = 0;
        f.rect.top = 48;
        f.scissor = TRUE;
        f.pixel.constants[7][0] = 21;
        f.stream.vb = 34;
        assert(PUSH_STATE8(0x20027, 3, key, 0, 2, key, 0));
        assert(!f.block_count && f.tl.x == 17 && s->compare_z == 2 && s->cull == 3);
        assert(!f.scissor && f.rect.top == 18);
        assert(f.stream.vb == 34 && f.pixel.constants[7][0] == 5);
        assert(!f.tl.count && source8(&f, light, FALSE)->diffuse[0] == 88);
        assert(!PUSH_STATE8(0x10027, 2, key, 0));
        // The pixel-only group on NT5 contains 16 float4s. Require
        // every byte and stop at c7, then read the next opcode exactly.
        DWORD group[3 + 64 + 4] = {0x10039, 0, 16};
        for (unsigned i = 0; i < 64; ++i) group[3 + i] = 100 + i;
        group[67] = 0x10027;
        group[68] = 1;
        group[69] = key;
        group[70] = 2;
        assert(!block_send8(&f, group, sizeof group, a));
        assert(PUSH_STATE8(0x10027, 0, key, 2));
        assert(!block_send8(&f, group, 67 * 4 - 1, a) && !f.recording->count);
        group[1] = 1;
        assert(!block_send8(&f, group, sizeof group, a) && !f.recording->count);
        group[1] = 0;
        assert(block_send8(&f, group, sizeof group, a));
        assert(PUSH_STATE8(0x20027, 3, key, 0, 2, key, 0));
        assert(f.pixel.constants[0][0] == 100 && f.pixel.constants[7][3] == 131);
        // A shader block keeps the handle and reapplies DEF on binding.
        // It must never dereference the old allocation after deletion.
        assert(PUSH_STATE8(0x10036, 17, 44, 0xffff0101u, 81, 0xa00f0007, 4, 3, 2, 1,
                           1, 0x800f0000, 0xa0e40007, 0xffff));
        assert(PUSH_STATE8(0x10027, 0, key, 0, 0x10038, 17, 0x10027, 1, key, 0));
        assert(!f.active_ps && f.pixel.constants[7][3] == 131);
        assert(PUSH_STATE8(0x10027, 3, key, 0) && f.active_ps && f.pixel.constants[7][3] == 1);
        assert(PUSH_STATE8(0x10037, 17) && !f.active_ps);
        assert(!PUSH_STATE8(0x10027, 3, key, 0));
        assert(PUSH_STATE8(0x10027, 2, key, 0));
        for (unsigned i = 1; i <= BLOCK_HANDLES; ++i)
            assert(PUSH_STATE8(0x20027, 0, i, 0, 1, i, 0));
        assert(!PUSH_STATE8(0x10027, 0, key, 0));
        assert(PUSH_STATE8(0x20027, 2, 2, 0, 0, key, 0));
        // Exhaust the per-block byte limit. Context teardown owns the
        // unfinished block even when the next command fails.
        for (unsigned i = 0; i < BLOCK_WORDS / 3; ++i) assert(PUSH_STATE8(0x10008, 23, 1));
        assert(!PUSH_STATE8(0x10008, 23, 1));
        free_blocks8(&f);
        assert(!f.block_count && !f.recording);
#undef PUSH_STATE8
    }
    puts("Direct3D 8: bounded state block recording, capture, replay and teardown OK");
}
