// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// An independent, byte-addressed stand-in for the Windows 2000 driver.
#include "nd2.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PACKET = 4090, TARGET = 8190, RECT = 12400, POINT = 12450, BRUSH = 12500,
       SURFACE = 12600, IMAGE = 16384, PAGES = 16 };
static uint8_t ram[ND2_PAGE * PAGES];
static unsigned blocked = UINT32_MAX, readonly = UINT32_MAX;
static ND2 device;
static uint32_t *pixels;
static uint8_t *page(void *ctx, uint32_t a, bool write)
{
    assert(!(a & (ND2_PAGE - 1)));
    assert(ctx == ram);
    return a == blocked || (write && a == readonly) || a >= sizeof(ram) ? NULL : ram + a;
}
static void store(unsigned a, uint32_t value)
{
    memcpy(ram + a, &value, 4);
}
static uint32_t read32(unsigned a)
{
    uint32_t result;
    memcpy(&result, ram + a, 4);
    return result;
}
static void put(unsigned reg, uint32_t value)
{
    nd2_write(&device, ND2_CONTROL + reg, 4, value);
}
static uint32_t get(unsigned reg)
{
    return nd2_read(&device, ND2_CONTROL + reg, 4);
}
static unsigned command(unsigned op)
{
    put(0x34, PACKET);
    assert(!get(0x3c));
    put(0x38, op);
    return get(0x3c);
}
static void transport(void)
{
    unsigned w, h;
    assert(get(0) == 0x3244504e && get(4) == 0x10003);
    assert(get(0x28) == 0x1d && get(0x2c) == ND2_BASE && get(0x30) == 0x4000000);
    assert(!nd2_geometry(&device, &w, &h));
    assert(nd2_read(&device, ND2_CONTROL + 1, 4) == 0x03324450);
    assert(nd2_read(&device, ND2_CONTROL + 3, 2) == 0x0332);
    nd2_write(&device, ND2_CONTROL + 0x35, 2, 0xabcd);
    assert(get(0x34) == 0xabcd00);
    nd2_write(&device, ND2_CONTROL + 0x38, 1, 1);
    assert(!get(0x3c));
    put(0x34, 0xfffffffcu);
    put(0x38, 3);
    assert(get(0x3c) == 2);
    assert(command(0x777) == 3);
    store(PACKET, 0x10000);
    store(PACKET + 4, 20);
    store(PACKET + 8, 55);
    store(PACKET + 16, TARGET);
    store(TARGET, 99);
    readonly = 8192;
    assert(command(1) == 2 && !read32(TARGET + 4) && !read32(PACKET + 12));
    readonly = 4096;
    assert(command(1) == 2 && !read32(TARGET + 4) && !read32(PACKET + 12));
    readonly = UINT32_MAX;
    assert(command(1) == 1 && read32(TARGET + 4) == (99 ^ 0xa5a55a5au));
    assert(read32(PACKET + 12) == (55 ^ 0xa5a55a5au));
    store(PACKET + 4, 16);
    assert(command(2) == 1);
    unsigned n = read32(PACKET + 8);
    assert(n >= 10 && n <= 256 && !read32(PACKET + 12));
    for (unsigned i = 0; i < n; ++i) {
        store(PACKET + 4, 52);
        store(PACKET + 8, i);
        assert(command(3) == 1 && read32(PACKET + 20) == 32);
        store(PACKET + 4, 12);
        assert(command(4) == 1 && nd2_geometry(&device, &w, &h));
        assert(w == read32(PACKET + 12) && h == read32(PACKET + 16));
        assert(get(8) == w && get(12) == h && get(16) == 32 && get(20) == 4 * w);
        assert(w * h <= ND2_SIZE / 4 && (get(0x28) & 2));
    }
    store(PACKET + 8, n);
    assert(command(4) == 2);
    ND2State bad = device.state;
    bad.mode = n;
    assert(!nd2_valid(&bad));
    put(0x18, 2);
    put(8, UINT32_MAX);
    put(0x18, 1);
    assert(!nd2_geometry(&device, &w, &h));
    put(8, 640); put(12, 480); put(16, 32); put(20, 2560);
    put(0x18, 1);
    assert(nd2_geometry(&device, &w, &h) && w == 640 && h == 480);
    for (unsigned bytes = 1; bytes <= 4; bytes *= 2) {
        uint32_t last = ND2_BASE + ND2_SIZE - bytes;
        nd2_write(&device, last, bytes, 0x37);
        nd2_write(&device, last + 1, bytes, 0x55);
        assert(nd2_read(&device, last, bytes) == 0x37);
        assert(device.written == ND2_SIZE);
        assert(nd2_read(&device, last + 1, bytes) == UINT32_MAX);
    }
    assert(nd2_contains(ND2_CONTROL) && !nd2_contains(ND2_CONTROL + ND2_PAGE));
    assert(nd2_contains(ND2_BASE) && !nd2_contains(ND2_BASE + ND2_SIZE));
}

static void draw(uint32_t *q, unsigned status)
{
    memcpy(ram + PACKET, q, 100);
    assert(command(16) == status);
}

static uint32_t sample(unsigned x, unsigned y)
{
    return (64u * y + x) * 0x42a34f7bu + 0xc6e1938fu;
}

static uint32_t truth(unsigned op, uint32_t src, uint32_t dst)
{
    uint32_t result = 0;
    for (unsigned bit = 0; bit < 32; ++bit) {
        unsigned index = ((src >> bit & 1) << 1) | (dst >> bit & 1);
        result |= (op >> index & 1) << bit;
    }
    return result;
}

static void rendering(void)
{
    uint32_t q[25] = {0x10000, 100, 16, 9, 1, SURFACE, 0, 0, 0, RECT, POINT,
                      0, BRUSH, 0, 0xcccc};
    uint32_t surface[13] = {0, 0, 0, 0, 4, 3, 48, IMAGE, IMAGE + 32, (uint32_t)-16, 0, 6, 0};
    for (unsigned i = 0; i < 12; ++i) store(IMAGE + i * 4, i + 6);
    memcpy(ram + SURFACE, surface, sizeof(surface));
    memcpy(ram + RECT, (int32_t[]){-1, -1, 3, 2}, 16);
    draw(q, 1);
    assert(pixels[0] == 11 && pixels[1] == 12 && pixels[2] == 13 && pixels[640] == 7);
    assert(!pixels[3] && !pixels[643] && !pixels[1280]);

    for (unsigned op = 0; op < 16; ++op) {
        q[14] = op * 0x1111u;
        pixels[0] = sample(12, 9);
        draw(q, 1);
        assert(pixels[0] == truth(op, 11, sample(12, 9)));
    }
    q[14] = 0x6969; // also depends on the pattern
    draw(q, 3);
    q[14] = 0xcccc;
    draw(q, 1);

    // Page 1 of the bitmap is valid. The final row is unavailable.
    // Retrying in Windows must not see even a partial blit.
    store(SURFACE + 32, IMAGE + ND2_PAGE - 32);
    store(SURFACE + 36, 16);
    blocked = IMAGE + ND2_PAGE;
    device.dirty = false;
    draw(q, 3);
    assert(pixels[0] == 11 && !device.dirty);
    blocked = UINT32_MAX;
    store(SURFACE + 32, 0xfffffffcu);
    draw(q, 3);
    assert(!device.dirty);

    memcpy(ram + RECT, (int32_t[]){0, 0, 5, 5}, 16);
    store(BRUSH, 0x00c040ff);
    q[14] = 0xf0f0;
    q[15] = 3; q[16] = 4;
    q[19] = 1; q[21] = 1; q[22] = 2; q[23] = 4; q[24] = 3;
    draw(q, 1);
    for (unsigned y = 4; y < 9; ++y)
        for (unsigned x = 3; x < 8; ++x)
            assert(pixels[y * 640 + x] == (y == 6 && x >= 4 && x < 7 ? 0x00c040ff : 0));
    q[14] = 0x5555;
    draw(q, 1);
    assert(pixels[6 * 640 + 5] == ~0x00c040ffu);
    q[14] = 0x5a5a;
    draw(q, 1);
    assert(pixels[6 * 640 + 5] == UINT32_MAX);
    device.dirty = false;
    q[19] = 2;
    draw(q, 3);
    q[19] = 0; q[14] = 0x55aa;
    draw(q, 3);
    q[14] = 0xcccc; q[3] = 1;
    draw(q, 3);
    q[3] = 9;
    device.accelerate = false;
    draw(q, 3);
    assert(!(get(0x28) & 0x10) && !device.dirty);
    device.accelerate = true;

    // Test all 16 two-input truth tables at every overlapping
    // displacement. Both operands come from the unmodified image.
    q[3] = 11;
    q[15] = q[16] = 0;
    unsigned cases = 0;
    for (unsigned op = 0; op < 16; ++op) {
        q[14] = op * 0x1111u;
        for (int dy = -8; dy <= 8; ++dy) for (int dx = -8; dx <= 8; ++dx) {
            for (unsigned y = 0; y < 26; ++y)
                for (unsigned x = 0; x < 26; ++x)
                    pixels[640 * y + x] = sample(x, y);
            memcpy(ram + RECT, (int32_t[]){8 + dx, 8 + dy, 17 + dx, 17 + dy}, 16);
            memcpy(ram + POINT, (int32_t[]){8, 8}, 8);
            draw(q, 1);
            for (int y = 0; y < 26; ++y) {
                for (int x = 0; x < 26; ++x) {
                    bool dst = x >= 8 + dx && x < 17 + dx && y >= 8 + dy && y < 17 + dy;
                    uint32_t expected = sample(x, y);
                    if (dst) expected = truth(op, sample(x - dx, y - dy), expected);
                    assert(pixels[y * 640 + x] == expected);
                }
            }
            ++cases;
        }
    }
    assert(cases == 16 * 289);
    q[14] = 0xcccc;
    memcpy(ram + RECT, (int32_t[]){INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX}, 16);
    q[15] = q[16] = INT32_MAX;
    draw(q, 3);
    q[15] = q[16] = 0;
    memcpy(ram + POINT, (int32_t[]){INT32_MIN, INT32_MIN}, 8);
    draw(q, 1);
    q[3] = 9;
    store(SURFACE + 32, 0xfffffff0u);
    store(SURFACE + 36, INT32_MIN);
    store(SURFACE + 16, INT32_MAX);
    store(SURFACE + 20, INT32_MAX);
    draw(q, 3);
}

int main(void)
{
    assert(nd2_create(&device, page, ram));
    pixels = device.pixels;
    transport();
    rendering();
    nd2_destroy(&device);
    assert(!device.pixels && !device.scratch);
    puts("NPDISP2K: capabilities, mode table, split requests, clipped blits, 4624 overlapping blits and fallback OK");
    return 0;
}
