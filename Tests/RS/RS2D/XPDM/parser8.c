/* Test the 32-bit Direct3D stream parser. No DDK or guest required.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "parser8-base.h"
static unsigned pushes;

#ifdef RS_XPDM_GPU
static RS8Style sent_style;
static unsigned sent_gather;
#endif
static BOOL send8(Frame *f, unsigned op)
{
    f->packet.op = op;
#ifdef RS_XPDM_GPU
    sent_style = f->packet.style;
    sent_gather = (op & RS8_GATHER) ? f->gather.count : 0;
    if (op & RS8_CLIP_TL) {
        assert(f->sm3 && f->split_constants && f->clipping && (f->packet.fvf & 14) == 4);
        op &= ~RS8_CLIP_TL;
    }
    if (op & RS8_TABLE_FOG) {
        assert(f->table_fog && sent_style.fog && !(op & (RS8_SEPARATE_FOG | RS8_GLIDE_FOG)));
        op &= ~RS8_TABLE_FOG;
    }
    if (op & RS8_GLIDE_FOG) {
        assert(f->glide_fog && (f->packet.fvf & 255) == 0xe4);
        assert(!!f->packet.fog_table == ((sent_style.fog & 3) == 2));
        op &= ~RS8_GLIDE_FOG;
    }
    BOOL alpha = f->alpha_target;
#ifdef RS_XPDM_GLIDE_8888
    if (f->glide_rgba) {
        assert((f->glide_chain32 || f->glide_window_base) && !f->target.rgb565 && !f->sampling.type && !f->fp_target);
        if (f->glide_window_base) assert(!f->glide_pages && !f->glide_timing && !f->glide_samples);
        alpha = TRUE;
    }
#endif
    assert(!!(op & RS8_ARGB) == !!alpha);
    if (op & RS8_USER_CLIP)
        assert((op & RS8_OUTPUT9) && f->user_clip && f->clipping && f->planes.mask == f->clip_mask);
    if (op & RS8_D15S1) {
        assert(f->d15s1 && f->packed_depth == SURFACE_D15S1 && !(op & RS8_D24S8));
        op &= ~RS8_D15S1;
    }
    op &= ~(RS8_OUTPUT | RS8_OUTPUT9 | RS8_D24S8 | RS8_ARGB | RS8_SRGB_WRITE | RS8_USER_CLIP |
            RS8_COUNT_SAMPLES | RS8_MRT | RS8_FLOAT_TARGETS | RS8_AA);
#endif
#ifdef RS_XPDM_VS
#ifdef RS_XPDM_PS
    if (op == RS8_PS_DRAW || op == RS8_PS14_DRAW || op == RS8_PS20_DRAW ||
        op == RS8_PS_CASCADE || op == RS8_CASCADE6 || op == RS8_CASCADE8) {
        assert(op == RS8_PS_CASCADE || ((op == RS8_CASCADE6 || op == RS8_CASCADE8) && f->pixel.program) ||
               (f->active_ps && f->pixel.program));
        ++pushes;
        return TRUE;
    }
#endif
    if (op == RS8_VS_DRAW || op == (RS8_VS_DRAW | RS8_GATHER)) {
        assert(f->active_vs && f->binding.program && f->binding.constants);
        ++pushes;
        return TRUE;
    }
#endif
    assert(op == RS8_DRAW || op == (RS8_DRAW | RS8_SCISSOR) || op == RS8_CLEAR ||
           op == RS8_MODEL || op == (RS8_MODEL | RS8_SCISSOR) ||
           op == (RS8_MODEL | RS8_GATHER) ||
           op == RS8_DUAL || op == RS8_DUAL_MODEL || op == RS8_ENV || op == RS8_ENV_MODEL ||
           op == RS8_TRIPLE || op == RS8_TRIPLE_MODEL);
    pushes++;
    return TRUE;
}

static void copies(void)
{
    BYTE src[160], out[160], want[160];
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = (BYTE)(i * 73 + 11);
    for (unsigned s = 0; s < 8; ++s) for (unsigned d = 0; d < 8; ++d)
        for (unsigned n = 0; n <= 144; ++n) {
            memset(out, 0x58, sizeof out);
            memset(want, 0x58, sizeof want);
            memcpy(want + d, src + s, n);
            vertex_copy8(out + d, src + s, n);
            assert(!memcmp(want, out, sizeof out));
        }
}

// Observed on Windows 2000 DX8.1b with a 39,936-byte SYSTEMMEM VB.
// The second DrawIndexedPrimitive advertises 28 vertices (3 + 25)
// and a separate wVStart of 109. The next nonindexed list shares it.
static void buffer_ranges(void)
{
    static Frame f;
    f.fill = 3;
    static BYTE storage[39936];
    DWORD length = sizeof storage, error;
    Vertices v = {storage, 28 * 32, 32, 0x112, vertex_extent8(length, 0, 32)};
    BYTE indexed[] = {26,0,1,0, 109,0, 3,0, 4,0, 8,0};
    BYTE direct[] = {18,0,1,0, 112,0};
    pushes = 0;
    assert(commands(&f, indexed, sizeof indexed, &v, &error) && !error && pushes == 1);
    assert(f.packet.start == 109 && f.packet.bytes == (109 + 28) * 32 &&
           f.packet.indices == address8(indexed + 6) && f.packet.index_stride == 6);
    assert(commands(&f, direct, sizeof direct, &v, &error) && !error && pushes == 2);
    assert(f.packet.start == 112 && f.packet.bytes == (112 + 28) * 32 && !f.packet.indices);
    v.extent = vertex_extent8(length, length - (115 * 32 + 31), v.stride);
    assert(v.extent == 115 * 32);
    assert(commands(&f, direct, sizeof direct, &v, &error) && f.packet.bytes == v.extent);
    direct[4] = 115;
    assert(!commands(&f, direct, sizeof direct, &v, &error) && pushes == 3);
    assert(!draw_bytes8(&v, UINT32_MAX) && draw_bytes8(&v, 0) == v.bytes);
    assert(!vertex_extent8(320, 321, 32) && !vertex_extent8(320, 319, 32));
    assert(!vertex_extent8(320, 0, 0) && !vertex_extent8(320, 0, DP2_STRIDE + 1));
    assert(vertex_extent8(UINT32_MAX, 4113, DP2_STRIDE) == DP2_VERTICES * DP2_STRIDE);
    v.extent = 0; // User-memory and immediate draws cannot expand the pin.
    assert(commands(&f, indexed, sizeof indexed, &v, &error) && f.packet.bytes == v.bytes);
    puts("RS3D VB offsets, counts, subranges and user memory OK");
}

static void long_commands(void)
{
    // The command byte length is a DWORD. Each record contains a WORD
    // primitive count, followed by indices (with or without edge flags).
    static Frame f;
    f.fill = 3;
    static BYTE bytes[DP2_COMMAND_BYTES + 4];
    BYTE *p = bytes + 1;
    Vertices v = {bytes, 24 * 9357, 24, 0x12, 0};
    DWORD error;
    for (unsigned edge = 0; edge < 2; ++edge) {
        unsigned step = edge ? 8 : 6;
        unsigned head = edge ? 4 : 6;
        for (unsigned i = 0; i < 2; ++i) {
            unsigned count = i ? 65535 : 17308, len = head + step * count;
            memset(p, 0, len + 4);
            p[0] = edge ? 3 : 26;
            p[2] = count & 255;
            p[3] = count >> 8;
            p[len] = 8; // next header starts above 64 KiB
            pushes = 0;
            assert(!commands(&f, p, len - 1, &v, &error) && !error && !pushes);
            assert(commands(&f, p, len + 4, &v, &error) && !error && pushes == 1);
            assert(f.packet.count == count && f.packet.index_stride == step &&
                   f.packet.indices == address8(p + head) && f.packet.op == RS8_MODEL);
            assert(!commands(&f, p, len + 3, &v, &error) && error == len);
        }
    }
    pushes = 0;
    assert(!commands(&f, p, DP2_COMMAND_BYTES + 1, &v, &error) && !pushes);
}

static RS8Image *image_at(Frame *f, DWORD key)
{
    unsigned slot = *image_link8(f, key);
    assert(slot);
    return &f->images[slot - 1];
}

static void change_format(Frame *f, DWORD key, DWORD format)
{
    RS8Image info = *image_at(f, key);
    info.format = format;
    *replace8(f, key) = info;
}

static void image_handles(void)
{
    static Frame f;
    RS8Image image = {64, 64, RS8_8888, 1, .offset = {FB_SIZE}, .pitch = {256}};
    RS8Image *slots[] = {&f.packet.image, &f.second.layer.image, &f.third.layer.image};
    DWORD h = UINT32_MAX;
    assert(!replace8(&f, 0) && !binding8(&f, 0, 0, 4, slots[0]));
    *replace8(&f, h) = image;
    for (unsigned j = 0; j < 3; ++j) {
        assert(binding8(&f, j, h, 4, slots[j]));
        assert(f.copied[j] == h && !memcmp(slots[j], &image, sizeof image));
    }
    DWORD old = image.offset[0];
    image.offset[0] += 65536;
    *replace8(&f, h) = image;
    forget8(&f, h, old);
    for (unsigned j = 0; j < 3; ++j) {
        assert(!f.copied[j] && binding8(&f, j, h, 4, slots[j]));
        assert(slots[j]->offset[0] == image.offset[0]);
    }
    forget8(&f, h, image.offset[0]);
    for (unsigned j = 0; j < 3; ++j)
        assert(!f.copied[j] && !binding8(&f, j, h, 4, slots[j]));

    RS8Image *recycled = replace8(&f, 1);
    static const RS8Image empty;
    assert(recycled && !memcmp(recycled, &empty, sizeof empty));
    assert(!binding8(&f, 0, 1, 4, slots[0]));
    for (unsigned k = 1; k <= RS8_HANDLES; ++k) {
        *replace8(&f, k) = image;
        image_at(&f, k)->offset[0] += k * 4;
    }
    assert(!replace8(&f, h));
    // Recycle a single slot while all others remain live. Exercise
    // collisions, out-of-order releases and malformed replacements.
    forget8(&f, 3, 0);
    for (unsigned k = 1; k <= 16384; ++k) {
        DWORD key = k + RS8_HANDLES;
        *replace8(&f, key) = image;
        assert(binding8(&f, 0, key, 4, slots[0]));
        replace8(&f, key)->levels = RS8_WIDE_LODS + 1;
        assert(!binding8(&f, 0, key, 4, slots[0]));
        forget8(&f, key, 0);
    }
    for (unsigned k = RS8_HANDLES; k; --k) {
        if (k == 3) continue;
        assert(image_at(&f, k)->offset[0] == image.offset[0] + k * 4);
        forget8(&f, k, 0);
    }
    for (unsigned k = 0; k < RS8_HANDLES; ++k) assert(!f.heads[k]);
    // Keys 1, 0x1000 and 0x01000000 have the same bucket.
    *replace8(&f, 1) = image;
    *replace8(&f, 0x1000) = image;
    *replace8(&f, 0x1000000) = image;
    forget8(&f, 0x1000, 0);
    forget8(&f, 1, 0);
    assert(binding8(&f, 0, 0x1000000, 4, slots[0]));
    puts("Direct3D 8: high, reused and colliding texture handles OK");
}

static void color_stages(void)
{
    static Frame f;
    RS8Image red = {1, 1, RS8_8888, 1, .offset = {FB_SIZE}, .pitch = {4}};
    *replace8(&f, 27) = red;
    RS8Stage *s = &f.packet.style.stage;
    *s = (RS8Stage){.color = 2, .color1 = 3, .alpha = 2, .alpha1 = 1};
    f.third.layer.stage = *s;
    f.second.layer.stage = (RS8Stage){.color = 4, .color1 = 2, .color2 = 1};
    assert(texture_ok(&f) && f.layers == 1 && f.packet.image.format == RS8_COLOR_ONLY);
    f.tex1 = 27;
    assert(texture_ok(&f) && f.layers == 3 && f.copied[1] == 27);
    f.tex = 27;
    assert(texture_ok(&f) && f.copied[0] == 27 && f.packet.image.levels);
    f.tex = 0;
    assert(texture_ok(&f) && !f.copied[0] && !f.packet.image.levels);
    s->color1 = 2 | 16;
    assert(texture_ok(&f) && !f.layers && !rs8_active(&f.packet.image));
    s->color1 = 3;
    s->alpha1 = 2;
    assert(!rs8_untextured(s));
    s->alpha = 1;
    s->color2 = 2;
    assert(rs8_untextured(s));
    s->color = 3;
    assert(!rs8_untextured(s));
    s->color2 = 1;
    assert(rs8_untextured(s));
    f.tex = 27;
    assert(texture_ok(&f) && !memcmp(&f.packet.image, &red, sizeof red));
    for (unsigned op = 12; op <= 21; ++op) {
        for (unsigned alpha = 0; alpha <= (op <= 17); ++alpha) {
            *s = (RS8Stage){.color = alpha ? 2 : op, .color1 = 16, .color2 = 3,
                             .alpha = alpha ? op : 2, .alpha1 = 1, .alpha2 = 4};
            BOOL implicit = op == 13 || op == 15;
            f.tex = 0;
            assert(rs8_untextured(s) == !implicit);
            assert(texture_ok(&f) && f.layers == (implicit ? 0u : 3u));
            f.tex = 27;
            assert(texture_ok(&f) && f.layers == 3 && !memcmp(&f.packet.image, &red, sizeof red));
        }
    }
    puts("Direct3D 8: colour stages, implicit texture alpha, termination and texture rebind OK");
}

static void sparse_lights(void)
{
    static Frame f;
    DWORD error;
    BYTE create[] = {35,0,3,0, 0,0,0,0, 0,1,0,0, 255,255,255,255};
    for (unsigned len = 1; len < sizeof create; ++len)
        assert(!commands(&f, create, len, NULL, &error));
    assert(commands(&f, create, sizeof create, NULL, &error));
    assert(!f.tl.count && !f.defined_lights);
    assert(light8(&f, UINT32_MAX, 0, NULL));
    assert(f.tl.count == 1 && f.tl.lights[0].kind == 3);
    assert(f.tl.lights[0].direction[2] == 0x3f800000);
    assert(f.tl.lights[0].diffuse[2] == 0x3f800000 && !f.tl.lights[0].diffuse[3]);
    assert(light8(&f, UINT32_MAX, 0, NULL) && f.tl.count == 1);
    RS8Light lamp = {.kind = 1, .diffuse = {0, 0, 0x3f800000}};
    assert(light8(&f, UINT32_MAX, 2, (const BYTE *)&lamp));
    assert(f.tl.lights[0].kind == 1 && !f.tl.lights[0].diffuse[0]);
    assert(light8(&f, UINT32_MAX, 1, NULL) && !f.tl.count);
    for (unsigned i = 0; i < RS8_LIGHT_HANDLES - 1; ++i) {
        lamp.diffuse[1] = i;
        assert(light8(&f, i << 8, 2, (const BYTE *)&lamp));
    }
    // Reserve and disable undefined lights without allocating a definition.
    assert(commands(&f, create, sizeof create, NULL, &error));
    assert(light8(&f, 77, 1, NULL) && !light8(&f, 77, 2, (const BYTE *)&lamp));
    assert(light8(&f, 256, 0, NULL) && f.tl.lights[0].diffuse[1] == 1);
    assert(light8(&f, UINT32_MAX, 0, NULL) && !f.tl.lights[1].diffuse[1]);
    lamp.diffuse[1] = 7;
    assert(light8(&f, UINT32_MAX, 2, (const BYTE *)&lamp));
    assert(f.tl.lights[0].diffuse[1] == 1 && f.tl.lights[1].diffuse[1] == 7);
    assert(!light8(&f, 256, 3, NULL));
    puts("Direct3D 8: sparse light creation, definition and activation OK");
}

#ifdef RS_XPDM_DDI8
#include "test-streams8.inc"
#ifdef RS_XPDM_VS
#include "test-declaration8.inc"
#ifdef RS_XPDM_PS
#include "test-pixelstate8.inc"
#endif
#endif
#endif

#ifdef RS_XPDM_GPU
#include "test-target8.inc"
#include "test-blocks8.inc"
#include "test-program9.inc"
#include "test-volumes9.inc"
#include "test-autogen9.inc"
#include "test-palette9.inc"

// D3DTOP_DISABLE terminates the fixed cascade, even if stage zero
// still names a texture. Programmable samplers ignore COLOROP.
static void test_disabled_stage9(void)
{
    static Frame f;
    PixelFunction8 pixel = { .samples = 1 };
    const DWORD disable[] = {0x10019, 1<<16, 1};
    const DWORD enable[] = {0x10019, 1<<16, 4};
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        vertex_init8(&f);
        f.packet.style.stage = (RS8Stage){.color=4, .color1=2, .color2=1, .alpha=2, .alpha1=2};
        f.tex = 31;
        *replace8(&f, 31) = (RS8Image){1,1,RS8_8888,1,.offset={FB_SIZE},.pitch={4}};
        assert(texture_ok(&f) && f.layers == 1 && f.copied[0] == 31);
        assert(block_send8(&f, disable, sizeof disable, a));
        assert(texture_ok(&f) && !f.layers && !f.copied[0] && !rs8_active(&f.packet.image));
        assert(f.tex == 31);
        f.active_ps = &pixel;
        assert(texture_ok(&f) && f.extended && f.pixel.maps[0]);
        f.active_ps = NULL;
        assert(block_send8(&f, enable, sizeof enable, a));
        assert(texture_ok(&f) && f.layers == 1 && f.copied[0] == 31 && f.packet.image.levels == 1);
        assert(block_send8(&f, disable, sizeof disable, a));
        f.tex = 32;
        f.transform = 3;
        f.second.layer.stage.color = 4;
        f.tex1 = 33;
        assert(texture_ok(&f) && !f.layers && !rs8_active(&f.packet.image));
        f.transform = 0;
        f.active_ps = &pixel;
        assert(!texture_ok(&f));
        f.active_ps = NULL;
        assert(block_send8(&f, enable, sizeof enable, a) && !texture_ok(&f));
    }
}

static void test_texture_inputs(void)
{
    static Frame f;
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        vertex_init8(&f);
        RS8Stage *s = &f.packet.style.stage;
        *s = (RS8Stage){.color=2,.color1=0,.color2=1,.alpha=2,.alpha1=1,.alpha2=0};
        // Old hosts never advertised support and must keep the wire
        // fields bare, even when the runtime sends default states.
        DWORD args[] = {0x40019, 26<<16,1, 27<<16,1, 28<<16,1, 32<<16,0xffffffff};
        assert(block_send8(&f, args, sizeof args, a) && !f.has_operands);
        assert(texture_ok(&f) && !s->color1 && s->alpha1 == 1);
        f.texture_inputs = TRUE;
        for (unsigned i = 0; i < RS_XPDM_FIXED_COUNT; ++i) {
            assert(f.operand[i].color0 == 1 && f.operand[i].alpha0 == 1 &&
                   f.operand[i].result == 1 && f.operand[i].argb == 0xffffffff);
        }
        const DWORD record[] = {0x10027,0,4,0, 0x70019,
            1<<16,26, 4<<16,25, 26<<16,0x35, 27<<16,0x16, 28<<16,5, 32<<16,0x48123456,
            (32<<16)|5,0x7bc1da6f, 0x10027,1,4,0};
        const DWORD execute[] = {0x10027,3,4,0}, capture[] = {0x10027,4,4,0};
        const DWORD discard[] = {0x10027,2,4,0};
        assert(block_send8(&f, record, sizeof record, a));
        assert(f.has_operands && texture_ok(&f) && s->color == 2 && !s->color1 && s->color2 == 1);
        assert(block_send8(&f, execute, sizeof execute, a));
        assert(texture_ok(&f) && f.layers == 1 && rs8_operands_valid(s));
        assert(s->color1 == 0x7500 && s->alpha1 == 0x1601 && s->color2 == 0x34560001);
        assert(s->alpha2 == 0x48120000 && f.operand[5].argb == 0x7bc1da6f);
        DWORD change[] = {0x70019, 1<<16,25, 4<<16,26, 26<<16,6, 27<<16,5,
                          28<<16,1, 32<<16,0x334d1357, (32<<16)|5,0xff};
        assert(block_send8(&f, change, sizeof change, a));
        assert(texture_ok(&f) && s->color1 == 0x600 && s->alpha1 == 0x501);
        assert(block_send8(&f, capture, sizeof capture, a));
        assert(block_send8(&f, args, sizeof args, a));
        assert(texture_ok(&f) && s->color1 == 0x100 && s->color2 == 1 && !s->alpha2);
        assert(block_send8(&f, execute, sizeof execute, a));
        assert(texture_ok(&f) && s->color1 == 0x600 && s->alpha1 == 0x501);
        assert(s->color2 == 0x13570001 && s->alpha2 == 0x334d0000 && f.operand[5].argb == 0xff);
        assert(block_send8(&f, discard, sizeof discard, a));
        *replace8(&f, 31) = (RS8Image){1,1,RS8_8888,1,.offset={FB_SIZE},.pitch={4}};
        for (unsigned j = 0; j < 2; ++j) {
            DWORD only[] = {0x20019, 26<<16,j ? 1 : 0x32, 27<<16,j ? 18 : 1};
            assert(block_send8(&f, only, sizeof only, a));
            f.tex = 0;
            assert(texture_ok(&f) && !f.layers && !rs8_untextured(s));
            f.tex = 31;
            assert(texture_ok(&f) && f.layers == 1 && f.copied[0] == 31);
        }
        DWORD clear[] = {0x20019, 1<<16,2, 4<<16,2};
        f.tex = 0;
        assert(block_send8(&f, clear, sizeof clear, a) && texture_ok(&f));
        assert(f.layers == 1 && !s->color1 && s->alpha1 == 1 && s->color2 == 1 && !s->alpha2);
        const DWORD bad[][3] = {{0x10019,2<<16,0x4001}, {0x10019,5<<16,0x101},
                                {0x10019,26<<16,7}, {0x10019,27<<16,64},
                                {0x10019,28<<16,2}, {0x10019,28<<16,0x15}};
        for (unsigned j = 0; j < sizeof bad / sizeof bad[0]; ++j)
            assert(!block_send8(&f, bad[j], sizeof bad[j], a));
    }
    puts("RS-GPU: ARG0, TEMP and stage constants across state blocks and texture rebind OK");
}

// The Direct3D 9 runtime submits planes 0..5 before its first clear
// with software vertex processing, even though the clip mask is zero.
static void test_disabled_planes(void)
{
    static Frame f;
    for (unsigned a = 0; a < 4; ++a) {
        DWORD planes[1+6*5+3] = {0x6002c};
        for (unsigned i = 0; i < 6; ++i) {
            planes[1 + i*5] = i;
            planes[2 + i*5] = 0x3f800000;
        }
        unsigned end = 1 + 6*5;
        planes[end] = 0x10008; // D3DRENDERSTATE_ZFUNC follows the last plane
        planes[end+1] = 23;
        planes[end+2] = 4;
        memset(&f, 0, sizeof f);
        for (unsigned n = 0; n < end * 4; ++n) assert(!block_send8(&f, planes, n, a));
        assert(block_send8(&f, planes, sizeof planes, a));
        assert(!f.clip_mask && f.packet.style.compare_z == 4);
        planes[end-5] = 32;
        assert(!block_send8(&f, planes, sizeof planes, a));
        planes[0] = 44;
        assert(!block_send8(&f, planes, 4, a));
        planes[0] = 0xffff002c;
        assert(!block_send8(&f, planes, sizeof planes, a));
        planes[0] = 0x1002c;
        planes[1] = 31;
        assert(block_send8(&f, planes, 24, a));
        f.clip_mask = 1;
        assert(!block_send8(&f, planes, 24, a));
        assert(f.clip_mask == 1);

        memset(&f, 0, sizeof f);
        vertex_init8(&f);
        assert(f.clipping && !f.clip_mask);
        f.user_clip = TRUE;
        planes[1] = 6;
        assert(!block_send8(&f, planes, 24, a));
        planes[1] = 0;
        planes[end-5] = 5;
        planes[0] = 0x6002c;
        assert(block_send8(&f, planes, sizeof planes, a));
        for (unsigned j = 0; j < 6; ++j) assert(f.planes.equation[j][0] == 0x3f800000);
        const DWORD record[] = {0x10027,0,4,0, 0x1002c,5,0,1,2,3,
                                0x20008,152,33,136,0, 0x10027,1,4,0};
        const DWORD execute[] = {0x10027,3,4,0}, capture[] = {0x10027,4,4,0};
        const DWORD discard[] = {0x10027,2,4,0};
        assert(block_send8(&f, record, sizeof record, a));
        assert(f.clipping && !f.clip_mask && f.planes.equation[5][0] == 0x3f800000);
        assert(block_send8(&f, execute, sizeof execute, a));
        assert(!f.clipping && f.clip_mask == 33 && f.planes.equation[4][0] == 0x3f800000);
        for (unsigned j = 0; j < 4; ++j) assert(f.planes.equation[5][j] == j);
        f.clipping = TRUE;
        f.clip_mask = 63;
        f.planes.equation[5][3] = 1234;
        assert(block_send8(&f, capture, sizeof capture, a));
        f.clipping = FALSE;
        f.clip_mask = 0;
        f.planes.equation[5][3] = 0;
        assert(block_send8(&f, execute, sizeof execute, a));
        assert(f.clipping && f.clip_mask == 63 && f.planes.equation[5][3] == 1234);
        assert(block_send8(&f, discard, sizeof discard, a));
    }
}
#endif

int main(void)
{
#ifdef RS_XPDM_GPU
    test_targets8();
    test_display_page7();
    test_reload8();
    test_multisample8();
    test_mip_runtime();
    test_blocks8();
    test_disabled_planes();
    test_texture_inputs();
    test_disabled_stage9();
    test_events9();
    test_decl_table9();
    test_layout9();
    test_ps9();
    test_functions9();
    test_functions20();
    test_streams9();
    test_tween_layout();
    test_targets9();
    test_upload9();
    test_volumes9();
    test_generate9();
    test_palettes9();
    test_blits9();
#ifdef RS_XPDM_GLIDE_8888
    test_aux9();
    test_lfb9();
#endif
#ifdef RS_XPDM_TALL_TARGETS
    test_tall_targets9();
#endif
#endif
#ifdef RS_XPDM_DDI8
    stream_draws();
#ifdef RS_XPDM_VS
    program_draws();
#ifdef RS_XPDM_PS
    pixel_commands();
#endif
#endif
#endif
    color_stages();
    sparse_lights();
    copies();
    image_handles();
    buffer_ranges();
    long_commands();
    (void)rs3dInterface;
    (void)xpdmInterface;
    static Frame f;
    f.fill = 3;
    DWORD error;
    _Alignas(4) BYTE data[192] = {0};
    Vertices v = {data, 112, 28, 0x144, 0};
    RS8Packet *q = &f.packet;
    // Test every alignment, including an unaligned command after a
    // variable-size indexed list and a submission with no separate VB.
    for (unsigned a = 0; a < 4; ++a) {
        BYTE *p = data + a;
        memset(p, 0, 128);
        p[0] = 23;
        p[2] = 2;
        p[4] = 7;
        unsigned header = 8 + ((4 - a) & 3);
        Vertices ref = {NULL, 0, v.stride, v.type, 0};
        for (unsigned n = 0; n < header + 112; n++)
            assert(!commands(&f, p, n, &ref, &error));
        assert(!pushes && commands(&f, p, header + 112, &ref, &error) && pushes == 1);
        assert(q->primitive == RS8_FAN && q->bytes == 112 && !q->indices && q->count == 2);
        assert(q->vertices == address8(p + header) && !(q->vertices & 3));
#ifdef RS_XPDM_GPU
        pushes = 0;
        f.fill = 2;
        assert(!commands(&f, p, header + 112, &ref, &error) && !pushes);
        f.polygon_fill = TRUE;
        assert(commands(&f, p, header + 112, &ref, &error) && pushes == 1);
        assert(q->primitive == RS8_WIRE_FAN && q->index_stride == 7 && !q->indices);
        for (unsigned kind = RS8_SINGLE; kind <= RS8_FAN; ++kind) {
            p[0] = kind == RS8_SINGLE ? 18 : kind == RS8_STRIP ? 19 : 21;
            p[2] = 1;
            p[4] = 0;
            for (f.fill = 1; f.fill <= 4; ++f.fill) {
                pushes = 0;
                if (f.fill == 4) {
                    assert(!commands(&f, p, 6, &v, &error) && !pushes);
                } else {
                    assert(commands(&f, p, 6, &v, &error) && pushes == 1);
                    unsigned fill = f.fill == 1 ? RS8_FILL_POINT : f.fill == 2 ? RS8_FILL_WIRE : 0;
                    assert(q->primitive == (kind | fill) && !q->index_stride && !q->indices);
                }
            }
        }
        f.fill = 3;
        f.polygon_fill = FALSE;
#endif
        pushes = 0;
    }
#ifdef RS_XPDM_GPU
    // Older DX surfaces can still issue the original DP2 formats.
    const BYTE op[] = {2, 15, 16, 17, 24, 27};
    f.lines = TRUE;
    for (unsigned i = 0; i < sizeof op; ++i) for (unsigned a = 0; a < 4; ++a) {
        BYTE *p = data + a;
        memset(p, 0, 128);
        p[0] = op[i];
        p[2] = 2;
        unsigned bytes = op[i] == 2 || op[i] == 17 ? 12 : op[i] == 27 ? 14 :
                         op[i] == 24 ? 116 + ((4-a) & 3) : 6;
        unsigned step = op[i] == 2 || op[i] == 27 ? 4 : op[i] == 17 ? 2 : 0;
        unsigned kind = op[i] == 16 || op[i] == 17 ? RS8_LINE_STRIP : RS8_LINES;
        f.last_pixel = a & 1;
        for (unsigned k = 0; k < bytes; ++k) assert(!commands(&f, p, k, &v, &error));
        assert(!pushes && commands(&f, p, bytes, &v, &error) && pushes == 1);
        assert(q->primitive == kind + 2*(a&1) && q->index_stride == step);
        assert(q->indices == (step ? address8(p + (op[i] == 2 ? 4 : 6)) : 0));
        assert(q->vertices == address8(op[i] == 24 ? p + bytes - 112 : v.v));
        pushes = 0;
    }
    // A driver on an older host must never set the new wire bit.
    BYTE segment[] = {15,0,1,0,0,0};
    assert(state8(&f,176,1) && !f.line_aa);
    f.smooth_lines = TRUE;
    f.last_pixel = 0;
    assert(state8(&f,176,1) && f.line_aa);
    RS8Style saved_line = q->style;
    q->style.blend = 0;
    assert(commands(&f,segment,sizeof segment,&v,&error) && q->primitive == RS8_LINES);
    q->style.blend = 1;
    assert(commands(&f,segment,sizeof segment,&v,&error) && q->primitive == (RS8_LINES | RS8_LINE_AA));
    for (unsigned n = 2; n <= 4; n += 2) {
        f.sampling.type = n;
        assert(commands(&f,segment,sizeof segment,&v,&error) && q->primitive == RS8_LINES);
        assert(q->op & (n == 2 ? RS8_AA2 : RS8_AA4));
    }
    f.sampling.type = 0;
    assert(state8(&f,176,0) && !f.line_aa);
    assert(commands(&f,segment,sizeof segment,&v,&error) && q->primitive == RS8_LINES);
    assert(pushes == 5);
    pushes = 0;
    q->style = saved_line;
    f.smooth_lines = FALSE;
    f.indexed = f.lines = f.last_pixel = 0;
#endif
    BYTE ix[] = {26, 0, 2, 0, 4, 0, 0, 0, 1, 0, 2, 0, 2, 0, 1, 0, 3, 0};
    assert(commands(&f, ix, sizeof ix, &v, &error));
    assert(q->start == 4 && q->index_stride == 6 && q->indices == address8(ix + 6) && q->count == 2);
    assert(q->vertices == address8(v.v) && f.indexed == 2);
    for (unsigned n = 0; n < sizeof ix; ++n) assert(!commands(&f, ix, n, &v, &error));
    BYTE state[] = {8, 0, 2, 0, 27, 0, 0, 0, 1, 0, 0, 0, 22, 0, 0, 0, 3, 0, 0, 0,
                    25, 0, 2, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 24, 0, 2, 0, 0, 0};
    assert(commands(&f, state, sizeof state, &v, &error));
    assert(f.tex == 7 && q->style.blend && q->style.cull == 3 && f.transform == 2);
    assert(!commands(&f, ix, sizeof ix, &v, &error) && log_id == 187);
    *replace8(&f, 7) = (RS8Image){64, 64, RS8_8888, 1, .offset = {FB_SIZE}, .pitch = {256}};
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->image.offset[0] == FB_SIZE);
    f.transform = 0x103;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.tex = RS8_HANDLES;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.tex = 0;
    assert(commands(&f, ix, sizeof ix, &v, &error) && !q->image.levels);
    BYTE clear[36] = {42, 0, 1, 0, 3, 0, 0, 0, 0, 10, 20, 30, 0, 0, 128, 63};
    clear[28] = 64;
    clear[32] = 32;
    assert(commands(&f, clear, sizeof clear, &v, &error) && q->op == RS8_CLEAR);
    assert(q->clear == 3 && q->right == 64 && q->bottom == 32 && q->clear_z == 0x3f800000u);
    BYTE unknown[] = {28, 0, 0, 0, 0xff, 0, 1, 0};
    assert(!commands(&f, unknown, sizeof unknown, &v, &error) && error == 4);
    q->width = 640;
    q->height = 480;
    vertex_init8(&f);
    assert(f.tl.height == 480 && f.tl.world[15] == 0x3f800000);
    BYTE viewport[] = {28,0,1,0, 10,0,0,0, 17,0,0,0, 128,2,0,0, 224,1,0,0,
                       32,0,1,0, 0,0,128,62, 0,0,64,63};
    assert(commands(&f, viewport, sizeof viewport, &v, &error));
    assert(f.tl.x == 10 && f.tl.y == 17 && f.tl.near_z == 0x3e800000 && f.tl.far_z == 0x3f400000);
    // A full-size viewport with a nonzero origin extends beyond the
    // target. Restore the origin before the subsequent rendering tests.
    viewport[4] = viewport[8] = 0;
    assert(commands(&f, viewport, sizeof viewport, &v, &error) && !f.tl.x && !f.tl.y);
    BYTE lamp[4 + 8 + 104 + 8] = {34,0,2,0, 15,0,0,0, 2,0,0,0, 3};
    lamp[116] = 15;
    for (unsigned n = 1; n < sizeof lamp; ++n) assert(!commands(&f, lamp, n, &v, &error));
    assert(commands(&f, lamp, sizeof lamp, &v, &error) && f.tl.count == 1 && f.tl.lights[0].kind == 3);
    lamp[12] = 1;
    assert(commands(&f, lamp, sizeof lamp, &v, &error) && f.tl.count == 1 && f.tl.lights[0].kind == 1);
    for (unsigned i = 0; i < 7; ++i) assert(light8(&f, i, 0, NULL));
    assert(!light8(&f, 9, 0, NULL) && light8(&f, 256, 1, NULL) && f.tl.count == 8);
    assert(light8(&f, 15, 1, NULL) && f.tl.count == 7 && f.enabled[0] == 6);
    BYTE matrix[72] = {36,0,1,0, 0,1,0,0, 0,0,0,64};
    assert(commands(&f, matrix, sizeof matrix, &v, &error) && f.tl.world[0] == 0x40000000);
    matrix[7] = 128;
    assert(commands(&f, matrix, sizeof matrix, &v, &error) && f.tl.world[0] == 0x3f800000);
#ifdef RS_XPDM_GPU
    for (unsigned i = 0; i < 3; ++i) {
        // DX8 and earlier transform identifiers name the same array.
        matrix[4] = i + 1;
        matrix[5] = 1;
        matrix[7] = 0;
        assert(commands(&f, matrix, sizeof matrix, &v, &error));
        assert(f.extra_world[i][0] == 0x40000000);
        matrix[4] = 4+i;
        matrix[5] = 0;
        matrix[7] = 128;
        assert(commands(&f, matrix, sizeof matrix, &v, &error));
        assert(f.extra_world[i][0] == 0x3f800000);
        VertexFunction8 fixed = {0};
        unsigned *a = fixed.code.input;
        a[0] = 3;
        a[1] = 12*256 + 1 + i;
        a[3] = (16+4*i)*256 + 3;
        a[7] = (28+4*i)*256 + 2;
        assert(vs_fixed8(&fixed) && fixed.fvf == 0x116 + 2*i);
        a[2] = 4;
        assert(!vs_fixed8(&fixed));
        a[2] = 0;
        a[1]++;
        assert(!vs_fixed8(&fixed));
        v.type = fixed.fvf;
        v.stride = 36+4*i;
        v.bytes = 4*v.stride;
        vertex_state8(&f, 151, i+1);
        assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_MODEL);
        assert(q->weights == i+1 && q->extra_world == address8(f.extra_world));
        vertex_state8(&f, 167, 1);
        assert(!commands(&f, ix, sizeof ix, &v, &error));
        vertex_state8(&f, 167, 0);
        vertex_state8(&f, 151, i+2);
        assert(!commands(&f, ix, sizeof ix, &v, &error));
        vertex_state8(&f, 151, 0);
        assert(commands(&f, ix, sizeof ix, &v, &error) && !q->weights);
    }
    // Matrix indices are distinct from mesh indices. The same DP2
    // stream must be rejected by an older host before submission.
    v.type = 0x1046;
    v.stride = 20;
    v.bytes = 4*v.stride;
    vertex_state8(&f, 167, 1);
    vertex_state8(&f, 151, 256);
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.matrix_palette = TRUE;
    matrix[4] = 255;
    matrix[5] = 1;
    matrix[7] = 0;
    assert(commands(&f, matrix, sizeof matrix, &v, &error) && f.extra_world[254][0] == 0x40000000);
    matrix[4] = 0;
    matrix[5] = 2;
    assert(!commands(&f, matrix, sizeof matrix, &v, &error));
    for (unsigned n = 0; n <= 3; ++n) for (unsigned packed = 5; packed <= 6; ++packed) {
        VertexFunction8 fixed = {0};
        unsigned *a = fixed.code.input;
        a[0] = 3;
        if (n) a[1] = 12*256 + n;
        a[2] = (12+4*n)*256 + packed;
        a[5] = (16+4*n)*256 + 5;
        assert(vs_fixed8(&fixed));
        assert(fixed.fvf == (packed == 6 ? 0x1046u : 0x8046u) + 2*n);
        a[2] += 256;
        assert(!vs_fixed8(&fixed));
        v.type = fixed.fvf;
        v.stride = 20+4*n;
        v.bytes = 4*v.stride;
        vertex_state8(&f, 167, 1);
        vertex_state8(&f, 151, n ? n : 256);
        assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_MODEL);
        assert(q->weights == RS8_INDEXED_WEIGHTS+n && q->extra_world == address8(f.extra_world));
        if (packed == 6) {
            v.type &= ~RS8_BETA_BYTES;
            f.stream.fvf = v.type;
            assert(commands(&f, ix, sizeof ix, &v, &error) && q->fvf == fixed.fvf);
            assert(q->weights == RS8_INDEXED_WEIGHTS+n && f.stream.fvf == v.type);
            f.declaration = 1;
            assert(!commands(&f, ix, sizeof ix, &v, &error));
            f.declaration = 0;
            f.stream.fvf = 0;
            v.type = fixed.fvf;
        }
        for (unsigned value = 0; value <= 4; ++value) if (value != n) {
            vertex_state8(&f, 151, value ? value : 256);
            assert(!commands(&f, ix, sizeof ix, &v, &error));
        }
        vertex_state8(&f, 167, 0);
        vertex_state8(&f, 151, n);
        assert(commands(&f, ix, sizeof ix, &v, &error) && q->weights == n);
    }
    vertex_state8(&f, 151, 0);
    f.matrix_palette = FALSE;
    puts("RS-GPU: DP2 world matrices through 255, packed indices, declarations and toggles OK");
#endif
    v.type = 0x112;
    v.stride = 32;
    v.bytes = 128;
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_MODEL);
    assert(f.second.layer.stage.color == 1 && f.second.layer.stage.coord == 1);
    assert(f.second.texture[0] == 0x3f800000);
    matrix[4] = 17;
    matrix[5] = matrix[7] = 0;
    assert(commands(&f, matrix, sizeof matrix, &v, &error));
    assert(f.second.texture[0] == 0x40000000 && f.tl.texture[0] == 0x3f800000);
    BYTE bind[] = {25,0,4,0, 0,0,0,0,7,0,0,0, 0,0,1,0,4,0,0,0, 1,0,1,0,4,0,0,0, 1,0,0,0,8,0,0,0};
    assert(commands(&f, bind, sizeof bind, &v, &error) && f.tex1 == 8);
    f.transform = 0;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    *replace8(&f, 8) = (RS8Image){64, 64, RS8_565, 1, .offset = {FB_SIZE + 16384}, .pitch = {128}};
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_DUAL_MODEL);
    assert(q->image.format == RS8_8888 && f.second.layer.image.format == RS8_565);
    assert(!memcmp(&q->image, image_at(&f, 7), sizeof(RS8Image)));
    assert(!memcmp(&f.second.layer.image, image_at(&f, 8), sizeof(RS8Image)));
    assert(f.third.layer.stage.color == 1 && f.third.layer.stage.coord == 2);
    assert(f.third.texture[0] == 0x3f800000);
    matrix[4] = 18;
    assert(commands(&f, matrix, sizeof matrix, &v, &error));
    assert(f.third.texture[0] == 0x40000000);
    BYTE stacked[] = {25,0,6,0, 2,0,0,0,9,0,0,0, 2,0,1,0,7,0,0,0, 1,0,1,0,23,0,0,0,
                      1,0,8,0,0,0,0,63, 1,0,22,0,0,0,128,63, 1,0,23,0,0,0,128,190};
    assert(commands(&f, stacked, sizeof stacked, &v, &error) && f.tex2 == 9);
    assert(f.middle_bump[1] == 0x3f000000 && f.middle_bump[4] == 0x3f800000 &&
           f.middle_bump[5] == 0xbe800000 && !f.bump[1]);
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    *replace8(&f, 9) = *image_at(&f, 8);
    // The middle texture must provide both displacement and luminance.
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    change_format(&f, 8, RS8_L6V5U5);
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_TRIPLE_MODEL);
    assert(!memcmp(&f.third.layer.image, image_at(&f, 9), sizeof(RS8Image)));
    v.type = 0x2c4;
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_TRIPLE);
    f.third.layer.stage.color = RS8_BUMP;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.third.layer.stage.color = 1;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.second.layer.stage.color = 4;
    change_format(&f, 8, RS8_565);
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_DUAL);
    f.third.layer.stage.color = 7;
    f.tex2 = RS8_HANDLES;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.tex2 = 0;
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_DUAL);
    BYTE env[] = {25,0,4,0, 0,0,1,0,22,0,0,0, 0,0,9,0,0,0,0,63, 0,0,22,0,0,0,128,63,
                  0,0,23,0,0,0,128,190};
    assert(commands(&f, env, sizeof env, &v, &error));
    assert(f.bump[2] == 0x3f000000 && f.bump[4] == 0x3f800000 && f.bump[5] == 0xbe800000);
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    change_format(&f, 7, RS8_V8U8);
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_ENV);
    q->style.stage.color = RS8_BUMP_LUMINANCE;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    change_format(&f, 7, RS8_L6V5U5);
    v.type = 0x212;
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_ENV_MODEL);
    f.tex1 = 0;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    q->style.stage.color = 4;
    change_format(&f, 7, RS8_8888);
    v.type = 0x2c4;
    f.tex1 = RS8_HANDLES;
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    f.second.layer.stage.color = 1;
    assert(commands(&f, ix, sizeof ix, &v, &error) && q->op == RS8_DRAW);
    v.type = 0x112;
    vertex_state8(&f, 151, 1);
    assert(!commands(&f, ix, sizeof ix, &v, &error));
    puts("Direct3D 8 DP2, immediate fans, indexed lists, vertex states and lights OK");
}
