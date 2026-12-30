// Mock only the NT attachment nodes used by the cube registration walk.
// All command bytes and handle code are shared with RS2D.DLL.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { DDSCAPS2_CUBEMAP = 0x200, DDSCAPS2_CUBEMAP_POSITIVEX = 0x400, DDSCAPS2_CUBEMAP_ALLFACES = 0xfc00 };
typedef struct { DWORD ignored; } Display;
typedef struct Surface *PDD_SURFACE_LOCAL;
typedef struct Link { PDD_SURFACE_LOCAL lpAttached; struct Link *lpLink; } Link, *PDD_ATTACHLIST;
typedef struct { DWORD wWidth, wHeight, base; } Global;
typedef struct { struct { DWORD dwCaps2; } ddsCapsEx; } Extended;
typedef struct Surface { Global *lpGbl; Extended *lpSurfMore; PDD_ATTACHLIST lpAttachList; } Surface;
static BOOL record_image(const Display *p, PDD_SURFACE_LOCAL s, RS8Image *image, DWORD *handles)
{
    assert(!handles);
    (void)p;
    *image = (RS8Image){1,1,RS8_565,1,.offset={s->lpGbl->base},.pitch={4}};
    return !!s->lpGbl->base;
}
#include "cubes8.inc"

static void pixel_commands(void)
{
    static Frame f;
    f.fill = 3;
    vertex_init8(&f);
    DWORD key = 0x80000102u;
    register_buffer8(&f, 1, 0x50000, 112);
    const Vertices *v = NULL;
#define SEND(...) token8(&f, v, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    assert(SEND(0x1002f, 0x10104) && SEND(0x10031, 0, 1, 28));
    assert(SEND(0x10036, key, 28, 0xffff0101u, 66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000, 0xffff));
    assert(SEND(0x10038, key) && f.active_ps && f.active_ps->samples == 1);
    assert(!SEND(0x10034, 4, 0, 1));
    assert(SEND(0x10039, 7, 1, 1, 2, 3, 4) && f.pixel.constants[7][2] == 3);
    // NT5 can send c0..c0 (exclusive) followed by another header.
    assert(SEND(0x20039, 0, 0, 6, 1, 9, 8, 7, 6) && f.pixel.constants[6][2] == 7);
    assert(SEND(0x10039, RS8_PS_CONSTANTS, 0) && f.pixel.constants[7][2] == 3);
    assert(!SEND(0x10039, RS8_PS_CONSTANTS + 1, 0) && !SEND(0x10039, 0, 1, 1, 2, 3));
    assert(!SEND(0x10039, 7, 2, 1, 2, 3, 4, 5, 6, 7, 8) && !SEND(0x10039, 0, UINT32_MAX));
    assert(!SEND(0x10036, key, 0xfffffffcu) && !SEND(0x10036, key, 8, 0xffff0101u, 0xffff));
    assert(!SEND(0x10036, key, 20, 0xffff0104u, 1, 0x800f0000, 0x90e40000, 0xffff));
    assert(!SEND(0x10036, 18, 24, RS8_PS12, 9, 0x800f0000, 0x90e40000, 0xa0e40000, 0xffff));
#ifdef RS_XPDM_GPU
    f.ps13 = TRUE;
    assert(SEND(0x10036, 18, 24, RS8_PS12, 9, 0x800f0000, 0x90e40000, 0xa0e40000, 0xffff));
    assert(f.ps_count == 2 && f.ps[1]->code.code[0] == RS8_PS12 && f.ps[1]->code.size == 5);
    assert(!SEND(0x10036, 18, 24, 0xffff0101u, 9, 0x800f0000, 0x90e40000, 0xa0e40000, 0xffff));
    assert(SEND(0x10036, 18, 52, RS8_PS13, 64, 0xb00f0000, 71, 0xb00f0001, 0xb0e40000,
                84, 0xb00f0002, 0xb0e40000, 1, 0x800f0000, 0xb0e40000, 0xffff));
    assert(f.ps_count == 2 && !f.ps[1]->samples && f.ps[1]->code.code[0] == RS8_PS13);
    DWORD drop13[] = {0x10037, 18}, error13;
    assert(commands(&f, (BYTE *)drop13, sizeof drop13, NULL, &error13) && f.ps_count == 1);
    assert(!SEND(0x10037, 18) && f.active_ps && f.active_ps->handle == key);
    assert(!SEND(0x10036, 18, 20, RS8_PS14, 1, 0x800f0000, 0x90e40000, 0xffff));
    assert(!SEND(0x10019, 5, 3));
    // Match the whole transport, including an untextured MOV. Old
    // hosts and ordinary shaders must not inherit a private endpoint.
    {
        PixelFunction8 shader = {.ps14=TRUE};
        RS8H5State h5 = {0};
        shader.full.size = rs8_h5_shader(shader.full.code,0);
        static Frame h;
        vertex_init8(&h);
        h.active_ps = &shader;
        h.ps14 = TRUE;
        h.packet.style.factor = RS8_H5_FACTOR;
        rs8_h5_encode(&h5, h.pixel.constants);
        assert(pixel_images8(&h) && !h.pixel.cubes);
        h.glide_combine = TRUE;
        assert(pixel_images8(&h) && h.pixel.cubes == RS8_PS_H5);
        shader.full.code[3] ^= 1;
        assert(pixel_images8(&h) && !h.pixel.cubes);
        shader.full.code[3] ^= 1;
        h.packet.style.factor ^= 1;
        assert(pixel_images8(&h) && !h.pixel.cubes);
        h.packet.style.factor = RS8_H5_FACTOR;
        h.split_constants = TRUE;
        assert(pixel_images8(&h) && !h.pixel.cubes);
        rs8_h5_encode(&h5, h.global_ps);
        assert(pixel_images8(&h) && h.pixel.cubes == RS8_PS_H5);
        h.active_ps = NULL;
        assert(pixel_images8(&h) && !h.pixel.cubes);
    }
    f.ps14 = TRUE;
    assert(f.high.extra[0].layer.stage.coord == 4 && f.high.extra[1].layer.stage.coord == 5);
    assert(SEND(0x10036, 18, 48, RS8_PS14, 64,0x80070004,0xb0e40000, RS8_PHASE,
                66,0x800f0005,0x80e40004, 1,0x800f0000,0x80e40005, 0xffff));
    assert(SEND(0x10038, 18) && f.active_ps->ps14 && f.active_ps->samples == 32);
    assert(!SEND(0x10034, 4, 0, 1));
    assert(SEND(0x10019, 5 | (7 << 16), 23) && SEND(0x10019, 5 | (18 << 16), 1));
    assert(SEND(0x10019, 5, 3) && !SEND(0x10019, 6, 3));
    RS8Image *sample5 = replace8(&f, 3);
    *sample5 = (RS8Image){1,1,RS8_565,1,.offset={FB_SIZE},.pitch={4}};
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS14_DRAW);
    f.projected = TRUE;
    assert(SEND(0x10019, 24 << 16, 0x103));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS14_DRAW && !(f.pixel.cubes & RS8_PS_PROJECTED));
    RS8PS14Code *full = &f.active_ps->full;
    assert(full->size == 11 && full->code[0] == RS8_PS14 && full->code[4] == RS8_PHASE);
    assert(!full->upper.maps[0] && full->upper.maps[1] == address8(sample5) && full->upper.bump[1][0] == 23);
    assert(full->upper.extra[1].layer.stage.mip == 2 && full->upper.extra[0].texture[15] == 0x3f800000);
    assert(SEND(0x10019, 5, 0) && !SEND(0x10034, 4, 0, 1));
    assert(SEND(0x10038, 0));
    for (unsigned j = 0; j < 6; ++j) {
        assert(SEND(0x10019, j, 3));
        assert(SEND(0x10019, (1u << 16) | j, 4));
    }
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE6 && f.binding.layers == 6);
    assert(f.tl.transform == 0x103 && f.pixel.cubes == RS8_PS_PROJECTED);
    assert(f.pixel.program == address8(&f.high) && f.high.maps[1] == address8(sample5));
#ifdef RS_XPDM_FIXED8
    f.ps20 = TRUE;
    for (unsigned j = 6; j < 8; ++j) {
        assert(SEND(0x10019, j, 3));
        assert(SEND(0x10019, (1u << 16) | j, 4));
    }
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE6 && f.binding.layers == 6);
    f.fixed8 = TRUE;
    assert(SEND(0x10019, 6 | (7u << 16), 0x3e800000));
    assert(SEND(0x10019, 7 | (24u << 16), 0x103));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE8 && f.binding.layers == 8);
    assert(f.pixel.program == address8(&f.fixed) && f.fixed.pair[0].maps[1] == address8(sample5));
    assert(f.fixed.pair[1].maps[0] == address8(sample5) && f.fixed.pair[1].maps[1] == address8(sample5));
    assert(f.fixed.pair[1].extra[0].layer.stage.coord == 6 && f.fixed.pair[1].extra[1].transform == 0x103);
    assert(f.fixed.pair[1].bump[0][0] == 0x3e800000 && f.fixed.pair[1].extra[1].texture[15] == 0x3f800000);
    assert(SEND(0x10019, 7, 47) && !SEND(0x10034, 4, 0, 1));
    assert(SEND(0x10019, 7 | (1u << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE8 && f.binding.layers == 7);
    assert(!f.fixed.pair[1].maps[1]);
    assert(SEND(0x10019, 6 | (1u << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE6 && f.pixel.program == address8(&f.high));
    for (unsigned j = 6; j < 8; ++j) {
        assert(SEND(0x10019, j, 0));
        assert(SEND(0x10019, j | (24u << 16), 0));
    }
    f.fixed8 = f.ps20 = FALSE;
#endif
    assert(SEND(0x10019, 5 | (1u << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_CASCADE6 && f.binding.layers == 5);
    assert(SEND(0x10019, 4 | (1u << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS_CASCADE && !f.pixel.program);
    assert(SEND(0x10019, 3 | (1u << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS_CASCADE && f.binding.layers == 3);
    assert(SEND(0x10019, 24 << 16, 0));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op != RS8_PS_CASCADE);
    f.projected = FALSE;
    for (unsigned j = 0; j < 6; ++j) {
        assert(SEND(0x10019, j, 0));
        assert(SEND(0x10019, (1u << 16) | j, j ? 1 : 0));
    }
    assert(SEND(0x10038, key) && commands(&f, (BYTE *)drop13, sizeof drop13, NULL, &error13));
    f.ps14 = FALSE;
    f.ps13 = FALSE;
#endif
    assert(f.active_ps && f.active_ps->handle == key);
    assert(SEND(0x10036, 17, 44, 0xffff0101u, 81, 0xa00f0007, 4, 3, 2, 1,
                1, 0x800f0000, 0xa0e40007, 0xffff));
    assert(SEND(0x10038, 17) && f.pixel.constants[7][2] == 2);
    assert(SEND(0x10039, 7, 1, 1, 1, 1, 1) && SEND(0x10038, 17) && f.pixel.constants[7][2] == 2);
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS_DRAW);
    assert(SEND(0x10038, key) && SEND(0x10019, 0, 3));
    Surface face[6];
    Global surface[6];
    Extended flags[6];
    Link link[6];
    for (unsigned i = 0; i < 6; ++i) {
        surface[i] = (Global){1,1,FB_SIZE+16*i};
        flags[i].ddsCapsEx.dwCaps2 = 0x200 | (0x400 << i);
        face[i] = (Surface){&surface[i], &flags[i], link+i};
        link[i] = (Link){face + (i+5)%6, NULL};
    }
    RS8Image *root = replace8(&f, 3);
    for (unsigned k = 0; k < 6; ++k) {
        assert(register_cube8(&f, NULL, face+k, root));
        unsigned slot = root - f.images;
        assert(f.cubes == 1 && f.cube[slot]);
        for (unsigned j = 0; j < 6; ++j) assert(f.cube[slot]->map.face[j].offset[0] == surface[j].base);
        assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS_DRAW && f.pixel.cubes == 1);
        forget8(&f, 3, FB_SIZE+128);
        assert(f.cubes == 1);
        forget8(&f, 3, FB_SIZE+16*((k+1)%6));
        assert(!f.cubes && !SEND(0x10034, 4, 0, 1));
        root = replace8(&f, 3);
    }
    PDD_SURFACE_LOCAL found[6];
    for (unsigned k = 0; k < 6; ++k) surface[k].wWidth = surface[k].wHeight = 13;
    assert(!cube_faces8(face, found, FALSE) && cube_faces8(face, found, TRUE));
    for (unsigned k = 0; k < 6; ++k) assert(found[k] == face+k);
    surface[5].wWidth = 12;
    assert(!cube_faces8(face, found, TRUE));
    for (unsigned k = 0; k < 6; ++k) surface[k].wWidth = 12;
    assert(!cube_faces8(face, found, TRUE));
    for (unsigned k = 0; k < 6; ++k) surface[k].wWidth = surface[k].wHeight = 1;
    link[0].lpLink = &link[0];
    assert(!register_cube8(&f, NULL, face, root));
    link[0].lpLink = NULL;
    flags[1] = flags[2];
    assert(!register_cube8(&f, NULL, face, root));
    surface[1].wWidth = 2;
    assert(!register_cube8(&f, NULL, face, root));
    assert(!f.cubes && SEND(0x10038, 0));
    DWORD destroy[] = {0x20037, key, 17}, error;
    assert(commands(&f, (BYTE *)destroy, sizeof destroy, NULL, &error));
    assert(!SEND(0x10038, key) && !SEND(0x10037, 17));
    *replace8(&f, 3) = (RS8Image){1,1,RS8_565,1,.offset={FB_SIZE},.pitch={4}};
    for (unsigned j = 0; j < 4; ++j) {
        assert(SEND(0x10019, j, 3));
        assert(SEND(0x10019, j | (1 << 16), 2));
        assert(SEND(0x10019, j | (2 << 16), 2));
        assert(SEND(0x10019, j | (11 << 16), 0));
    }
    assert(SEND(0x10019, 3 | (7 << 16), 77) && f.pixel.bump3[0] == 77);
    assert(SEND(0x10019, 3 | (18 << 16), 1) && f.pixel.fourth.layer.stage.mip == 2);
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_PS_CASCADE && f.binding.layers == 4);
    assert(SEND(0x10019, 3 | (1 << 16), 1));
    assert(SEND(0x10034, 4, 0, 1) && f.packet.op == RS8_TRIPLE);
    free_pixels8(&f);
    free_pixels8(&f);
    for (unsigned j = 0; j < PS_HANDLES; ++j)
        assert(SEND(0x10036, key + j, 28, 0xffff0101u, 66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000, 0xffff));
    assert(f.ps_count == PS_HANDLES && SEND(0x10038, key + PS_HANDLES - 1));
    PixelFunction8 *moved = f.active_ps;
    assert(!SEND(0x10036, 17, 28, 0xffff0101u, 66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000, 0xffff));
    DWORD drop[] = {0x10037, key};
    assert(commands(&f, (BYTE *)drop, sizeof drop, NULL, &error) && !f.ps[PS_HANDLES - 1] && f.active_ps == moved);
    assert(!SEND(0x10038, key) && f.active_ps == moved && SEND(0x10038, 0));
    assert(SEND(0x10038, key + PS_HANDLES - 1) && f.active_ps == moved);
    assert(SEND(0x10036, key + PS_HANDLES - 1, 28, 0xffff0101u, 66, 0xb00f0000,
                1, 0x800f0000, 0xb0e40000, 0xffff) && !f.active_ps && f.ps_count == PS_HANDLES - 1);
    assert(SEND(0x10036, key, 28, 0xffff0101u, 66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000, 0xffff));
    assert(SEND(0x10038, key) && commands(&f, (BYTE *)drop, sizeof drop, NULL, &error) && !f.active_ps && !f.ps[PS_HANDLES - 1]);
    free_pixels8(&f);
    assert(!f.ps_count);
    pushes = 0;
    puts("Direct3D 8 DDI: pixel programs, four samplers, six faces and release order OK");
#undef SEND
}
