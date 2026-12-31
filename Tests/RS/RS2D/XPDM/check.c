/* Exercise the same DP2 parser and off-screen transfer as the guest test.
 * No Windows, SDK, private disk or 3dfx files needed.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "voodoo2/raster.h"

typedef uint32_t DWORD, ULONG;
typedef uint8_t UCHAR, BYTE;
typedef struct {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
} GUID;
typedef int BOOL;
enum { TRUE = 1, FALSE = 0, XRES = 1024, YRES = 768, STRIDE = 4096, FB_SIZE = STRIDE * YRES };
#include "channel.h"
#include "dp2.h"
#include "voodoo2/transfer.h"
#include "voodoo2/draw8.h"
#include "voodoo2/generate9.h"
#include "nd2_rect.h"

static void put(BYTE *p, DWORD x)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = x >> (i * 8);
}

static void sample(BYTE *p, int x, int y, DWORD color)
{
    float xy[2] = {(float)x, (float)y};
    DWORD bits[2];
    memcpy(bits, xy, sizeof bits);
    put(p, bits[0]);
    put(p + 4, bits[1]);
    put(p + 16, color);
}

static void initialize(Frame *f)
{
    memset(f, 0, sizeof *f);
    f->target.draw.width = 640;
    f->target.draw.height = 480;
    f->cull = 1;
    f->fill = 3;
    f->shade = 2;
}

static void parser(void)
{
    assert(!allow(5, UINT32_MAX, UINT32_MAX) && allow(UINT32_MAX, 0, UINT32_MAX));
    assert(process_range(0x10000, 1, 16));
    assert(!process_range(0x10000, 0, 0) && !process_range(0xffff, 1, 16));
    assert(process_range(0x7ffe0000, 0x8000, 0x8000));
    assert(!process_range(0x7ffe0000, 0x8000, 0x8001));
    assert(!process_range(0xfffffff0, 32, 16) && !process_range(0x10000, UINT32_MAX, 1));
    assert(grid(0x3d7fffff, 640) == 0 && grid(0x3d800000, 640) == 1);
    assert(grid(0x44200000, 640) == 10240 && grid(0x44200001, 640) == -1);
    assert(grid(0x44800000, 1024) == 16384 && grid(0x44800001, 1024) == -1);
    assert(grid(0x7f800000, 640) == -1 && grid(0x7fc00000, 640) == -1 && grid(0xbf800000, 640) == -1);

    Frame f;
    DWORD err = 0;
    BYTE data[1 + 4 * 32] = {0};
    Vertices v = {data + 1, 80, 20, 0x44};
    for (unsigned stride = 20; stride <= 32; stride += (stride == 20 ? 4 : 8)) {
        v.stride = stride;
        v.bytes = 4 * stride;
        v.type = stride == 20 ? 0x44 : stride == 24 ? 0xc4 : 0x1c4;
        for (unsigned i = 0; i < 4; i++)
            sample(data + 1 + i * stride, (i & 1) * 640, (i >> 1) * 480, 0xff123400u + i);
        BYTE tri[] = {18, 0, 1, 0,  0, 0, 8, 0, 1, 0, 9, 0, 0, 0, 1,
                      0,  0, 0, 26, 0, 1, 0, 1, 0, 0, 0, 1, 0, 2, 0};
        initialize(&f);
        assert(!commands(&f, tri, sizeof tri, &v, &err) && err == 0); // no clear
        BYTE clear[36] = {42, 0, 1, 0, 1};
        put(clear + 8, 0xff102030);
        put(clear + 28, 640);
        put(clear + 32, 480);
        assert(commands(&f, clear, sizeof clear, &v, &err));
        assert(f.cleared && f.dirty && f.target.draw.scene.background == 0xff102030);
        assert(commands(&f, tri, sizeof tri, &v, &err));
        RS3DScene *s = &f.target.draw.scene;
        assert(s->triangles == 2 && s->v[2].color == 0xff123402);
        assert(s->v[3].color == 0xff123401 && s->v[5].color == s->v[3].color);
        assert(s->v[3].z < s->v[0].z);
        assert(commands(&f, clear, sizeof clear, &v, &err) && !s->triangles);
        for (unsigned n = 1; n < sizeof tri; n++) {
            BYTE *exact = malloc(n);
            assert(exact);
            memcpy(exact, tri, n);
            BOOL ok = commands(&f, exact, n, &v, &err);
            assert(ok == (n == 6 || n == 18));
            if (!ok) assert(err == (n < 6 ? 0 : n < 18 ? 6 : 18));
            free(exact);
        }
        for (unsigned n = 1; n < sizeof clear; n++) assert(!commands(&f, clear, n, &v, &err));
        clear[4] = 3;
        assert(!commands(&f, clear, sizeof clear, &v, &err));
        tri[28] = 3;
        assert(!commands(&f, tri, sizeof tri, &v, &err) && err == 18);
        tri[28] = 2;
        --v.bytes;
        assert(!commands(&f, tri, sizeof tri, &v, &err) && err == 18);
    }
    initialize(&f);
    f.cleared = TRUE;
    v.bytes = 128;
    BYTE strip[] = {19, 0, 2, 0, 0, 0};
    f.shade = 1;
    for (unsigned fan = 0; fan < 2; ++fan) {
        strip[0] = fan ? 21 : 19;
        assert(commands(&f, strip, sizeof strip, &v, &err) && f.target.draw.scene.triangles == 2);
        for (unsigned i = 0; i < 6; ++i)
            assert(f.target.draw.scene.v[i].color == 0xff123400u + fan + i/3);
        f.target.draw.scene.triangles = 0;
    }
    strip[0] = 19;
    f.shade = 2;
    f.cull = 3;
    assert(commands(&f, strip, sizeof strip, &v, &err) && f.target.draw.scene.triangles == 2);
    f.cull = 2;
    assert(commands(&f, strip, sizeof strip, &v, &err) && f.target.draw.scene.triangles == 2);
    strip[0] = 21;
    assert(commands(&f, strip, sizeof strip, &v, &err) && f.target.draw.scene.triangles == 3);
    strip[2] = 255;
    strip[3] = 255;
    assert(!commands(&f, strip, sizeof strip, &v, &err));
    strip[0] = 0xff;
    assert(!commands(&f, strip, sizeof strip, &v, &err));
    BYTE binding[12] = {41, 0, 1, 0, 7};
    assert(!commands(&f, binding, sizeof binding, NULL, &err));
    f.handle = 7;
    for (unsigned size = 0; size < sizeof binding; ++size) assert(!commands(&f, binding, size, NULL, &err));
    assert(commands(&f, binding, sizeof binding, NULL, &err));
    binding[8] = 4;
    assert(!commands(&f, binding, sizeof binding, NULL, &err));
    f.zHandle = 4;
    assert(!commands(&f, binding, sizeof binding, NULL, &err));
    f.target.depth = FB_SIZE;
    assert(commands(&f, binding, sizeof binding, NULL, &err));
    binding[4] = 8;
    assert(!commands(&f, binding, sizeof binding, NULL, &err));
    f.zHandle = f.target.depth = f.handle = 0;
    BYTE viewport[20] = {28, 0, 1};
    put(viewport + 12, 640);
    put(viewport + 16, 480);
    assert(commands(&f, viewport, sizeof viewport, &v, &err));
    viewport[4] = 1;
    assert(!commands(&f, viewport, sizeof viewport, &v, &err));
    BYTE state[] = {8, 0, 1, 0, 62, 0, 0, 0, 1, 0, 0, 0};
    assert(commands(&f, state, sizeof state, &v, &err) && f.inside);
    state[8] = 0;
    assert(commands(&f, state, sizeof state, &v, &err) && !f.inside);
    const BYTE switches[] = {7, 15, 27, 28, 52};
    for (unsigned i = 0; i < sizeof switches; i++) {
        state[4] = switches[i];
        state[8] = 1;
        assert(commands(&f, state, sizeof state, &v, &err) && !primitive(&f, &v, 0, 1, 2));
        state[8] = 0;
        assert(commands(&f, state, sizeof state, &v, &err) && primitive(&f, &v, 0, 1, 2));
    }
    BYTE tex[] = {25, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0};
    assert(commands(&f, tex, sizeof tex, &v, &err) && !primitive(&f, &v, 0, 1, 2));
    tex[4] = 1;
    assert(!commands(&f, tex, sizeof tex, &v, &err));
    f.tex = 0;
    f.cull = 1;
    put(data + 1, 0x80000000);
    assert(primitive(&f, &v, 0, 1, 2) && !f.target.draw.scene.v[9].x);
    put(data + 1, 0x7f800000);
    assert(!primitive(&f, &v, 0, 1, 2));
    put(data + 1, 0);
    assert(!primitive(&f, &v, 0, 1, UINT32_MAX));
    v.stride = 0;
    assert(!primitive(&f, &v, 0, 1, 2));
    v.stride = 32;
    f.target.draw.scene.triangles = RS3D_MAX_TRIANGLES - 1;
    assert(primitive(&f, &v, 0, 1, 2) && !primitive(&f, &v, 0, 1, 2));
    f.failed = TRUE;
    assert(!commands(&f, state, sizeof state, &v, &err));
    f.failed = FALSE;
    assert(!commands(&f, state, 65537, &v, &err) && !commands(&f, NULL, 4, &v, &err));
}

static void depth_values(void)
{
    DWORD z;
    assert(!scale_z(0x7fc00000, &z) && !scale_z(0xbf800000, &z) && !scale_z(0x3f800001, &z));
    assert(scale_z(0x80000000, &z) && !z);
    for (unsigned i = 0; i <= 65536; i++) {
        float in = i / 65536.f, ref = in * 65535.f;
        DWORD bits, result;
        memcpy(&bits, &in, sizeof bits);
        memcpy(&result, &ref, sizeof result);
        assert(scale_z(bits, &z) && z == result);
        assert(clear_depth(bits, &z) && z == (DWORD)ref);
    }
    Frame f;
    initialize(&f);
    f.target.depth = FB_SIZE;
    BYTE data[60] = {0};
    for (unsigned i = 0; i < 3; ++i) {
        sample(data + 20 * i, i == 1 ? 640 : 0, i == 2 ? 480 : 0, 0xff123456u);
        put(data + 20 * i + 8, 0x3f000000);
    }
    Vertices v = {data, sizeof(data), 20, 0x44};
    BYTE clear[36] = {42, 0, 1, 0, 1};
    DWORD err = 0;
    put(clear + 28, 640);
    put(clear + 32, 480);
    assert(!commands(&f, clear, sizeof clear, &v, &err));
    clear[4] = 3;
    assert(commands(&f, clear, sizeof clear, &v, &err) && f.target.draw.clearZ == 0);
    put(clear + 12, 0x3f800001);
    assert(!commands(&f, clear, sizeof clear, &v, &err));
    put(clear + 12, 0x3f800000);
    assert(commands(&f, clear, sizeof clear, &v, &err));
    assert(!primitive(&f, &v, 0, 1, 2));
    f.z = f.zWrite = 1;
    assert(f.target.draw.clearZ == 65535);
    for (unsigned func = 1; func <= 8; ++func) {
        assert(commands(&f, clear, sizeof clear, &v, &err));
        f.zFunc = func;
        assert(primitive(&f, &v, 0, 1, 2) && f.target.draw.scene.v[0].z == 0x46ffff00u);
        assert(valid_depth(&f.target.draw) && f.target.draw.zFunc == func);
        f.zFunc = func % 8 + 1;
        assert(!primitive(&f, &v, 0, 1, 2));
    }
    f.target.draw.clearZ = 65536;
    assert(!valid_depth(&f.target.draw));
    assert(commands(&f, clear, sizeof clear, &v, &err));
    f.zFunc = 0;
    assert(!primitive(&f, &v, 0, 1, 2));
    f.zFunc = 9;
    assert(!primitive(&f, &v, 0, 1, 2));
    f.zFunc = 2;
    f.zBias = 1;
    assert(!primitive(&f, &v, 0, 1, 2));
    // 1280x960 requested on a 1024x768 desktop gives this NT5 client.
    unsigned window_rows = context_rows9(1030, 755, FB_SIZE, 0, 0, 0, 1);
    assert(window_rows == 2048);
    // Check the separate Z allocation as well as the colour/depth pair.
    unsigned window_z = FB_SIZE + 4128 * 755;
    assert(!heap_valid(window_z, 1030, 755, 4128, 4));
    assert(heap_rows_valid(window_z, 1030, 755, 4128, 4, window_rows));
    assert(!heap_rows_valid(window_z, 1030, 755, 4096, 4, window_rows));
    assert(!heap_rows_valid(VRAM - 4128 * 755 + 4, 1030, 755, 4128, 4, window_rows));
    assert(targets_rows_valid(FB_SIZE, 1030, 755, 4128, window_z, 4128, 0, window_rows));
    assert(targets_rows_valid(FB_SIZE, 1030, 755, 4120, FB_SIZE + 4120 * 755, 4120, 0, window_rows));
    assert(!targets_rows_valid(FB_SIZE, 1030, 755, 4120, FB_SIZE + 4120 * 755 - 4, 4120, 0, window_rows));
    assert(!targets_rows_valid(0, 1030, 755, 4120, 0, 0, 0, window_rows));
    assert(!targets_valid(FB_SIZE, 1030, 755, 4120, 0, 0, 0));
    assert(context_rows9(1280, 1024, FB_SIZE, 0, 0, 0, 1) == 2048);
    assert(context_rows9(1281, 1024, FB_SIZE, 0, 0, 0, 1) == YRES);
    assert(context_rows9(1280, 1025, FB_SIZE, 0, 0, 0, 1) == YRES);
    assert(context_rows9(1030, 755, FB_SIZE, 0, 0, 0, 0) == YRES);
    assert(context_rows9(1030, 755, FB_SIZE, 0, 0, 2, 1) == YRES);
    assert(context_rows9(1030, 755, FB_SIZE, 0, 8, 0, 1) == YRES);
    assert(context_rows9(1030, 755, FB_SIZE, 1, 0, 0, 1) == YRES);
    assert(context_rows9(1030, 755, 0, 0, 0, 0, 1) == YRES);
    assert(targets_valid(0, 640, 480, 1280, FB_SIZE, 1280, 1));
    assert(!targets_valid(0, 640, 480, 1280, FB_SIZE, 1280, 0));
    assert(!targets_valid(0, 640, 480, 1280, FB_SIZE, 1280, 2));
    assert(!targets_valid(4, 640, 480, 1280, FB_SIZE, 1280, 1));
    assert(!targets_valid(0, 640, 480, 1284, FB_SIZE, 1280, 1));
    assert(!targets_valid(0, 0xffffffffu, 480, 1280, FB_SIZE, 1280, 1));
    assert(!targets_valid(FB_SIZE, 640, 480, 1280, FB_SIZE + 640 * 478 * 2, 1280, 1));
    assert(targets_valid(FB_SIZE, 640, 480, 2560, FB_SIZE + 480 * 2560, 1280, 0));
    assert(targets_valid(FB_SIZE + 480 * 1280, 640, 480, 2560, FB_SIZE, 1280, 0));
    assert(!targets_valid(FB_SIZE, 640, 480, 2560, FB_SIZE + 480 * 2560 - 4, 1280, 0));
    assert(!targets_valid(FB_SIZE, 640, 480, 2560, VRAM - 480 * 1280 + 4, 1280, 0));
    assert(!targets_valid(FB_SIZE, 640, 480, 2560, 0, 1280, 0));
    assert(!targets_valid(FB_SIZE, 640, 480, 2560, 0xfe000000, UINT32_MAX, 0));
}

static DWORD float_bits(float x)
{
    DWORD v;
    memcpy(&v, &x, sizeof v);
    return v;
}

static void texture_states(void)
{
    DWORD v, seed = 305419896u;
    assert(!texture_axis(0x7fc00000u, 0x3f800000u, &v));
    assert(!texture_axis(0xc0000001u, 0x3f800000u, &v));
    assert(!texture_axis(0, 0x3fc00001u, &v));
    assert(!texture_axis(0, 0x3b7fffffu, &v));
    assert(texture_axis(0x80000000u, 0x3b800000u, &v) && !v);
    for (unsigned i = 0; i < 131072; i++) {
        seed = 1664525u * seed + 1013904223u;
        float u = (float)(int32_t)seed * 0x1p-30f;
        seed = 1664525u * seed + 1013904223u;
        float rw = 1.f / 256 + (seed & 0x7fffffu) * (1.49f / 8388608);
        assert(texture_axis(float_bits(u), float_bits(rw), &v));
        assert(v == float_bits(u * rw * 256.f));
    }
    Frame f;
    initialize(&f);
    Render *q = &f.target;
    q->base = FB_SIZE;
    q->pitch = 2560;
    q->depth = q->base + 480 * q->pitch;
    q->zPitch = 1280;
    unsigned texels = q->depth + 480 * q->zPitch;
    assert(!image_valid(q, q->base) && !image_valid(q, q->depth));
    assert(!image_valid(q, texels - 4) && image_valid(q, texels));
    assert(!image_valid(q, texels + 2) && !image_valid(q, 0));
    assert(image_valid(q, VRAM - sizeof(RS3DTexture)));
    assert(!image_valid(q, VRAM - sizeof(RS3DTexture) + 4) && !image_valid(q, UINT32_MAX - 3));
    assert(render_bytes(q) == RENDER_HEADER + WINDOW_BYTES(0));
    q->depth = q->zPitch = 0;
    f.cleared = TRUE;
    f.perspective = 1;
    f.imageHandle = 91;
    f.imageBase = texels;
    BYTE data[3 * 32] = {0};
    Vertices vertices = {data, sizeof data, 32, 0x1c4};
    for (unsigned i = 0; i < 3; i++) {
        BYTE *p = data + 32 * i;
        sample(p, i == 1 ? 128 : 0, i == 2 ? 64 : 0, 0xffffffff);
        put(p + 12, float_bits(.5f));
        put(p + 24, float_bits(.25f));
        put(p + 28, float_bits(-.5f));
    }
    BYTE stage[] = {25, 0, 8, 0, 0, 0, 0, 0,  91, 0, 0, 0, 0, 0, 1, 0,  2,  0, 0, 0, 0, 0, 2,
                    0,  2, 0, 0, 0, 0, 0, 13, 0,  1, 0, 0, 0, 0, 0, 14, 0,  1, 0, 0, 0, 0, 0,
                    16, 0, 2, 0, 0, 0, 0, 0,  17, 0, 2, 0, 0, 0, 0, 0,  18, 0, 1, 0, 0, 0};
    DWORD off;
    assert(!commands(&f, stage, sizeof(stage) - 1, &vertices, &off));
    assert(commands(&f, stage, sizeof(stage), &vertices, &off));
    assert(texture_ok(&f) && primitive(&f, &vertices, 0, 1, 2));
    const RS3DTexVertex *p = q->draw.mapped.v;
    assert(q->image == texels && p->s == float_bits(32.f) && p->t == float_bits(-64.f));
    assert(render_bytes(q) == RENDER_HEADER + MAPPED_BYTES(1));
    {
        Frame m = f;
        m.colorOp = 4;
        m.arg2 = 0;
        assert(texture_ok(&m) && !primitive(&m, &vertices, 0, 1, 2));
        Render *r = &m.target;
        r->draw.lit.triangles = 0;
        put(data + 16, 0xff4f6172);
        assert(primitive(&m, &vertices, 0, 1, 2));
        const LitVertex *a = r->draw.lit.v;
        assert(r->draw.modulate == 1 && r->image == texels && a->color == 0xff4f6172);
        assert(a->s == float_bits(32.f) && a->t == float_bits(-64.f));
        assert(render_bytes(r) == RENDER_HEADER + LIT_BYTES(1));
        m.arg1 = 1;
        m.arg2 = 2;
        assert(texture_ok(&m) && primitive(&m, &vertices, 0, 1, 2));
        assert(render_bytes(r) == RENDER_HEADER + LIT_BYTES(2));
        m.arg1 = 2;
        assert(!texture_ok(&m));
        r->draw.modulate = 2;
        assert(!render_bytes(r));
        r->draw.modulate = 1;
        r->image = 0;
        assert(!render_bytes(r));
        put(data + 16, 0xffffffff);
    }
    f.tex = 0;
    assert(!primitive(&f, &vertices, 0, 1, 2));
    f.tex = 91;
    f.imageHandle = 92;
    assert(!texture_ok(&f));
    f.imageHandle = 91;
    f.mip = 2;
    assert(!texture_ok(&f));
    f.mip = 1;
    f.minFilter = 1;
    assert(!texture_ok(&f));
    f.minFilter = 2;
    put(data + 12, 0x7fc00000);
    assert(!primitive(&f, &vertices, 0, 1, 2));
    assert(q->draw.mapped.triangles == 1);
    q->draw.mapped.triangles = UINT32_MAX;
    assert(!render_bytes(q));
}

// Dispatch through the actual MMIO command register. The last words of
// the packet are on a separate guest page. No display update may be
// requested for the off-screen transfer alone.
typedef struct {
    BYTE pages[2][ND2_PAGE];
    unsigned cards;
    V2Card *pair;
    int deny;
    BYTE *shader_pages;
    BYTE *vertex_pages;
    BYTE *gather_page;
} Machine;

static uint8_t *fetch_page(void *ctx, uint32_t address, bool write)
{
    Machine *m = ctx;
    assert(!write);
    if (address == 0x4000) return m->pages[0];
    if (address == 0x80004000u) return m->gather_page;
    if (!m->deny && address == 0x5000) return m->pages[1];
    if (m->shader_pages && address >= 0x6000 && address < 0xa000)
        return m->shader_pages + (address - 0x6000);
    if (m->vertex_pages && address >= 0xa000 && address < 0xf000)
        return m->vertex_pages + (address - 0xa000);
    return NULL;
}

static unsigned dispatch(ND2 *d, uint32_t op)
{
    Machine *m = d->context;
    if (op == RS8_COMMAND) return rs8_issue(d, m->pair, m->cards);
    if (op == RS8_AUTOGEN) return rs8_autogen9(d);
    return v2_readback(d, op, m->pair, m->cards);
}

static unsigned issue(ND2 *d, uint32_t code, const CopyRequest *q)
{
    Machine *m = d->context;
    memcpy((BYTE *)m->pages + ND2_PAGE - 11, q, sizeof(*q));
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - 11);
    nd2_write(d, ND2_CONTROL + 0x38, 4, code);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

static void host_transfer(V2Card *pair, unsigned cards, CopyRequest q)
{
    Machine m = {.cards = cards, .pair = pair};
    ND2 d;
    assert(nd2_create(&d, fetch_page, &m));
    d.state.active = 1;
    d.state.mode = 2;
    assert(issue(&d, q.code, &q) == ND2_UNSUPPORTED);
    d.extension = dispatch;
    assert(issue(&d, 0xbad, &q) == ND2_UNSUPPORTED);
    assert(issue(&d, XPDM_Z, &q) == ND2_INVALID);
    m.deny = 1;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    m.deny = 0;
    d.state.mode = 1;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    d.state.mode = 2;
    q.base = FB_SIZE - 4;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.base = FB_SIZE;
    q.cards = 3 - cards;
    assert(issue(&d, q.code, &q) == ND2_UNSUPPORTED);
    assert(!d.written && !d.dirty && !d.pixels[q.base / 4]);
    q.cards = cards;
    assert(issue(&d, q.code, &q) == ND2_OK);
    assert(d.pixels[q.base / 4] == 0xff0000 && d.pixels[q.base / 4 + 4] == 0xff00);
    assert(!d.dirty && d.written == FB_SIZE + 64);
    q.code = XPDM_Z;
    q.base = VRAM - 32;
    q.pitch = 8;
    assert(issue(&d, q.code, &q) == ND2_OK);
    assert(d.pixels[q.base / 4] == 0xabcd0001 && d.written == VRAM && !d.dirty);
    // The hidden page alternates between the DD heap and the original
    // desktop. The visible page is never overwritten by a back copy.
    q = (CopyRequest){XPDM_VERSION, sizeof q, XPDM_565, cards, FB_SIZE, 1280, 640, 480};
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    d.state.active = ND2_RGB565;
    d.state.mode = 0;
    assert(issue(&d, q.code, &q) == ND2_OK);
    assert(d.pixels[FB_SIZE / 4] == 0x001ff800 && !d.dirty && d.pixels[(FB_SIZE + 1280) / 4] == 0x001f07e0);
    q.base = 0;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, FB_SIZE);
    assert(nd2_scanout(&d)[640] == 0x00ff00);
    d.dirty = d.resized = false;
    q.base = 4;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.base = 0;
    q.height--;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.height++;
    q.code = XPDM_Z;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.code = XPDM_565;
    d.texture_epoch = 89;
    assert(issue(&d, q.code, &q) == ND2_OK && !d.dirty && d.pixels[0] == 0x001ff800);
    assert(!d.texture_epoch);
    for (unsigned kind = 0; kind < 2; ++kind) {
        q.code = kind ? XPDM_565 : XPDM_Z;
        q.base = FB_SIZE + 1280 * 480 - 4;
        assert(issue(&d, q.code, &q) == ND2_INVALID);
        q.base += 4;
        assert(issue(&d, q.code, &q) == ND2_OK);
        q.base = FB_SIZE;
        assert(issue(&d, q.code, &q) == ND2_INVALID);
    }
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, 0);
    assert(nd2_scanout(&d)[0] == 0xff0000 && nd2_scanout(&d)[1] == 0xff);
    // XRGB flips require explicit opt-in. Check the last legal page
    // and both edges of the scanned range for colour and Z copies.
    nd2_write(&d, ND2_CONTROL + 8, 4, 640);
    nd2_write(&d, ND2_CONTROL + 12, 4, 480);
    nd2_write(&d, ND2_CONTROL + 16, 4, 32);
    nd2_write(&d, ND2_CONTROL + 20, 4, 2560);
    nd2_write(&d, ND2_CONTROL + 24, 4, 1);
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, FB_SIZE);
    assert(!d.scan_base);
    nd2_write(&d, ND2_CONTROL + 24, 4, ND2_XRGB);
    assert(d.state.active == ND2_XRGB);
    unsigned end_page = VRAM - 2560 * 480;
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, end_page + 4);
    assert(!d.scan_base);
    q = (CopyRequest){XPDM_VERSION, sizeof q, XPDM_COPY, cards, end_page, 2560, 640, 480};
    assert(issue(&d, q.code, &q) == ND2_OK);
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, end_page);
    assert(nd2_scanout(&d) == d.pixels + end_page / 4 && nd2_scanout(&d)[640] == 0x00ff00);
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.base = 0;
    q.height = 479;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.height = 480;
    q.code = XPDM_565;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.code = XPDM_COPY;
    d.dirty = false;
    assert(issue(&d, q.code, &q) == ND2_OK && !d.dirty && d.pixels[0] == 0xff0000);
    q.code = XPDM_Z;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.base = end_page - 2560 * 480 + 4;
    assert(issue(&d, q.code, &q) == ND2_INVALID);
    q.base -= 4;
    assert(issue(&d, q.code, &q) == ND2_OK);
    nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, 0);
    assert(d.dirty && nd2_scanout(&d) == d.pixels && d.pixels[1] == 0xff);
    nd2_destroy(&d);
    assert(!d.extension);
}

#include "check8.inc"
#include "check-autogen9.inc"

static void transfer(unsigned cards)
{
    V2Card *pair = calloc(cards, sizeof *pair);
    uint32_t *ram = malloc(VRAM);
    assert(pair && ram);
    memset(ram, 0xda, VRAM);
    CopyRequest q = {0x10000, sizeof q, XPDM_COPY, cards, VRAM - 64, 16, 3, 4};
    assert(valid_copy(&q, FB_SIZE, VRAM) && window_valid(q.base, q.width, q.height, q.pitch));
    assert(!valid_copy(&q, FB_SIZE, VRAM - 1) && !valid_copy(NULL, FB_SIZE, VRAM));
    for (unsigned field = 0; field < 8; field++) {
        CopyRequest bad = q;
        DWORD broken = UINT32_MAX;
        memcpy((BYTE *)&bad + field * 4, &broken, sizeof broken);
        assert(!valid_copy(&bad, FB_SIZE, VRAM));
    }
    assert(!window_valid(FB_SIZE - 4, 1, 1, 4) && !window_valid(VRAM - 4, 1, 2, 4));
    assert(!window_valid(FB_SIZE + 1, 1, 1, 4) && !window_valid(FB_SIZE, 3, 4, 8));
    assert(!window_valid(FB_SIZE, 1, UINT32_MAX, 4));
    for (unsigned i = 0; i < cards; ++i) {
        V2Card *c = pair + i;
        c->enabled = 1;
        c->base = 0xd0000000u + (i << 24);
        c->pci = V2_PCI_INIT | (i ? V2_PCI_SNOOP | V2_PCI_SLAVE | pair->base : 0);
        c->reg[V2_INIT1 / 4] = (10 << 4) | (cards == 2 ? V2_SLI : 0);
        c->reg[V2_INIT2 / 4] = (150 << 11) | V2_SYNC;
        c->reg[V2_INIT6 / 4] = i ? 0 : V2_MASTER;
        c->reg[V2_DIM / 4] = (480 << 16) | 639;
        c->reg[V2_LFB_MODE / 4] = 64;
        V2Surface view;
        assert(v2_surface(c, &view));
        for (unsigned y = i; y < 4; y += cards) {
            uint16_t *p = c->frame + v2_index(&view, 1, 0, y);
            uint16_t *aux = c->frame + v2_index(&view, 2, 0, y);
            aux[0] = y + 1;
            aux[1] = 0xabcd;
            aux[2] = 0x1234;
            p[0] = (y & 1) ? 0x07e0 : 0xf800;
            p[1] = 0x001f;
            p[2] = 0x8410;
        }
    }
    host_transfer(pair, cards, q);
    uint32_t *dst = ram + q.base / 4;
    V2Card *last = pair + cards - 1;
    assert(!pull_back(pair, 3, ram, VRAM, &q) && !pull_back(pair, cards, NULL, VRAM, &q));
    assert(!pull_back(pair, cards, ram, VRAM - 4, &q));
    last->pending = 1;
    assert(!pull_back(pair, cards, ram, VRAM, &q));
    last->pending = 0;
    last->reg[V2_CMD_DEPTH / 4] = 1;
    assert(!pull_back(pair, cards, ram, VRAM, &q));
    last->reg[V2_CMD_DEPTH / 4] = 0;
    if (cards == 2) {
        last->pci ^= V2_PCI_SLAVE;
        assert(!pull_back(pair, cards, ram, VRAM, &q));
        last->pci ^= V2_PCI_SLAVE;
        last->front = 1;
        assert(!pull_back(pair, cards, ram, VRAM, &q));
        last->front = 0;
    }
    for (unsigned i = 0; i < 16; i++) assert(dst[i] == 0xdadadadau);
    assert(pull_back(pair, cards, ram, VRAM, &q));
    for (unsigned y = 0; y < 4; y++) {
        const uint32_t *p = dst + y * 4;
        assert(p[0] == ((y & 1) ? 0x00ff00u : 0xff0000u) && p[1] == 0xff && p[2] == 0x848284u &&
               p[3] == 0xdadadadau);
    }
    assert(dst[-1] == 0xdadadadau);
    for (unsigned i = 0; i < cards; i++) pair[i].front = 1;
    assert(pull_back(pair, cards, ram, VRAM, &q) && !dst[0] && !dst[14]);
    memset(dst, 0xdd, 64);
    q.code = XPDM_Z;
    q.pitch = 8;
    assert(pull_back(pair, cards, ram, VRAM, &q));
    for (unsigned y = 0; y < 4; y++) {
        uint16_t out[4];
        memcpy(out, dst + y * 2, sizeof out);
        assert(out[0] == y + 1 && out[1] == 0xabcd && out[2] == 0x1234 && out[3] == 0xdddd);
    }
    stream_test(pair, cards);
    for (unsigned i = 0; i < cards; i++) pair[i].reg[V2_INIT2 / 4] = (350 << 11) | V2_SYNC;
    assert(!pull_back(pair, cards, ram, VRAM, &q));
    free(ram);
    free(pair);
}

#include "check-affine8.inc"

int main(void)
{
    (void)rs3dInterface;
    integrated_gpu();
    affine_alpha();
    automatic_levels9();
    texture_heap9();
    (void)xpdmInterface;
    parser();
    depth_values();
    texture_states();
    transfer(1);
    transfer(2);
    puts("XPDM DP2, vertex ranges, six texture formats, mip, Z16, blend, video memory and SLI readback OK");
    return 0;
}
