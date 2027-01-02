// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// An independent, byte-addressed stand-in for the Windows 2000 driver.
#include "nd2.h"
#include "nd2_rect.h"
#include "ND2/restore-blt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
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
static unsigned private_command(ND2 *d, uint32_t op)
{
    uint32_t pair[2] = {0};
    assert(d == &device);
    if (op != 0x777) return ND2_UNSUPPORTED;
    if (!nd2_request(d, pair, sizeof(pair))) {
        assert(!pair[0] && !pair[1]);
        return ND2_INVALID;
    }
    assert(pair[0] == 0x10000 && pair[1] == 20);
    return ND2_OK;
}
static void transport(void)
{
    unsigned w, h;
    assert(get(0) == 0x3244504e && get(4) == 0x10003);
    assert(get(0x28) == 0x113dd && get(0x2c) == ND2_BASE && get(0x30) == 0x4000000);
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
    assert(!device.extension);
    device.extension = private_command;
    blocked = ND2_PAGE;
    assert(command(0x777) == ND2_INVALID);
    blocked = UINT32_MAX;
    readonly = ND2_PAGE;
    assert(command(0x777) == ND2_OK && command(0x778) == ND2_UNSUPPORTED);
    assert(!nd2_request(&device, NULL, 4));
    assert(!nd2_request(&device, pixels, ND2_PAGE + 1));
    device.extension = NULL;
    assert(command(0x777) == ND2_UNSUPPORTED);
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
    // NPDISP 0.4 still reports version 0x10003. Neither a DDB nor a
    // framebuffer offset in OriginX may be treated as a DIB coordinate.
    device.dirty = false;
    for (unsigned flag = 0x10; flag <= 0x80; flag <<= 1) {
        q[3] = 9 | flag;
        draw(q, ND2_UNSUPPORTED);
        assert(!device.dirty && !pixels[0] && !pixels[1] && !pixels[640]);
    }
    q[3] = 9;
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

// Put consecutive virtual image pages in reverse physical order. Every
// request re-resolves them, even at the same virtual address and stride.
static unsigned dib_walks, dib_swap;
static uint8_t *dib_page(void *ctx, uint32_t a, bool write)
{
    if (a < IMAGE) return page(ctx, a, write);
    assert(!(a & (ND2_PAGE - 1)) && !write && ctx == ram);
    ++dib_walks;
    if (a == UINT32_MAX - ND2_PAGE + 1) return ram + IMAGE;
    if (a >= sizeof ram || a == blocked) return NULL;
    return ram + sizeof ram - ND2_PAGE - ((a ^ dib_swap) - IMAGE);
}

static unsigned dib_ranges;

static bool dib_read_pages(void *ctx, uint32_t start, unsigned count, uint8_t **pages)
{
    assert(count >= 2 && !(start % ND2_PAGE));
    assert(count - 1 <= (UINT32_MAX - start) / ND2_PAGE);
    ++dib_ranges;
    for (unsigned i = 0; i < count; ++i) {
        pages[i] = dib_page(ctx, start + i * ND2_PAGE, false);
        if (!pages[i]) return false;
    }
    return true;
}

static void bitmap_uploads(bool batch)
{
    enum { W = 2560, H = 4 };
    const unsigned widths[] = {1, 7, 64, 639, 1023, 1024, 1025, 2048, W};
    assert(nd2_create(&device, dib_page, ram));
    assert(!device.read_pages);
    if (batch) device.read_pages = dib_read_pages;
    pixels = device.pixels;
    put(8, W); put(12, 1440); put(16, 32); put(20, W*4); put(0x18, 1);
    unsigned width, height;
    assert(nd2_geometry(&device, &width, &height) && width == W && height == 1440);
    for (unsigned i = IMAGE; i < sizeof ram; ++i) ram[i] = (uint8_t)sample(i, i / ND2_PAGE);
    uint32_t q[25] = {0x10000, 100, 16, 9, 1, SURFACE, 0, 0, 0, RECT, POINT,
                      0, BRUSH, 0, 0xcccc};
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    for (unsigned n = 0; n < sizeof widths / sizeof *widths; ++n) {
        unsigned w = widths[n], left = W - w;
        // Exercise both source directions and both clip representations.
        // In the clipped cases column zero and row zero must be skipped.
        for (unsigned layout = 0; layout < (w == W ? 4u : 12u); ++layout) {
            unsigned clip = layout / 4, skip = clip != 0;
            int pitch = 4 * (int)(w + skip) + (layout & 2 ? 13 : 0);
            int stride = layout & 1 ? -pitch : pitch;
            int base = IMAGE + (layout & 2 ? ND2_PAGE - 5 : 0);
            int scan0 = base + (stride < 0 ? (H - 1 + (int)skip) * pitch : 0);
            int scan = scan0 + (int)skip * (stride + 4);
            uint32_t b[13] = {0, 0, 0, 0, w + skip, H + skip, pitch * (H + skip),
                              base, scan0, (uint32_t)stride, 0, 6, 0};
            memcpy(ram + SURFACE, b, sizeof b);
            memcpy(ram + RECT, (int32_t[]){(int)(left - skip), (int)(1 - skip), W, H+1}, 16);
            q[1] = clip == 2 ? 132 : 100;
            q[19] = clip;
            q[20] = clip == 2 ? 2 : 0;
            q[21] = left; q[22] = 1; q[23] = W; q[24] = H + 1;
            if (clip == 2) {
                // The second area is invisible. Only one survives clipping.
                memcpy(ram + PACKET + 100, q + 21, 16);
                memcpy(ram + PACKET + 116, (int32_t[]){0, H+1, W, H+2}, 16);
            }
            memset(pixels, 0x5c, 4 * W * (H + 2));
            device.dirty = false;
            device.written = device.changed_end = 0;
            device.changed_start = ND2_SIZE;
            device.texture_epoch = 12;
            // Refuse the last row, including its final partial page.
            unsigned last = scan + (H - 1) * stride;
            blocked = (stride < 0 ? last : last + 4*w - 1) & ~(ND2_PAGE - 1u);
            draw(q, ND2_UNSUPPORTED);
            for (unsigned i = 0; i < W * (H + 2); ++i) assert(pixels[i] == 0x5c5c5c5cu);
            assert(!device.dirty && !device.written && !device.changed_end && device.texture_epoch == 12);
            blocked = UINT32_MAX;
            dib_ranges = dib_walks = 0;
            draw(q, ND2_OK);
            if (w >= 7) {
                unsigned low = stride < 0 ? last : scan;
                unsigned high = (stride < 0 ? scan : last) + 4 * w - 1;
                assert(dib_walks == high / ND2_PAGE - low / ND2_PAGE + 1);
                assert(dib_ranges == (unsigned)(batch && dib_walks > 1));
            }
            assert(device.dirty && !device.texture_epoch && device.changed_start == 4 * W);
            assert(device.changed_end == 4 * W * (H + 1) && device.written == device.changed_end);
            const uint8_t *out = (const uint8_t *)pixels;
            for (unsigned row = 0; row < H + 2; ++row) for (unsigned x = 0; x < W * 4; ++x) {
                uint8_t value = 0x5c;
                if (row && row <= H && x >= 4 * left) {
                    unsigned a = scan + ((int)row - 1) * stride + x - 4 * left;
                    unsigned offset = a % ND2_PAGE;
                    value = dib_page(ram, a - offset, false)[offset];
                }
                assert(out[row * W * 4 + x] == value);
            }
        }
    }
    // Three pages can feed one row. Put the end of the first row
    // exactly on a page boundary and then three bytes beyond it.
    // A complete padding page must remain invisible to the callback.
    q[1] = 100; q[19] = q[20] = 0;
    bool saved_tracking = device.track_gdi;
    device.track_gdi = true;
    uint64_t uploads[2][2];
    memcpy(uploads, device.dib_uploads, sizeof uploads);
    enum { COLS = ND2_PAGE / 4 + 1 };
    memcpy(ram + RECT, (int32_t[]){0, 0, COLS, H}, 16);
    for (unsigned gap = ND2_PAGE - 1; gap <= ND2_PAGE + 1; ++gap) {
        unsigned pitch = 4 * COLS + gap;
        for (unsigned k = 0; k < 4; ++k) {
            unsigned base = IMAGE + ND2_PAGE - (k & 2 ? 1 : 4);
            int stride = k & 1 ? -(int)pitch : (int)pitch;
            unsigned top = base + (k & 1 ? (H - 1) * pitch : 0);
            uint32_t b[13] = {0, 0, 0, 0, COLS, H, pitch * H, base, top, (uint32_t)stride, 0, 6, 0};
            memcpy(ram + SURFACE, b, sizeof b);
            unsigned mask = 0;
            for (unsigned row = 0; row < H; ++row) {
                unsigned a = base + pitch * row;
                for (unsigned i = a / ND2_PAGE; i <= (a + 4*COLS - 1) / ND2_PAGE; ++i)
                    mask |= 1u << i;
            }
            if (gap >= ND2_PAGE && !(k & 2)) blocked = IMAGE + 2 * ND2_PAGE;
            memset(pixels, 0x5c, 4 * W * H);
            dib_ranges = dib_walks = 0;
            draw(q, ND2_OK);
            assert(dib_walks == (unsigned)__builtin_popcount(mask));
            assert(dib_ranges == (batch ? (gap >= ND2_PAGE ? H : 1) : 0));
            ++uploads[stride < 0][gap >= ND2_PAGE];
            assert(!memcmp(uploads, device.dib_uploads, sizeof uploads));
            for (unsigned row = 0; row < H; ++row) {
                const uint8_t *out = (const uint8_t *)(pixels + row * W);
                for (unsigned j = 0; j < 4 * W; ++j) {
                    unsigned a = top + row * stride + j;
                    unsigned offset = a % ND2_PAGE;
                    uint8_t expected = j < 4 * COLS ? dib_page(ram, a - offset, false)[offset] : 0x5c;
                    assert(out[j] == expected);
                }
            }
            blocked = UINT32_MAX;
        }
    }
    puts("GDI padded uploads: 12 signed strides, page gaps and unaligned rows OK");
    // Full-width positive-stride copies start one row down on both
    // surfaces. Change the actual pages between requests, then deny
    // the final one. No mapping or partial write may survive.
    q[1] = 100; q[19] = q[20] = 0;
    memcpy(ram + POINT, (int32_t[]){0, 1}, 8);
    memcpy(ram + RECT, (int32_t[]){0, 1, W, H}, 16);
    const unsigned pads[] = {0, 1, 2047, 2048, 4095};
    for (unsigned n = 0; n < sizeof pads / sizeof *pads; ++n) {
        unsigned base = IMAGE + pads[n], start = base + 4*W;
        unsigned pages = ((start % ND2_PAGE) + (H-1)*4*W + ND2_PAGE-1) / ND2_PAGE;
        uint32_t b[13] = {0, 0, 0, 0, W, H, W*H*4, base, base, 4*W, 0, 6, 0};
        memcpy(ram + SURFACE, b, sizeof b);
        for (unsigned k = 0; k < 3; ++k) {
            dib_swap = k ? ND2_PAGE : 0;
            blocked = k == 2 ? (base + 4*W*H - 1) & ~(ND2_PAGE - 1u) : UINT32_MAX;
            dib_ranges = dib_walks = 0;
            memset(pixels, 0x5c, 4*W*(H+1));
            device.dirty = false;
            device.written = device.changed_end = 0;
            device.changed_start = ND2_SIZE;
            device.texture_epoch = 12;
            draw(q, k == 2 ? ND2_UNSUPPORTED : ND2_OK);
            assert(dib_walks == pages && dib_ranges == (unsigned)batch);
            if (k != 2) ++uploads[0][0];
            assert(!memcmp(uploads, device.dib_uploads, sizeof uploads));
            if (k == 2) {
                assert(!device.dirty && !device.written && !device.changed_end && device.texture_epoch == 12);
            } else {
                assert(device.dirty && device.changed_start == 4*W && device.changed_end == 4*W*H);
                assert(device.written == device.changed_end && !device.texture_epoch);
            }
            for (unsigned i = 0; i < 4*W*(H+1); ++i) {
                uint8_t expected = 0x5c;
                if (k != 2 && i >= 4*W && i < 4*W*H) {
                    unsigned pos = base + i;
                    expected = dib_page(ram, pos - pos % ND2_PAGE, false)[pos % ND2_PAGE];
                }
                assert(((uint8_t *)pixels)[i] == expected);
            }
        }
    }
    dib_swap = 0;
    blocked = UINT32_MAX;
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    device.track_gdi = saved_tracking;
    puts("GDI packed uploads: 15 split, remapped and failed full-row copies, one lookup per page OK");
    // Map pages at both ends of the guest address space simultaneously.
    // An invalid second row must not wrap into the other valid mapping,
    // nor commit the first row or invalidate any dependent texture.
    q[1] = 100; q[19] = q[20] = 0;
    for (unsigned i = 0; i < 64; ++i) ram[1+i] = (uint8_t)(i + 1);
    for (int w = 2; w <= 8; w *= 4) { // scratch copy and direct upload
        int row = 4 * w;
        uint32_t last = UINT32_MAX - (2 * row - 1);
        const struct { uint32_t scan0; int stride; bool valid; } limits[] = {
            {last, row, true}, {last + 1, row, false}, {last + row, row + 1, false},
            {row + 1, -row, true}, {row, -row, false}, {row - 1, -row, false}
        };
        memcpy(ram + RECT, (int32_t[]){0, 0, w, 2}, 16);
        for (unsigned n = 0; n < sizeof limits / sizeof *limits; ++n) {
            uint32_t start = limits[n].scan0;
            int stride = limits[n].stride;
            uint32_t b[13] = {0, 0, 0, 0, w, 2, 2*row, start, start, (uint32_t)stride, 0, 6, 0};
            memcpy(ram + SURFACE, b, sizeof b);
            memset(pixels, 0x5c, 8 * W);
            device.dirty = false;
            device.written = device.changed_end = 0;
            device.changed_start = ND2_SIZE;
            device.texture_epoch = 12;
            draw(q, limits[n].valid ? ND2_OK : ND2_UNSUPPORTED);
            if (limits[n].valid) {
                int pos = stride > 0 ? IMAGE + ND2_PAGE - 2*row : 1 + row;
                assert(!memcmp(pixels, ram + pos, row));
                assert(!memcmp(pixels + W, ram + pos + stride, row));
                assert(device.dirty && !device.texture_epoch && device.written == 8 * W);
            } else {
                for (unsigned i = 0; i < 2 * W; ++i) assert(pixels[i] == 0x5c5c5c5cu);
                assert(!device.dirty && !device.written && !device.changed_end && device.texture_epoch == 12);
            }
        }
    }
    nd2_destroy(&device);
    memset(ram, 0, sizeof ram);
    puts("GDI DIB uploads: 112 clipped, top-down/bottom-up, split-page, address limit and late failure cases OK");
}

// Many virtual rows can share the same ordinary RAM page. Keep each
// read-only alias live and remap it between commands. No thread may
// walk the guest address space or touch the status registers.
static unsigned upload_calls, upload_ranges, upload_shift;
static bool refuse_jobs;

static bool upload_pages(void *ctx, uint32_t start, unsigned count, uint8_t **pages)
{
    assert(ctx == ram && start == IMAGE && count >= 2 && count <= 768);
    ++upload_ranges;
    for (unsigned i = 0; i < count; ++i) {
        if (start + i*ND2_PAGE == blocked) return false;
        pages[i] = ram + IMAGE + ((5*i + upload_shift) % 8)*ND2_PAGE;
    }
    return true;
}

static bool reverse_jobs(unsigned count, void *ctx, void (*run)(void *, size_t))
{
    assert(count == 4 && upload_ranges == 1 && !device.dirty);
    ++upload_calls;
    if (refuse_jobs) return false;
    for (size_t i = count; i > 0; --i) {
        run(ctx, i-1);
        assert(!device.dirty && !device.written && device.texture_epoch == 12);
    }
    return true;
}

static void large_uploads(void)
{
    enum { W = 1024, H = 768 };
    assert(nd2_create(&device, page, ram) && !device.upload_jobs);
    device.read_pages = upload_pages;
    device.upload_jobs = reverse_jobs;
    put(8, W); put(12, H); put(16, 32); put(20, W*4); put(0x18, 1);
    uint32_t q[25] = {0x10000, 100, 16, 9, 1, SURFACE, 0, 0, 0, RECT, POINT, 0, BRUSH, 0, 0xcccc};
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    for (unsigned i = 0; i < 8*ND2_PAGE; ++i) ram[IMAGE+i] = (uint8_t)sample(i, i / ND2_PAGE);
    const unsigned cases[][2] = {{255, 15}, {256, 0}, {257, 1}, {375, 8}, {766, 4095}};
    for (unsigned j = 0; j < sizeof cases / sizeof cases[0]; ++j) {
        unsigned h = cases[j][0], pad = cases[j][1], base = IMAGE + pad;
        uint32_t b[13] = {0, 0, 0, 0, W, h, W*h*4, base, base, 4*W, 0, 6, 0};
        memcpy(ram + SURFACE, b, sizeof b);
        memcpy(ram + RECT, (int32_t[]){0, 1, W, (int)h+1}, 16);
        for (unsigned k = 0; k < 4; ++k) {
            upload_calls = upload_ranges = 0;
            upload_shift = k;
            device.track_gdi = k != 2;
            uint64_t before = device.dib_batches;
            refuse_jobs = k == 3;
            blocked = k == 1 ? (base + 4*W*h - 1) & ~(ND2_PAGE-1u) : UINT32_MAX;
            memset(device.pixels, 0x5c, (h+2)*4*W);
            device.dirty = false;
            device.texture_epoch = 12;
            device.changed_start = ND2_SIZE;
            device.changed_end = device.written = 0;
            draw(q, k == 1 ? ND2_UNSUPPORTED : ND2_OK);
            assert(upload_ranges == 1 && upload_calls == (unsigned)(h >= 256 && k != 1));
            assert(device.dib_batches == before + (h >= 256 && k == 0));
            if (k == 1) {
                assert(!device.dirty && !device.written && device.texture_epoch == 12);
                assert(device.changed_start == ND2_SIZE && !device.changed_end);
            } else {
                assert(device.dirty && device.written == (h+1)*4*W && !device.texture_epoch);
                assert(device.changed_start == 4*W && device.changed_end == device.written);
            }
            for (unsigned i = 0; i < (h+2)*4*W; ++i) {
                uint8_t expected = 0x5c;
                if (k != 1 && i >= 4*W && i < (h+1)*4*W) {
                    unsigned pos = pad + i - 4*W;
                    unsigned page = ((pos / ND2_PAGE)*5 + k) % 8;
                    expected = ram[IMAGE + page*ND2_PAGE + pos%ND2_PAGE];
                }
                assert(((uint8_t *)device.pixels)[i] == expected);
            }
        }
    }
    assert(device.dib_batches == 4);
    device.track_gdi = false;
    nd2_destroy(&device);
    memset(ram, 0, sizeof ram);
    puts("GDI packed uploads: 20 cases with split pages, remaps, late rejection and serial fallback OK");
}

static void regions(void)
{
    uint32_t q[25] = {0x10000, 100 + 4*16, 16, 11, 1, SURFACE, 0, 0, 0, RECT, POINT,
                      0, BRUSH, 0, 0xcccc, 0, 0, 0, 0, 2, 4};
    const unsigned list = PACKET + 100;
    // Four islands with one-pixel horizontal and vertical gaps. A scroll
    // of just two pixels can copy a pixel from a *different* island. The
    // source image for every operation is the one before the first write.
    memcpy(ram + POINT, (int32_t[]){8, 8}, 8);
    unsigned cases = 0;
    for (unsigned op = 0; op < 16; ++op) {
        q[14] = op * 0x1111u;
        for (int dy = -8; dy <= 8; ++dy) for (int dx = -8; dx <= 8; ++dx) {
            int l = 8 + dx, t = 8 + dy;
            memcpy(ram + RECT, (int32_t[]){l, t, l+9, t+9}, 16);
            for (unsigned i = 0; i < 4; ++i) {
                unsigned k = (i*3 + cases) & 3;
                int a = k & 1 ? l+5 : INT32_MIN, b = k & 2 ? t+5 : INT32_MIN;
                int c = k & 1 ? INT32_MAX : l+4, d = k & 2 ? INT32_MAX : t+4;
                memcpy(ram + list + 16*i, (int32_t[]){a, b, c, d}, 16);
            }
            for (int y = 0; y < 26; ++y)
                for (int x = 0; x < 26; ++x)
                    pixels[640*y+x] = sample(x, y);
            draw(q, 1);
            for (int y = 0; y < 26; ++y) {
                for (int x = 0; x < 26; ++x) {
                    bool hit = x >= l && x < l+9 && x != l+4 && y >= t && y < t+9 && y != t+4;
                    uint32_t expected = sample(x, y);
                    if (hit) expected = truth(op, sample(x-dx, y-dy), expected);
                    assert(pixels[640*y+x] == expected);
                }
            }
            ++cases;
        }
    }
    assert(cases == 4624);
    q[1] = 132; q[20] = 2;
    q[3] = 9; q[14] = 0xcccc; q[15] = 1; q[16] = 2;
    memcpy(ram + RECT, (int32_t[]){-1, -2, 3, 1}, 16);
    memcpy(ram + list, (int32_t[]){-1, -2, 3, -1, 0, 0, 3, 1}, 32);
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    // Bitmap rows are on three separate pages in reverse order. Deny
    // the last visible row, then only the invisible row in the gap.
    uint32_t s[13] = {0, 0, 0, 0, 4, 3, 3*ND2_PAGE, IMAGE, IMAGE + 2*ND2_PAGE,
                      (uint32_t)-ND2_PAGE, 0, 6, 0};
    memcpy(ram + SURFACE, s, sizeof(s));
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 4; ++x) {
            store(IMAGE + (2-y)*ND2_PAGE + 4*x, sample(x, y));
            pixels[640*y+x] = 0;
        }
    device.dirty = false;
    blocked = IMAGE;
    draw(q, 3);
    assert(!pixels[0] && !device.dirty);
    blocked = IMAGE + ND2_PAGE;
    readonly = IMAGE;
    draw(q, 1);
    assert(device.dirty);
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 4; ++x)
            assert(pixels[640*y+x] == (y == 0 || (y == 2 && x) ? sample(x, y) : 0));
    blocked = readonly = UINT32_MAX;
    device.dirty = false;
    q[14] = 0x5555;
    device.regions = false;
    draw(q, 3);
    device.regions = true;
    --q[1];
    draw(q, 3);
    q[1] = 100 + 16*65;
    q[20] = 65;
    draw(q, 3);
    q[20] = 2;
    q[1] = 132;
    store(list + 20, -2); // Both include (1,0). Do not invert twice.
    draw(q, 3);
    assert(!device.dirty && pixels[0] == sample(0,0));
    // The header and first rectangle are readable, only the tail is missing.
    const unsigned request = 10*ND2_PAGE - 120;
    memcpy(ram + request, q, 100);
    memcpy(ram + request + 100, (int32_t[]){-1, -2, 3, -1, 0, 0, 3, 1}, 32);
    blocked = 10*ND2_PAGE;
    put(0x34, request);
    put(0x38, 16);
    assert(get(0x3c) == 2 && !device.dirty && pixels[0] == sample(0,0));
    blocked = UINT32_MAX;
    // The final rectangle would read off-screen. No partial scroll.
    q[3] = 11; q[14] = 0xcccc;
    memcpy(ram + list, ram + request + 100, 32);
    memcpy(ram + POINT, (int32_t[]){12, 478}, 8);
    draw(q, 3);
    assert(!device.dirty && pixels[0] == sample(0,0));
    q[14] = 0x5555;
    memcpy(ram + list, (int32_t[]){8, 8, 10, 10, -20, -20, -10, -10}, 32);
    draw(q, 1);
    assert(!device.dirty);
    q[1] = 100 + 64*16; q[20] = 64;
    q[15] = q[16] = 0;
    memcpy(ram + RECT, (int32_t[]){0, 0, 128, 1}, 16);
    for (int i = 0; i < 64; ++i) {
        memcpy(ram + list + 16*i, (int32_t[]){2*i, 0, 2*i+1, 1}, 16);
        pixels[2*i] = pixels[2*i+1] = i;
    }
    draw(q, 1);
    for (unsigned i = 0; i < 64; ++i)
        assert(pixels[2*i] == ~i && pixels[2*i+1] == i);
    puts("GDI regions: 4624 overlapping copies, gaps, reversed pages, 64 islands and fallback OK");
}

static void driver_bitmaps(void)
{
    // Windows 2000 NPDISP 0.4 uses a driver-owned STYPE_BITMAP for
    // CreateCompatibleBitmap. Its bytes can straddle virtual pages.
    enum { W = 8, H = 5, STEP = ND2_PAGE, BASE = IMAGE + STEP - 13 };
    uint32_t q[25] = {0x10000, 100, 16, 0x1a, SURFACE, 1, 0, 0, 0, RECT, POINT,
                       0, BRUSH, 0, 0xcccc};
    uint32_t b[13] = {42, 0, 0, 0, W, H, STEP * H, BASE, BASE, STEP, 0, 6, 0};
    memcpy(ram + SURFACE, b, sizeof b);
    memcpy(ram + RECT, (int32_t[]){0, 0, W, H}, 16);
    // Screen dimensions and stride are independent of the off-screen DDB.
    memcpy(ram + POINT, (int32_t[]){620, 400}, 8);
    uint32_t before[H][W];
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            pixels[(400+y)*640 + 620+x] = before[y][x] = sample(x, y);
    device.dirty = false;
    assert(!(get(0x28) & 0xe0000));
    draw(q, ND2_UNSUPPORTED);
    device.ddb = true;
    assert((get(0x28) & 0xe0000) == 0x20000);
    unsigned active = device.state.active;
    device.state.active = ND2_XRGB;
    assert(!(get(0x28) & 0x20000));
    draw(q, ND2_UNSUPPORTED);
    device.state.active = active;
    device.accelerate = false;
    assert(!(get(0x28) & 0x20000));
    device.accelerate = true;

    memset(ram + BASE - 1, 0xa5, STEP * H + 2);
    // Late failure must leave the first rectangle untouched. Include
    // read-only pages which are still valid when used as a source.
    readonly = IMAGE + H*STEP;
    draw(q, ND2_UNSUPPORTED);
    for (unsigned i = 0; i < STEP * H; ++i) assert(ram[BASE + i] == 0xa5);
    readonly = UINT32_MAX;
    draw(q, ND2_OK);
    assert(!device.dirty);
    for (int y = 0; y < H; ++y) {
        assert(!memcmp(ram + BASE + y*STEP, before[y], W*4));
        assert(ram[BASE + y*STEP - 1] == 0xa5 && ram[BASE + y*STEP + W*4] == 0xa5);
    }

    // A large bitmap uses a heap page table. Unmapped, clipped-out
    // rows must not be read or written.
    store(SURFACE + 20, 19);
    store(SURFACE + 24, 19 * STEP);
    memset(ram + BASE, 0x99, H * STEP);
    draw(q, ND2_OK);
    for (int y = 0; y < H; ++y)
        assert(!memcmp(ram + BASE + y*STEP, before[y], W*4));
    memcpy(ram + SURFACE, b, sizeof b);

    // Clips copy over each other's sources. Test both orders, both
    // supported SURFOBJ forms and every brush-independent ROP3.
    q[1] = 132; q[3] = 0x38; q[5] = SURFACE; q[19] = 2; q[20] = 2;
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    memcpy(ram + RECT, (int32_t[]){1, 1, W, H}, 16);
    for (int i = 0; i < 32; ++i) {
        int op = i & 15;
        const int32_t clips[][8] = {{1, 1, W, 3, 2, 3, W-1, H}, {2, 3, W-1, H, 1, 1, W, 3}};
        memcpy(ram + PACKET + 100, clips[i / 16], 32);
        for (int y = 0; y < H; ++y) memcpy(ram + BASE + y*STEP, before[y], W*4);
        q[14] = op * 0x1111;
        store(SURFACE + 48, op & 1 ? 3 : 0);
        draw(q, ND2_OK);
        assert(!device.dirty);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                bool hit = y >= 3 ? x >= 2 && x < W-1 : y > 0 && x > 0;
                uint32_t v = hit ? truth(op, before[y-1][x-1], before[y][x]) : before[y][x];
                assert(read32(BASE + y*STEP + x*4) == v);
            }
        }
    }
    q[14] = 0xcccc;
    for (int y = 0; y < H; ++y) memcpy(ram + BASE + y*STEP, before[y], W*4);
    // The second clip is now above the first. Let only the first succeed.
    readonly = IMAGE + STEP;
    draw(q, ND2_UNSUPPORTED);
    for (int y = 0; y < H; ++y)
        assert(!memcmp(ram + BASE + y*STEP, before[y], W*4));
    readonly = IMAGE + H*STEP;
    draw(q, ND2_UNSUPPORTED);
    for (int y = 0; y < H; ++y)
        assert(!memcmp(ram + BASE + y*STEP, before[y], W*4));
    q[1] = 100; q[3] = 0x29; q[4] = 1; q[19] = q[20] = 0;
    memcpy(ram + RECT, (int32_t[]){10, 80, 10+W, 80+H}, 16);
    draw(q, ND2_OK);
    assert(device.dirty);
    for (int y = 0; y < H; ++y)
        assert(!memcmp(pixels + (80+y)*640 + 10, before[y], W*4));
    readonly = UINT32_MAX;
    device.dirty = false;
    static const uint32_t bad[][2] = {
        {0, 0}, {4, 0}, {5, 0}, {6, STEP*H - 1}, {8, UINT32_MAX - W*4},
        {9, W*4 - 1}, {9, (uint32_t)-STEP}, {11, 5}, {12, 1}, {5, 0x200000}
    };
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        store(SURFACE + bad[i][0]*4, bad[i][1]);
        draw(q, ND2_UNSUPPORTED);
        memcpy(ram + SURFACE, b, sizeof b);
    }
    q[17] = 0xe000000;
    draw(q, ND2_UNSUPPORTED);
    q[17] = 0;
    for (unsigned i = 0; i < 5; ++i) {
        q[3] = (unsigned[]){0x2b, 0x39, 0x69, 0xa9, 0x129}[i];
        draw(q, ND2_UNSUPPORTED);
    }
    assert(!device.dirty);
    device.ddb = false;
    puts("NPDISP 0.4: RAM bitmaps, clipped self-copies, page boundaries and fallback OK");
}

// RAM and video-memory bitmaps can be present at the same time.
// OriginX is an allocation offset only on the explicitly tagged side.
static void offscreen_bitmaps(void)
{
    assert(nd2_create(&device, page, ram));
    assert(!nd2_expand_vram(&device));
    device.ddb = true;
    assert(nd2_expand_vram(&device) && !nd2_expand_vram(&device));
    pixels = device.pixels;
    assert(get(0x30) == ND2_APERTURE && (get(0x28) & 0xe0000) == 0x60000);
    put(24, 1);
    device.dirty = false;
    // DDB expansion alone must not grant bulk access to the texture heap.
    assert(!nd2_copy_forward(&device, ND2_BASE + ND2_SIZE, ram, 16));
    enum { W = 6, H = 4, STEP = ND2_PAGE, FIRST = ND2_DDB_FIRST, LAST = ND2_APERTURE - H*STEP };
    uint32_t q[25] = {0x10000, 100, 16, 0x78, SURFACE, SURFACE, 0, 0, 0, RECT, POINT,
                       0, BRUSH, 0, 0xcccc, FIRST};
    uint32_t b[13] = {42, 0, 0, 0, W, H, H*STEP, IMAGE, IMAGE, STEP, 0, 6, 0};
    memcpy(ram + SURFACE, b, sizeof b);
    memcpy(ram + RECT, (int32_t[]){0, 0, W, H}, 16);
    memcpy(ram + POINT, (int32_t[]){0, 0}, 8);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) store(IMAGE + y*STEP + x*4, sample(x, y));
    draw(q, ND2_OK);
    q[3] = 0xf8;
    q[15] = LAST;
    q[17] = FIRST;
    draw(q, ND2_OK);
    for (int y = 0; y < H; ++y) {
        assert(!memcmp(pixels + (FIRST + y*STEP)/4, ram + IMAGE + y*STEP, W*4));
        assert(!memcmp(pixels + (LAST + y*STEP)/4, ram + IMAGE + y*STEP, W*4));
    }
    assert(!device.dirty && !device.written);
    assert((device.vram->bits[(FIRST-ND2_SIZE)/STEP/64] & 15) == 15);
    assert((device.vram->bits[ND2_EXTRA_PAGES/64-1] >> 60) == 15);
    q[17] = LAST;
    // The second rectangle reads pixels overwritten by the first.
    q[1] = 132; q[19] = q[20] = 2;
    memcpy(ram + RECT, (int32_t[]){1, 1, W, H}, 16);
    memcpy(ram + PACKET + 100, (int32_t[]){1, 1, W, 2, 1, 2, W, H}, 32);
    for (unsigned op = 0; op < 16; ++op) {
        for (int y = 0; y < H; ++y) memcpy(pixels + (LAST + y*STEP)/4, ram + IMAGE + y*STEP, W*4);
        q[14] = op * 0x1111;
        draw(q, ND2_OK);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            uint32_t result = sample(x, y);
            if (x && y) result = truth(op, sample(x-1, y-1), result);
            assert(nd2_read(&device, ND2_BASE + LAST + y*STEP + 4*x, 4) == result);
        }
    }
    q[1] = 100; q[19] = q[20] = 0;
    q[14] = 0xcccc; q[17] = FIRST;
    memcpy(ram + RECT, (int32_t[]){0, 0, W, H}, 16);
    uint32_t *seen = pixels + LAST/4;
    *seen = 0xdeadbeef;
    for (unsigned i = 15; i <= 18; ++i) {
        uint32_t old = q[i];
        const uint32_t bad[] = {0, 1, FIRST-STEP, FIRST+1, LAST+STEP, ND2_APERTURE, 0xfffff000};
        for (unsigned j = 0; j < sizeof bad / sizeof *bad; ++j) {
            if (!(i & 1) && !bad[j]) continue;
            q[i] = bad[j];
            draw(q, ND2_UNSUPPORTED);
            assert(*seen == 0xdeadbeef);
        }
        q[i] = old;
    }
    // Neither the DDB bit nor the VRAM offset alone authorizes a
    // transfer. Invalid destination pitches must also leave VRAM intact.
    for (unsigned bit = 16; bit <= 128; bit *= 2) {
        q[3] ^= bit;
        draw(q, ND2_UNSUPPORTED);
        assert(*seen == 0xdeadbeef);
        q[3] ^= bit;
    }
    b[9] = STEP - 1;
    memcpy(ram + SURFACE, b, sizeof b);
    draw(q, ND2_UNSUPPORTED);
    assert(*seen == 0xdeadbeef);
    b[9] = STEP;
    memcpy(ram + SURFACE, b, sizeof b);
    // VRAM to RAM. A late write failure changes neither allocation.
    q[3] = 0xb8; q[15] = 0;
    memset(ram + IMAGE, 0x5a, H*STEP);
    readonly = IMAGE + (H-1)*STEP;
    draw(q, ND2_UNSUPPORTED);
    assert(read32(IMAGE) == 0x5a5a5a5a);
    readonly = UINT32_MAX;
    draw(q, ND2_OK);
    for (int y = 0; y < H; ++y) assert(!memcmp(ram + IMAGE + y*STEP, pixels + (FIRST + y*STEP)/4, W*4));
    // Video bitmap -> display -> another bitmap.
    q[3] = 0xa9; q[4] = 1;
    draw(q, ND2_OK);
    assert(device.dirty && pixels[0] == sample(0, 0));
    q[3] = 0x5a; q[4] = SURFACE; q[5] = 1; q[15] = LAST; q[17] = 0;
    draw(q, ND2_OK);
    assert(*seen == sample(0, 0));
    unsigned edge = ND2_BASE + ND2_SIZE - 1;
    nd2_write(&device, edge, 4, 0x2468ace0);
    assert(nd2_read(&device, edge, 4) == 0x2468ace0 && device.written == ND2_SIZE);
    assert(device.vram->bits[0] == 1);
    edge = ND2_BASE + ND2_APERTURE - 4;
    nd2_write(&device, edge, 4, 0x31415926);
    nd2_write(&device, edge + 1, 4, 0);
    assert(nd2_read(&device, edge, 4) == 0x31415926 && nd2_read(&device, edge + 1, 4) == UINT32_MAX);
    nd2_destroy(&device);
    puts("NPDISP 0.4: VRAM pages, mixed bitmap copies, overlapping clips and aperture bounds OK");
}

static void text(void)
{
    // Offsets follow the guest, independently of the host structs.
    // Packet, direct GLYPHPOS, glyph definition and bitmap each cross
    // a different guest page boundary.
    enum { POS = 8190, DEF = 12286, GLYPH = 16366, SECOND = 24558,
           BG = 0x3210fe, FG = 0x01abef, KEEP = 0x456789 };
    unsigned w, h;
    assert(nd2_geometry(&device, &w, &h) && w == 640 && h == 480);
    uint32_t q[39] = {0x10000, 220, 0x12, 1, 1, 3, (uint32_t)-2};
    q[9] = 2; q[10] = 2; q[11] = 156;
    int32_t regions[] = {-3, 2, 7, 15, 9, 3, 31, 25};
    memcpy(ram + PACKET + 156, regions, 32);
    const int32_t opaque[] = {-2, 2, 29, 22};
    memcpy(ram + RECT, opaque, 16);
    q[20] = RECT; q[26] = POS; q[28] = 0x0d0d; q[29] = 2;
    q[30] = FG; q[31] = BG; q[36] = 188; q[37] = 2; q[38] = 16;
    store(DEF, GLYPH); store(DEF+4, SECOND);
    // Two 13 x 11 glyphs with deliberately nonzero spare bits.
    unsigned checks = 0;
    for (int i = 0; i < 2; ++i) {
        unsigned base = i ? SECOND : GLYPH;
        int32_t shape[] = {-3, -5, 13, 11};
        memcpy(ram + base, shape, 16);
        for (unsigned j = 0; j < 22; ++j) ram[base+16+j] = (uint8_t)(j * 91 + i * 73 + 0xa5);
    }
    for (int direct = 0; direct < 2; ++direct) for (int clip = 0; clip < 3; ++clip)
    for (int bg = 0; bg < 2; ++bg) for (int dx = -14; dx <= 7; ++dx) {
        int32_t pos[] = {42, DEF, dx, 6, 9, DEF+4, dx+13, 13};
        memcpy(ram + (direct ? POS : PACKET + q[36]), pos, sizeof pos);
        q[9] = clip;
        memcpy(q+12, regions, 16);
        q[20] = bg ? RECT : 0;
        q[32] = direct;
        memcpy(ram + PACKET, q, sizeof q);
        for (unsigned i = 0; i < w*25; ++i) pixels[i] = KEEP;
        assert(command(0x12) == 1);
        for (int y = 0; y < 25; ++y) for (int x = 0; x < 35; ++x) {
            unsigned expected = KEEP;
            if (!clip || (x < 10 && y < 13) || (clip == 2 && x >= 12 && x < 34 && y >= 1 && y < 23)) {
                if (bg && x >= 1 && x < 32 && y < 20) expected = BG;
                int second = x >= dx+13;
                int u = x-dx-13*second, v = y+1-7*second;
                if (u >= 0 && u < 13 && v >= 0 && v < 11) {
                    unsigned bit = (unsigned)(v * 16 + u);
                    if (ram[(second ? SECOND : GLYPH)+16+bit/8] & (0x80 >> (bit%8))) expected = FG;
                }
            }
            assert(pixels[y*w+x] == expected);
            ++checks;
        }
    }
    assert(checks == 231000);
    // An inaccessible last glyph must not even clear the opaque box.
    for (unsigned i = 0; i < w*25; ++i) pixels[i] = KEEP;
    device.dirty = false;
    for (unsigned i = 1; i <= 6; ++i) {
        blocked = i * ND2_PAGE;
        if (i != 5) assert(command(0x12) != 1);
        assert(!device.dirty);
    }
    blocked = UINT32_MAX;
    const uint32_t invalid[][2] = {
        {1, 155}, {1, UINT32_MAX}, {3, 2}, {4, 0}, {9, 3}, {10, 65}, {11, 192},
        {19, 1}, {20, UINT32_MAX-3}, {26, 0}, {28, 7}, {29, 1}, {30, UINT32_MAX},
        {31, UINT32_MAX}, {32, 2}, {37, 257}, {38, 12}
    };
    for (unsigned i = 0; i < sizeof invalid/sizeof invalid[0]; ++i) {
        unsigned off = invalid[i][0];
        store(PACKET+4*off, invalid[i][1]);
        assert(command(0x12) != 1 && !device.dirty);
        store(PACKET+4*off, q[off]);
    }
    device.text = false;
    assert(get(0x28) == 0x1139f && command(0x12) == 3);
    device.text = true;
    for (unsigned i = 0; i < w*25; ++i) assert(pixels[i] == KEEP);
    store(SECOND+8, 257);
    assert(command(0x12) == 3 && !device.dirty);
    store(SECOND+8, 13);
    store(PACKET+20, INT32_MAX);
    store(PACKET+24, INT32_MIN);
    assert(command(0x12) == 1 && !device.dirty);

    // A 256-pixel-wide glyph uses 8192 bytes. Verify a missing
    // final page is handled before either of the first two pages
    // can change the display.
    enum { LARGE = 32768 - 17 };
    store(DEF, LARGE);
    memset(ram+LARGE, 0, 16);
    store(LARGE+8, 256); store(LARGE+12, 256);
    memset(ram+LARGE+16, 0, 8192);
    ram[LARGE+16] = 0x80;
    ram[LARGE+16+8191] = 1;
    store(POS+8, 0); store(POS+12, 0);
    q[5] = q[6] = q[9] = q[20] = 0;
    q[29] = q[37] = 1;
    memcpy(ram+PACKET, q, sizeof q);
    blocked = 36864;
    assert(command(0x12) != 1 && !device.dirty && pixels[0] == KEEP);
    blocked = UINT32_MAX;
    assert(command(0x12) == 1 && device.dirty && pixels[0] == FG &&
           pixels[1] == KEEP && pixels[255*w+255] == FG);
    puts("Text: 231000 samples, direct and inline glyphs, clip lists, opaque and fallback OK");
}

static void pointer(void)
{
    enum { SET = 1, MOVE = 2, HIDE = 3, CLEAR = 4, ALPHA = 5, W = 640 };
    const uint32_t bg = 0x50204060;
    uint32_t q[8] = {0x10000, 52, 0x16, SET, 3, 1, 32, 20};
    uint16_t shape[6] = {3, 1, 16, 2, 2, 0x101};
    uint8_t mono[] = {0xc0, 0, 0xff, 0xff, 0x50, 0, 0, 0};
    memcpy(ram+PACKET, q, sizeof q);
    memcpy(ram+PACKET+32, shape, 12);
    memcpy(ram+PACKET+44, mono, 8);
    for (int i = 0; i < 5; ++i) nd2_write(&device, ND2_BASE+4*i, 4, bg);
    device.pointer = false;
    assert(get(0x28) == 0x3df && command(0x16) == 3);
    device.pointer = true;
    assert(command(0x16) == 1 && device.shape && nd2_pointer_size(&device.cursor) == 8);
    const uint32_t *out = nd2_scanout(&device);
    assert(out && out != pixels && out[0] == bg && out[1] == (bg ^ 0xffffff) &&
           out[2] == 0x50000000 && out[3] == 0x50ffffff && out[W] == pixels[W]);
    for (int i = 0; i < 5; ++i) assert(nd2_read(&device, ND2_BASE+4*i, 4) == bg);
    device.resized = device.dirty = false;
    assert(nd2_scanout(&device) == out && !device.dirty);
    q[1] = 32; q[3] = MOVE;
    memcpy(ram+PACKET, q, sizeof q);
    assert(command(0x16) == 1 && !device.dirty);
    nd2_write(&device, ND2_BASE+3, 2, 0x5512);
    nd2_write(&device, ND2_BASE+4*W*30, 4, 0x102030);
    assert(nd2_scanout(&device)[1] == (pixels[1] ^ 0xffffff) && out[W*30] == 0x102030);
    // Clip left and top near the screen origin.
    q[4] = 1; q[5] = 0;
    memcpy(ram+PACKET, q, sizeof q);
    assert(command(0x16) == 1 && !memcmp(nd2_scanout(&device), pixels, W*480*4));
    q[4] = W-1; q[5] = 479;
    memcpy(ram+PACKET, q, sizeof q);
    assert(command(0x16) == 1 && nd2_scanout(&device)[478*W+W-1] == 0xffffff);
    store(PACKET+12, HIDE);
    assert(command(0x16) == 1 && !memcmp(nd2_scanout(&device), pixels, W*480*4));
    // Premultiplied BGRA: transparent, half coverage and opaque.
    q[1] = 56; q[3] = ALPHA; q[4] = 2; q[5] = 0; q[7] = 24;
    memcpy(ram+PACKET, q, sizeof q);
    memcpy(ram+PACKET+32, (uint16_t[]){0,0,3,1,12,0x2000}, 12);
    memcpy(ram+PACKET+44, (uint32_t[]){0,0x80400802,0xff112233}, 12);
    assert(command(0x16) == 1);
    out = nd2_scanout(&device);
    assert(out[2] == bg && out[3] == 0x50502832 && out[4] == 0x50112233);
    // Invalid or truncated replacement: leave both old shape and view intact.
    device.dirty = false;
    store(PACKET+36, 3 + (2u << 16));
    assert(command(0x16) != 1 && !device.dirty && nd2_scanout(&device)[4] == 0x50112233);
    q[1] = 44 + 64*64*4; q[7] = q[1]-32;
    memcpy(ram+PACKET, q, sizeof q);
    memcpy(ram+PACKET+32, (uint16_t[]){0,0,64,64,256,0x2000}, 12);
    blocked = 20480;
    assert(command(0x16) == 2 && !device.dirty && nd2_scanout(&device)[4] == 0x50112233);
    blocked = UINT32_MAX;
    for (unsigned bits = 24; bits <= 32; bits += 8) {
        q[1] = 44+2+2*bits; q[3] = SET; q[7] = q[1]-32;
        memcpy(ram+PACKET, q, sizeof q);
        memcpy(ram+PACKET+32, (uint16_t[]){0,0,16,1,2,(uint16_t)((bits<<8)|1)}, 12);
        memset(ram+PACKET+44, 0, 2+2*bits);
        ram[PACKET+44] = 0x80;
        store(PACKET+46, 0x10203);
        store(PACKET+46+bits/8, 0x123456);
        assert(command(0x16) == 1);
        out = nd2_scanout(&device);
        assert(out[2] == (bg ^ 0x10203) && out[3] == 0x50123456);
    }
    // A 17-pixel row consumes 4 mask bytes and 52 BGR bytes. Fill
    // the padding too, so a tightly packed row would give a wrong colour.
    q[1] = 44 + 2 * (4 + 52); q[7] = q[1] - 32;
    memcpy(ram+PACKET, q, sizeof q);
    memcpy(ram+PACKET+32, (uint16_t[]){0,0,17,2,4,0x1801}, 12);
    memset(ram+PACKET+44, 0, q[1] - 44);
    ram[PACKET+52+51] = 0x9a;
    store(PACKET+52+52, 0x781234);
    store(PACKET+52+52+48, 0xabcd42);
    assert(command(0x16) == 1);
    out = nd2_scanout(&device);
    assert((out[W+2] & 0xffffff) == 0x781234 && (out[W+18] & 0xffffff) == 0xabcd42);
    assert(out[W+19] == pixels[W+19]);
    store(PACKET+4, q[1] - 1);
    assert(command(0x16) == 2 && (nd2_scanout(&device)[W+18] & 0xffffff) == 0xabcd42);
    q[1] = 32; q[3] = CLEAR;
    memcpy(ram+PACKET, q, sizeof q);
    assert(command(0x16) == 1 && !device.shape && nd2_scanout(&device) == pixels);
    puts("NPDISP pointer: masks, colour, alpha, clipping, unaligned updates and clean VRAM OK");
}

// Round a signed rational in screen space, independently of the direction
// of traversal. Exact half pixels belong to the row above / column at left.
static int line_sample(int numerator, int denominator)
{
    int lo = numerator / denominator - (numerator % denominator < 0);
    return lo + (2 * (numerator - lo * denominator) > denominator);
}

static void clipped_lines(void)
{
    enum { W = 640, COLOR = 0x62755a };
    uint32_t q[47] = {0x10000, 188, 0x12, 4, 9, 2, 3};
    uint32_t want[20 * W];
    q[16] = SURFACE; q[17] = BRUSH; q[32] = 0x0d0d; q[33] = COLOR;
    q[9] = 2; q[10] = 2; q[11] = 156;
    const int32_t regions[8] = {1, 0, 8, 15, 12, 3, 22, 17};
    memcpy(&q[39], regions, sizeof regions);
    for (int dx = -36; dx <= 36; ++dx) for (int dy = -36; dy <= 36; ++dy) {
        int x = 13 - dx / 2, y = 10 - dy / 2;
        int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
        q[28] = x - 2; q[29] = y - 3;
        q[30] = x - 2 + dx; q[31] = y - 3 + dy;
        bool visible = false;
        memset(want, 0, sizeof want);
        for (int i = 0; i < steps; ++i) {
            int u = line_sample(x * steps + dx * i, steps);
            int v = line_sample(y * steps + dy * i, steps);
            if ((u >= 3 && u < 10 && v >= 3 && v < 18) ||
                (u >= 14 && u < 24 && v >= 6 && v < 20)) {
                want[v * W + u] = COLOR;
                visible = true;
            }
        }
        memset(pixels, 0, sizeof want);
        memcpy(ram + PACKET, q, sizeof q);
        device.dirty = false;
        assert(command(0x12) == 1 && device.dirty == visible);
        assert(!memcmp(want, pixels, sizeof want));
    }
    // The visible interval is tiny even with a two-billion-pixel span.
    for (int dir = -1; dir <= 1; dir += 2) {
        q[28] = -1000000000 * dir; q[29] = -500000000 * dir;
        q[30] = 1000000000 * dir; q[31] = 500000000 * dir;
        memset(want, 0, sizeof want);
        for (int x = 3; x < 24; ++x) if (x < 10 || x >= 14)
            want[(x / 2 + 2) * W + x] = COLOR;
        memset(pixels, 0, sizeof want);
        memcpy(ram + PACKET, q, sizeof q);
        device.dirty = false;
        assert(command(0x12) == 1 && device.dirty);
        assert(!memcmp(want, pixels, sizeof want));
    }
    // Standard NPDISP packets carry the NT5 mix directly. No GPU or
    // private feature bit is needed. Include X in the bitwise result.
    assert(!device.gpu);
    const int32_t spans[][4] = {
        {-1000000000, -500000000, 1000000000, 500000000},
        {INT32_MIN, 7, INT32_MAX, 7}, {5, INT32_MAX, 5, INT32_MIN}
    };
    for (unsigned axis = 0; axis < 3; ++axis) {
        memcpy(q+28, spans[axis], sizeof spans[axis]);
        for (unsigned m = 1; m <= 16; ++m) {
            bool needs_pen = m != 1 && m != 6 && m != 11 && m != 16;
            q[17] = needs_pen ? BRUSH : 0;
            q[32] = m * 257;
            for (unsigned i = 0; i < 20 * W; ++i)
                want[i] = pixels[i] = i * 0x1234567bu;
            for (int y = 3; y < 20; ++y) for (int x = 3; x < 24; ++x) {
                if (!((x < 10 && y < 18) || (x >= 14 && y >= 6))) continue;
                if (axis == 0 ? y != x/2 + 2 : axis == 1 ? y != 10 : x != 7) continue;
                int pos = y * W + x;
                for (unsigned k = 0; k < 32; ++k) {
                    unsigned bit = (2 * ((COLOR >> k) & 1)) | ((pixels[pos] >> k) & 1);
                    if ((((m-1) >> bit) ^ (pixels[pos] >> k)) & 1) want[pos] ^= 1u << k;
                }
            }
            memcpy(ram + PACKET, q, sizeof q);
            device.dirty = false;
            assert(command(0x12) == 1 && device.dirty == (m != 11));
            assert(!memcmp(want, pixels, sizeof want));
            if (needs_pen) {
                store(PACKET+17*4, 0);
                device.dirty = false;
                assert(command(0x12) == ND2_UNSUPPORTED && !device.dirty);
                assert(!memcmp(want, pixels, sizeof want));
            }
        }
    }
    const uint32_t bad[] = {0, 0x1111, 0x0d07, 0x0d, 0x1000d0d};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        store(PACKET+17*4, BRUSH);
        store(PACKET+32*4, bad[i]);
        device.dirty = false;
        assert(command(0x12) == ND2_UNSUPPORTED && !device.dirty);
        assert(!memcmp(want, pixels, sizeof want));
    }
    puts("GDI lines: 5,329 spans, two clips, ties, long endpoints, 16 NT5 mixes and invalid packets OK");
}

static void lines(void)
{
    enum { W = 640, COLOR = 0x672b75 };
    uint32_t q[39] = {0x10000, 156, 0x12, 4, 9, 2, 3};
    q[16] = SURFACE; q[17] = BRUSH; q[32] = 0x0d0d; q[33] = COLOR;
    q[9] = 1; q[12] = 1; q[13] = 0; q[14] = 17; q[15] = 15;
    for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy)
        for (int len = 0; len <= 14; ++len) {
            memset(pixels, 0, 20 * W * 4);
            int x = 9, y = 11;
            q[28] = x - 2; q[29] = y - 3;
            q[30] = x - 2 + len*dx; q[31] = y - 3 + len*dy;
            memcpy(ram + PACKET, q, sizeof q);
            assert(command(0x12) == 1);
            for (int i = 0; i < len && (dx || dy); ++i, x += dx, y += dy) {
                if (x < 3 || y < 3 || x >= 19 || y >= 18) continue;
                assert(pixels[y*W+x] == COLOR);
                pixels[y*W+x] = 0;
            }
            for (int i = 0; i < 20 * W; ++i) assert(!pixels[i]);
        }
    // Host work stays bounded by the visible clip even for extreme endpoints.
    q[28] = INT32_MIN; q[30] = INT32_MAX; q[31] = q[29];
    memcpy(ram + PACKET, q, sizeof q);
    assert(command(0x12) == 1);
    for (int x = 0; x < W; ++x)
        assert(pixels[11*W+x] == (x >= 3 && x < 19 ? COLOR : 0));
    device.dirty = false;
    store(PACKET+31*4, q[29]+1);
    assert(command(0x12) == 3 && !device.dirty);
    puts("GDI lines: eight directions, excluded endpoint, zero, extreme clipping and fallback OK");
}

static unsigned golden_mix(uint32_t a, uint32_t b, unsigned mix, unsigned inv)
{
    unsigned value = 0;
    for (int i = 3; i >= 0; --i) {
        unsigned total = (a >> (8 * i) & 255) * mix + (b >> (8 * i) & 255) * inv;
        unsigned channel = total / 255 + (total % 255 >= 128);
        value = (value << 8) | (channel > 255 ? 255 : channel);
    }
    return value;
}

static void effects(void)
{
    enum { W = 640, BG = 0x57891d, KEY = 0x5f3351 };
    uint32_t q[39] = {0x10000, 156, 0x12, 8, 9};
    q[16] = SURFACE; q[18] = TARGET; q[19] = POINT;
    q[28] = 2; q[29] = 1;
    uint32_t v[] = {0, 0, 0x0700b900, 0xca00, 223, 125, 0xad000400, 0x6100};
    memcpy(ram + TARGET, v, sizeof v);
    store(POINT, 0); store(POINT + 4, 1);
    memcpy(ram + PACKET, q, sizeof q);
    device.effects = false;
    assert(!(get(0x28) & 0x100) && command(0x12) == 3);
    device.effects = true;
    for (int i = 0; i < 130*W; ++i) pixels[i] = BG;
    assert(command(0x12) == 1);
    for (unsigned x = 0; x < 223; ++x) {
        unsigned r = (185 * 223 - x * 181) / 223, g = 7 + x * 166 / 223;
        unsigned b = (202 * 223 - x * 105) / 223;
        assert(pixels[124*W+x] == ((r << 16) | (g << 8) | b));
    }
    assert(pixels[125*W] == BG && pixels[223] == BG);
    // At 25/125 of the vertical ramp, Windows gives blue=180, not
    // the 181 obtained by rounding a single rational expression.
    q[30] = 1; q[9] = 1;
    q[12] = 3; q[13] = 8; q[14] = 8; q[15] = 125;
    memcpy(ram + PACKET, q, sizeof q);
    assert(command(0x12) == 1 && (pixels[25*W+3] & 255) == 180);
    assert(pixels[25*W+2] == pixels[2] && pixels[25*W+8] == pixels[8]);
    device.dirty = false;
    store(POINT+4, 2);
    assert(command(0x12) == 3 && !device.dirty);
    store(POINT+4, 1);
    store(TARGET+20, UINT32_MAX);
    assert(command(0x12) == 3 && !device.dirty);
    // A bottom-up image crossing guest pages, a nonzero surface origin and
    // two disjoint clips. Validate all 256 alpha values and the X channel.
    q[1] = 188; q[3] = 7; q[5] = 2; q[6] = 3;
    q[9] = 2; q[10] = 2; q[11] = 156;
    q[17] = SURFACE; q[19] = RECT; q[20] = RECT+16; q[21] = BRUSH;
    q[28] = q[29] = q[30] = 0;
    memcpy(ram + PACKET, q, sizeof q);
    memcpy(ram + RECT, (int[]){0,0,256,6,0,0,256,6},32);
    memcpy(ram + PACKET + 156, (int[]){0,0,256,4,0,5,256,6},32);
    uint32_t surface[13] = {0,0,0,0,256,6,6144,IMAGE,IMAGE + 5120,(uint32_t)-1024,1,6,0};
    memcpy(ram + SURFACE, surface, sizeof surface);
    for (unsigned k = 0; k < 6*256; ++k) {
        unsigned a = k & 255;
        store(IMAGE + 4*k, (a << 24) | ((a/2) << 16) | ((a/3) << 8) | ((a+k/256)/6));
    }
    for (unsigned a = 0; a <= 256; ++a) {
        bool per_pixel = a == 256;
        store(BRUSH, per_pixel ? 0x01ff0000 : a << 16);
        for (int i = 0; i < 10*W; ++i) pixels[i] = BG;
        assert(command(0x12) == 1);
        for (unsigned y = 0; y < 6; ++y) for (unsigned x = 0; x < 256; ++x) {
            uint32_t s = read32(IMAGE + (5-y)*1024 + 4*x);
            unsigned expected = golden_mix(s, BG, per_pixel ? 255 : a, 255-(per_pixel ? x : a));
            assert(pixels[(y+3)*W+x+2] == (y == 4 ? BG : expected));
        }
    }
    for (int i = 0; i < 10*W; ++i) pixels[i] = BG;
    device.dirty = false;
    blocked = IMAGE;  // last rows of the bottom-up source
    assert(command(0x12) == 3 && !device.dirty);
    blocked = UINT32_MAX;
    store(BRUSH, 0x017f0000);
    assert(command(0x12) == 3 && !device.dirty);
    for (int i = 0; i < 10*W; ++i) assert(pixels[i] == BG);
    q[3] = 6; q[28] = KEY;
    store(IMAGE+5120, 0x805f3351);
    store(IMAGE+5124, 0x80010203);
    memcpy(ram + PACKET, q, sizeof q);
    assert(command(0x12) == 1 && pixels[3*W+2] == BG && pixels[3*W+3] == 0x010203);
    // Overlap must use one snapshot across both clip bands.
    for (int y = 0; y < 10; ++y) for (int x = 0; x < W; ++x) pixels[y*W+x] = y*W+x;
    store(PACKET+16, 11);
    assert(command(0x12) == 1);
    for (unsigned y = 0; y < 6; ++y) for (unsigned x = 0; x < 256; ++x) {
        unsigned pos = (y+3)*W+x+2;
        assert(pixels[pos] == (y == 4 ? pos : y*W+x));
    }
    puts("GDI effects: clipped ramps, 394752 alpha samples, colour key, overlap and fallback OK");
}

static void scaling(void)
{
    enum { W = 640, H = 480, BG = 0x946032 };
    uint32_t q[39] = {0x10000, 156, 0x12, 3, 9};
    q[16] = q[17] = SURFACE; q[22] = RECT; q[23] = RECT+16;
    q[28] = 3; q[29] = 0xcccc;
    memcpy(ram + PACKET, q, sizeof q);
    uint32_t surface[13] = {0,0,0,0,256,6,6144,IMAGE,IMAGE+5120,(uint32_t)-1024,1,6,0};
    memcpy(ram + SURFACE, surface, sizeof surface);
    for (unsigned k = 0; k < 256*6; ++k) store(IMAGE + 4*k, 0x370000 + k);
    int r[] = {0,0,237,1,0,0,142,1};
    memcpy(ram + RECT, r, sizeof r);
    device.scale = false;
    assert(!(get(0x28) & 0x80) && command(0x12) == 3);
    device.scale = true;
    unsigned comparisons = 0;
    // Compare the incremental sampler with independent integer division.
    // Include ties, 1:1, single-column images and last-column sampling.
    for (unsigned sw = 1; sw <= 256; ++sw) {
        store(RECT+24, sw);
        for (unsigned dw = 1; dw <= 257; ++dw) {
            store(RECT+8, dw);
            pixels[dw] = BG;
            assert(command(0x12) == 1 && pixels[dw] == BG);
            for (unsigned x = 0; x < dw; ++x)
                assert(pixels[x] == 0x370500 + (2*x+1)*sw / (2*dw));
            comparisons += dw;
        }
    }
    // Negative origin, a very large stretch, both axes clipped at the
    // monitor edge, negative source pitch, and a split destination.
    q[3] = 2; q[1] = 188; q[5] = q[6] = (uint32_t)-1000;
    q[9] = 2; q[10] = 2; q[11] = 156;
    memcpy(ram + PACKET, q, sizeof q);
    memcpy(ram + RECT, (int[]){-15000,-15000,17768,17768,1,0,256,6},32);
    memcpy(ram + PACKET+156, (int[]){998,998,1135,1498,1145,1100,1680,1480},32);
    for (unsigned i = 0; i < W*H; ++i) pixels[i] = BG;
    assert(command(0x12) == 1);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned sx = 1 + (2*(x+16000)+1)*255/65536;
        unsigned sy = (2*(y+16000)+1)*6/65536;
        unsigned value = (x < 135 || (x >= 145 && y >= 100)) ? 0x370000 + (5-sy)*256 + sx : BG;
        assert(pixels[y*W+x] == value);
    }
    // No partial result on inaccessible last row or unsupported packets.
    bool tracking = device.track_gdi;
    device.track_gdi = true;
    device.dirty = false;
    pixels[0] = BG;
    blocked = IMAGE;
    assert(command(0x12) == 3 && pixels[0] == BG && !device.dirty);
    blocked = UINT32_MAX;
    static const unsigned bad[][2] = {
        {4,1}, {4,13}, {16,0}, {17,0}, {18,1}, {20,1}, {28,4}, {28,0}
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        unsigned off = bad[i][0];
        store(PACKET+off*4, bad[i][1]);
        assert(command(0x12) == 3 && !device.dirty);
        store(PACKET+off*4, q[off]);
    }
    // Positive mixed extents still require Windows for both reductions.
    store(RECT+8,(uint32_t)-14800);
    for (unsigned mode = 1; mode <= 2; ++mode) {
        store(PACKET+112,mode);
        assert(command(0x12) == 3 && !device.dirty);
    }
    store(RECT+8,17768); store(PACKET+112,3);
    store(PACKET+12, 3); store(PACKET+116, 0x6666);
    assert(command(0x12) == 3 && !device.dirty);
    store(PACKET+116, 0xcccc);
    store(RECT+8, INT32_MAX); store(RECT, INT32_MIN);
    assert(command(0x12) == 3 && !device.dirty);
    store(PACKET+92, 0xfffffffcu);
    assert(command(0x12) == 2 && !device.dirty);

    assert(device.scale_limits.snapshot == 1 && device.scale_limits.extent == 1);
    assert(device.scale_limits.xlate == 1 && device.scale_limits.surface == 1);
    assert(device.scale_limits.source == 1 && device.scale_limits.mask == 1);
    assert(device.scale_limits.adjustment == 1 && device.scale_limits.rop == 1);
    assert(device.scale_limits.blackonwhite == 1 && device.scale_limits.whiteonblack == 1);
    assert(device.scale_limits.halftone == 1 && device.scale_limits.other == 1);
    device.track_gdi = false;
    store(PACKET+92,RECT+16);
    store(RECT,0); store(RECT+8,127); store(PACKET+28*4, 1);
    assert(command(0x12) == 3 && !device.dirty && device.scale_limits.blackonwhite == 1);
    device.track_gdi = tracking;

    // The first band overwrites input needed by the second.
    q[4] = 11; q[5] = q[6] = 0; q[7] = q[8] = 1;
    memcpy(ram + PACKET, q, sizeof q);
    memcpy(ram + RECT, (int[]){1,3,32,18,0,0,16,8},32);
    memcpy(ram + PACKET+156, (int[]){1,3,32,9,1,9,32,18},32);
    for (unsigned i = 0; i < W*19; ++i) pixels[i] = i;
    assert(command(0x12) == 1);
    for (unsigned y = 0; y < 15; ++y) for (unsigned x = 0; x < 31; ++x) {
        unsigned sx = 1 + (2*x+1)*16/62, sy = 1 + (2*y+1)*8/30;
        assert(pixels[(3+y)*W+1+x] == sy*W + sx);
    }
    printf("GDI scale: %u samples, 32K clipping, negative pitch, overlap and fallback OK\n", comparisons);
}

static void indexed_scaling(void)
{
    enum { W = 640, BG = 0x123456, PAL = 14*ND2_PAGE-97, XLATE = 12*ND2_PAGE-9 };
    uint32_t q[39] = {0x10000,156,0x12,2,1};
    q[16] = q[17] = SURFACE; q[19] = XLATE; q[22] = RECT; q[23] = RECT+16;
    q[29] = 0xcccc;
    uint32_t b[13] = {0,0,0,0,237,7,0,IMAGE,IMAGE,0,1,0,0};
    uint32_t t[5] = {0,2,0,0,PAL};
    unsigned samples = 0;
    for (unsigned fmt = 1; fmt <= 3; ++fmt) {
        unsigned bits = fmt == 1 ? 1 : fmt == 2 ? 4 : 8;
        unsigned pitch = ((237*bits + 31)/32)*4;
        b[6] = pitch*7; b[11] = fmt;
        t[3] = 1u << bits;
        memcpy(ram+XLATE, t, sizeof t);
        for (unsigned i = 0; i < t[3]; ++i) store(PAL+4*i, i*0x1b275d+0x935);
        // Construct independently, setting one MSB-first bit at a time.
        for (unsigned y = 0; y < 7; ++y) {
            memset(ram+IMAGE+pitch*y, 0, pitch);
            for (unsigned x = 0; x < 237; ++x) {
                unsigned value = x*97+y*171+31;
                for (unsigned i = 0; i < bits; ++i) {
                    unsigned off = (x+1)*bits-1-i;
                    if ((value >> i)&1) ram[IMAGE+pitch*y+off/8] |= 0x80 >> (off%8);
                }
            }
        }
        for (unsigned back = 0; back < 2; ++back) {
            b[8] = IMAGE+back*pitch*6; b[9] = back ? -pitch : pitch;
            memcpy(ram+SURFACE,b,sizeof b);
            for (unsigned left = 0; left < 8; ++left)
                for (unsigned mode = 1; mode <= 3; ++mode) {
                    unsigned dw = mode == 3 ? 109 : 274;
                    q[3] = back ? 3 : 2; q[28] = mode;
                    memcpy(ram+PACKET,q,sizeof q);
                    memcpy(ram+RECT,(int[]){-5,0,(int)dw-5,11,(int)left,1,237,6},32);
                    pixels[dw-5] = BG;
                    assert(command(0x12) == 1 && pixels[dw-5] == BG);
                    for (unsigned y = 0; y < 11; ++y) for (unsigned x = 0; x < dw-5; ++x) {
                        unsigned sx = left + (2*x+11)*(237-left)/(2*dw);
                        unsigned sy = 1 + (2*y+1)*5/22;
                        unsigned index = (sx*97+(back ? 6-sy : sy)*171+31) & (t[3]-1);
                        assert(pixels[W*y+x] == index*0x1b275d+0x935);
                        ++samples;
                    }
                }
        }
    }
    // Check the two-page row limit, partial final row, and full table.
    // The last row of a bottom-up source is read from the lowest page.
    b[4] = 8192; b[5] = 2; b[6] = 16384; b[8] = IMAGE+8192; b[9] = (uint32_t)-8192;
    memcpy(ram+SURFACE,b,sizeof b);
    memcpy(ram+RECT,(int[]){0,0,64,2,0,0,8192,2},32);
    for (unsigned i = 0; i < b[6]; ++i) ram[IMAGE+i] = i/64;
    assert(command(0x12) == 1);
    for (unsigned x = 0; x < 64; ++x) {
        assert(pixels[x] == (2*x+129)*0x1b275d+0x935);
        assert(pixels[x+W] == (2*x+1)*0x1b275d+0x935);
    }
    device.dirty = false;
    pixels[0] = pixels[W+63] = BG;
    const unsigned pages[] = {14*ND2_PAGE, 12*ND2_PAGE, IMAGE, IMAGE+ND2_PAGE};
    for (unsigned i = 0; i < sizeof pages / sizeof pages[0]; ++i) {
        blocked = pages[i];
        assert(command(0x12) == 3 && !device.dirty && pixels[0] == BG && pixels[W+63] == BG);
    }
    blocked = UINT32_MAX;
    const unsigned invalid[][2] = {
        {XLATE+4,0}, {XLATE+4,3}, {XLATE+4,6}, {XLATE+12,255}, {XLATE+12,257},
        {XLATE+16,0}, {XLATE+16,UINT32_MAX-64}, {SURFACE+36,8191}, {SURFACE+44,4},
        {SURFACE+48,1}, {SURFACE+32,UINT32_MAX}, {RECT+16,UINT32_MAX}, {RECT+28,3},
        {PACKET+16,3}, {PACKET+112,1}, {PACKET+112,2}, {PACKET+116,0x6666}
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        unsigned a = invalid[i][0], saved;
        memcpy(&saved,ram+a,4);
        store(a,invalid[i][1]);
        assert(command(0x12) == 3 && !device.dirty && pixels[0] == BG && pixels[W+63] == BG);
        store(a,saved);
    }
    printf("GDI indexed: %u packed samples, tables, both pitches and atomic fallback OK\n",samples+128);
}

static void forward_copy(void)
{
    uint8_t data[ND2_PAGE], *p = (uint8_t *)device.pixels;
    for (unsigned i = 0; i < sizeof(data); ++i) data[i] = i * 17 + (i >> 6);
    memset(p, 0, ND2_PAGE);
    device.written = device.changed_end = 0;
    device.changed_start = ND2_SIZE;
    device.dirty = false;
    assert(!nd2_copy_forward(&device, ND2_CONTROL, data, 4));
    assert(!nd2_copy_forward(&device, ND2_BASE - 4, data, 4));
    assert(!nd2_copy_forward(&device, ND2_BASE + ND2_SIZE, data, 4));
    assert(!nd2_copy_forward(&device, ND2_BASE + ND2_PAGE - 4, data, 8));
    assert(!nd2_copy_forward(&device, ND2_BASE, NULL, 4));
    assert(!nd2_copy_forward(&device, ND2_BASE, data, 0));
    device.texture_epoch = 11;
    assert(!nd2_copy_forward(&device, ND2_BASE, data, 15));
    assert(!nd2_copy_forward(&device, ND2_BASE + 1, data, 16));
    assert(!device.dirty && !device.written && device.changed_start == ND2_SIZE);
    assert(device.texture_epoch == 11);
    assert(nd2_copy_forward(&device, ND2_BASE, data, ND2_PAGE));
    assert(!device.texture_epoch);
    assert(!nd2_copy_forward(&device, ND2_BASE + 4, p, 16));
    assert(!memcmp(data, p, ND2_PAGE));
    assert(nd2_copy_forward(&device, ND2_BASE, p + 4, 16));
    assert(!memcmp(p, data + 4, 16) && !memcmp(p + 16, data + 16, ND2_PAGE - 16));
    for (unsigned n = 1; n <= 4; n *= 2) {
        device.texture_epoch = 17;
        nd2_write(&device, ND2_BASE + ND2_SIZE - n, n, 0x12345678);
        assert(!device.texture_epoch);
    }
    assert(nd2_copy_forward(&device, ND2_BASE + ND2_SIZE - 4, data, 4));
    assert(device.dirty && device.written == ND2_SIZE && device.changed_start == 0 &&
           device.changed_end == ND2_SIZE && !memcmp(p + ND2_SIZE - 4, data, 4));
}

static void rgb565(void)
{
    const unsigned widths[] = {640,800,1024}, heights[] = {480,600,768};
    assert(get(ND2_HAS_565) == ND2_RGB565);
    uint32_t *output = device.output;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned w = widths[i], h = heights[i], back = ND2_DD_END - w*h*2;
        put(0x18, 2);
        put(8, w); put(12, h); put(16, 16); put(20, w*2+4);
        put(0x18, ND2_RGB565);
        assert(!device.state.active);
        put(20, w*2);
        put(0x18, 1);
        assert(!device.state.active);
        device.output = NULL;
        put(0x18, ND2_RGB565);
        assert(!device.state.active && !get(ND2_HAS_565));
        device.output = output;
        put(0x18, ND2_RGB565);
        assert(get(16) == 16 && get(20) == w*2 && get(0x28) == 11 && !get(ND2_SCAN));
        assert(command(0x10) == 3 && command(0x12) == 3 && command(0x16) == 3);
        // Uncommitted writes cannot affect the live screen.
        put(8, 1); put(12, 1); put(16, 32); put(20, 4);
        assert(get(8) == w && get(12) == h && get(16) == 16 && get(20) == w*2);
        for (unsigned p = 0; p < 65536; ++p) nd2_write(&device, ND2_BASE+2*p, 2, p);
        assert(nd2_scanout(&device) == output);
        for (unsigned p = 0; p < 65536; ++p) {
            unsigned r = p >> 11, g = p >> 5 & 63, b = p & 31;
            assert(output[p] == (((r << 3 | r >> 2) << 16) |
                                ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2)));
        }
        device.dirty = device.resized = false;
        nd2_write(&device, ND2_BASE+back, 2, 0x07e0);
        nd2_write(&device, ND2_BASE+back+w*h*2-2, 2, 0xf800);
        assert(nd2_scanout(&device)[0] == 0);
        device.dirty = false;
        put(ND2_SCAN, 4); put(ND2_SCAN, back+4); put(ND2_SCAN, back-1);
        nd2_write(&device, ND2_CONTROL+ND2_SCAN+2, 2, 64);
        assert(!device.dirty && !get(ND2_SCAN));
        put(ND2_SCAN, back);
        assert(device.dirty && !device.resized && get(ND2_SCAN) == back);
        assert(nd2_scanout(&device)[0] == 0x00ff00 && output[w*h-1] == 0xff0000);
        device.dirty = false;
        nd2_write(&device, ND2_BASE+back+w*h*2-1, 1, 0);
        assert(nd2_scanout(&device)[w*h-1] == 0);
        put(ND2_SCAN, 0);
        assert(nd2_scanout(&device)[1] == 8);
    }
    put(8, 1152); put(12, 864); put(16, 16); put(20, 2304);
    put(0x18, ND2_RGB565);
    assert(get(8) == 1024);
    put(16, 32); put(20, 4608); put(0x18, 1);
    assert(get(8) == 1152 && get(16) == 32 && nd2_scanout(&device) == pixels);
    put(ND2_SCAN, 3u << 20);
    assert(!get(ND2_SCAN));
    puts("NPDISP RS: 3 RGB565 modes, 65536 colours, dirty bytes and bounded page flips OK");
}

static unsigned rectangle(ND2Rect q)
{
    memcpy(ram + PACKET, &q, sizeof q);
    return command(ND2_RECT);
}

// Same split request and completion registers as the two-write path.
static unsigned submit_rect(ND2Rect q)
{
    memcpy(ram + PACKET, &q, sizeof q);
    put(0x34, 0);
    put(ND2_RECT_SUBMIT, PACKET);
    assert(get(0x34) == PACKET);
    return get(0x3c);
}

static unsigned events[4];
static void observe(ND2 *d, unsigned kind, uint32_t base)
{
    assert(d == &device && kind < 4);
    assert(kind != ND2_DISPLAY_FLIP || d->scan_base == base);
    assert(kind != ND2_DISPLAY_COPY || base == ND2_DD_FIRST);
    events[kind]++;
}

// Independent floating-point reference. The source and destination
// have different strides with guard pixels on all four sides.
static unsigned reference_texel(const uint8_t *p, unsigned bytes)
{
    unsigned color = 0;
    memcpy(&color, p, bytes);
    return color;
}

static void dd_stretch(unsigned bits, unsigned version)
{
    unsigned yuv = nd2_rect_yuv(version) ? version : 0;
    bool opaque = version == ND2_RECT_OPAQUE || version == ND2_RECT_OPAQUE_TEXTURE;
    enum { IN = 84, OUT = 88, SIZE = 16 * OUT };
    unsigned bytes = bits / 8;
    uint8_t *heap = (uint8_t *)pixels + ND2_DD_FIRST;
    uint8_t src[IN*16], expected[SIZE];
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = (uint8_t)(i * 37 + i/3);
    // BT.601 golden pairs in Y0, U, Y1, V order, then opaque ARGB.
    // Include studio black and white, primaries, headroom and clipping.
    static const uint32_t pairs[][6] = {
        {16, 128, 235, 128, 0xff000000u, 0xffffffffu},
        {81, 90, 145, 240, 0xffff0000u, 0xffff4a4au},
        {145, 54, 41, 34, 0xff00ff01u, 0xff008600u},
        {41, 240, 210, 110, 0xff0000ffu, 0xffc5c5ffu},
        {0, 128, 255, 128, 0xff000000u, 0xffffffffu},
        {32, 65, 200, 169, 0xff540a00u, 0xffffcd57u},
        {233, 66, 117, 219, 0xffffcb80u, 0xffff4400u},
        {127, 201, 101, 32, 0xff00b3ffu, 0xff0094f6u},
        {112, 0, 163, 255, 0xffff3b00u, 0xffff7600u},
        {7, 255, 251, 0, 0xff002cf6u, 0xff45ffffu}
    };
    uint8_t decoded[IN*16] = {0};
    if (yuv) {
        assert(!device.gpu);
        device.gpu = calloc(1, ND2_GPU_BYTES);
        assert(device.gpu && nd2_features4(get(ND2_GPU_FEATURES4), ND2_YUV_BLIT));
        for (unsigned y = 0; y < 16; ++y) for (unsigned x = 0; x < 10; ++x) {
            const uint32_t *pair = pairs[(x + 3*y) % 10];
            for (unsigned i = 0; i < 4; ++i)
                src[IN*y + x*4 + i] = (uint8_t)pair[i ^ (yuv == ND2_RECT_UYVY)];
            memcpy(decoded + IN*y + x*8, pair+4, 8);
        }
    }
    memcpy(heap, src, sizeof src);
    ND2Rect q = {ND2_RECT_VERSION, sizeof q, ND2_RECT_PROBE, bits, 0, 0, 0,
                 {ND2_DD_FIRST+sizeof src, OUT, 20, 16, 3, 1}, {ND2_DD_FIRST, IN, 19, 16, 2, 3}};
    device.texture_epoch = 123;
    assert(rectangle(q) == ND2_OK && device.texture_epoch == 123 && !device.dirty);
    if (opaque) {
        assert(bits == 32 && !device.gpu && !nd2_features6(get(ND2_GPU_FEATURES6), ND2_OPAQUE_BLIT));
        device.gpu = calloc(1, ND2_GPU_BYTES);
        assert(device.gpu && nd2_features6(get(ND2_GPU_FEATURES6), ND2_OPAQUE_BLIT));
        q.version = version;
    }
    if (yuv) {
        device.yuy2_blits = device.uyvy_blits = device.yuv_linear = 0;
        q.version = yuv;
        q.source.width = 20;
        q.source.x = 3; // The first sampled pixel shares chroma with the pixel outside the crop.
    }
    unsigned refbits = yuv ? 32 : bits, step = refbits/8;
    const unsigned sizes[] = {1,2,3,5,8,12};
    for (unsigned i = 0; i < 6; ++i) for (unsigned j = 0; j < 6; ++j)
    for (unsigned a = 0; a < 6; ++a) for (unsigned b = 0; b < 6; ++b)
    for (unsigned linear = 0; linear < 2; ++linear) {
        unsigned w = sizes[i], h = sizes[j];
        q.width = sizes[a];
        q.height = sizes[b];
        q.operation = linear ? ND2_RECT_LINEAR : ND2_RECT_POINT;
        q.color = w | (h << 16);
        memset(expected, 0x5a, sizeof expected);
        memset(heap + sizeof src, 0x5a, SIZE);
        for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x) {
            double u = (x+.5)*w/q.width, v = (y+.5)*h/q.height;
            const uint8_t *origin = (yuv ? decoded : src) + 3*IN + q.source.x*step;
            unsigned value = 0;
            if (!linear) value = reference_texel(origin + (unsigned)v*IN + (unsigned)u*step, step);
            else {
                u = u < .5 ? 0 : u > w-.5 ? w-1 : u-.5;
                v = v < .5 ? 0 : v > h-.5 ? h-1 : v-.5;
                unsigned left = (unsigned)u, top = (unsigned)v;
                u -= left;
                v -= top;
                for (unsigned shift = 0; shift < refbits;) {
                    unsigned n = refbits == 32 ? 8 : shift == 5 ? 6 : 5;
                    double result = 0;
                    for (unsigned k = 0; k < 4; ++k) {
                        unsigned dx = k&1, dy = k>>1;
                        const uint8_t *p = origin + (top+dy)*IN + (left+dx)*step;
                        unsigned channel = (reference_texel(p,step) >> shift) & ((1u << n)-1);
                        result += channel * (dx ? u : 1-u) * (dy ? v : 1-v);
                    }
                    value |= (unsigned)(result+.50000001) << shift;
                    shift += n;
                }
            }
            if (yuv && bits == 16)
                value = ((value >> 19) & 31)*2048 + ((value >> 10) & 63)*32 + ((value >> 3) & 31);
            if (opaque) value |= 0xff000000u;
            memcpy(expected+(y+1)*OUT+(x+3)*bytes, &value, bytes);
        }
        assert(rectangle(q) == ND2_OK && !device.dirty && !device.texture_epoch);
        assert(!memcmp(heap, src, sizeof src) && !memcmp(heap+sizeof src, expected, SIZE));
        if (opaque && !linear && w == q.width && h == q.height) {
            memset(heap + sizeof src, 0x5a, SIZE);
            ND2Rect copy = q;
            copy.operation = ND2_RECT_COPY;
            copy.color = 0;
            assert(rectangle(copy) == ND2_OK && !device.dirty);
            assert(!memcmp(heap, src, sizeof src) && !memcmp(heap+sizeof src, expected, SIZE));
        }
    }
    device.texture_epoch = 7;
#define BAD_SCALE(field, bad) do { ND2Rect r = q; r.field = bad; assert(rectangle(r) == ND2_INVALID); } while (0)
    BAD_SCALE(color, 0); BAD_SCALE(color, 3u << 16); BAD_SCALE(color, 1);
    BAD_SCALE(color, UINT32_MAX); BAD_SCALE(color, (1u << 16) | 18);
    BAD_SCALE(color, (14u << 16) | 1); BAD_SCALE(source.base, ND2_DD_END-4);
    BAD_SCALE(target.base, ND2_DD_FIRST); BAD_SCALE(target.base, ND2_DD_FIRST+4);
    BAD_SCALE(target.x, UINT32_MAX); BAD_SCALE(source.pitch, 1); BAD_SCALE(width, UINT32_MAX);
    if (yuv) {
        BAD_SCALE(version, yuv ^ 1); BAD_SCALE(operation, ND2_RECT_FILL); BAD_SCALE(operation, ND2_RECT_COPY);
        BAD_SCALE(source.base, 0); BAD_SCALE(source.width, 19); BAD_SCALE(source.pitch, 36);
        device.scan_base = q.source.base;
        assert(rectangle(q) == ND2_INVALID);
        device.scan_base = 0;
        free(device.gpu);
        device.gpu = NULL;
        assert(rectangle(q) == ND2_INVALID);
        assert(device.yuy2_blits == (yuv == ND2_RECT_YUY2 ? 2592u : 0u));
        assert(device.uyvy_blits == (yuv == ND2_RECT_UYVY ? 2592u : 0u) && device.yuv_linear == 1296);
        printf("YUV %.4s: 2592 scaled crops, padding and %u-bit conversion OK\n", (char *)&yuv, bits);
    }
    if (opaque) {
        BAD_SCALE(operation, ND2_RECT_FILL); BAD_SCALE(operation, ND2_RECT_PROBE);
        BAD_SCALE(bits, 16); BAD_SCALE(bits, 64);
        q.operation = ND2_RECT_COPY;
        BAD_SCALE(source.base, q.target.base);
        BAD_SCALE(source.base, q.target.base + 4);
        free(device.gpu);
        device.gpu = NULL;
        assert(rectangle(q) == ND2_INVALID);
    }
#undef BAD_SCALE
    assert(device.texture_epoch == 7 && !memcmp(heap, src, sizeof src) &&
           !memcmp(heap+sizeof src, expected, SIZE));
}

// Two rows of signed values. Use raw bits so the reference never relies
// on the converter being exercised. Row padding may not change.
static void fp_rectangles(void)
{
    enum { A = ND2_DD_FIRST + 4096, B = A + 1024, row = 80 };
    ND2Rect q = {ND2_RECT_FLOAT, sizeof q, ND2_RECT_LINEAR, 32, 1, 1, 2 | (2<<16),
                 {B, row, 4, 4, 1, 1}, {A, row, 4, 4, 0, 0}};
    assert(!device.gpu && rectangle(q) == ND2_INVALID);
    assert(!nd2_features6(get(ND2_GPU_FEATURES6), ND2_UNORM_TARGETS));
    assert(!nd2_features6(get(ND2_GPU_FEATURES6), ND2_VERTEX_CXV8U8));
    assert(get(ND2_GPU_FEATURES7) == 0 && !nd2_features7(0xffffffffu, ND2_DEPTH_TEXTURES));
    assert(!nd2_features7(ND2_FEATURE_TAG6 | ND2_DEPTH_TEXTURES, ND2_DEPTH_TEXTURES));
    assert(!get(ND2_GPU_FEATURES8));
    assert(!get(ND2_GPU_FEATURES9));
    assert(!nd2_features9(0xffffffffu, ND2_OFFSCREEN_565_MS));
    assert(!nd2_features9(ND2_FEATURE_TAG8 | 0xffff, ND2_OFFSCREEN_565_MS));
    assert(!nd2_features9(ND2_FEATURE_TAG9, ND2_OFFSCREEN_565_MS));
    assert(!nd2_features8(0xffffffffu, ND2_D24FS8_MS));
    assert(!nd2_features8(ND2_FEATURE_TAG7 | 0xffff, ND2_D24FS8_MS));
    assert(!nd2_features8(ND2_FEATURE_TAG8, ND2_D24FS8_MS));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | ND2_D24FS8_MS, ND2_D32));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | ND2_D32, ND2_D32_SHADOW));
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    static const unsigned f16[] = {0xb800,0x3e00,0x3a00,0x3400};
    static const unsigned f32[] = {0xbf000000,0x3fc00000,0x3f400000,0x3e800000};
    uint8_t *src = (uint8_t *)pixels + A, *dst = (uint8_t *)pixels + B;
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_OFFSCREEN_565));
    assert(!nd2_features9(ND2_FEATURE_TAG9 | ND2_OFFSCREEN_565_MS, ND2_GLIDE_EYE_FOG));
    assert(!nd2_features9(0xffffffffu, ND2_GLIDE_EYE_FOG));
    assert(nd2_features9(get(ND2_GPU_FEATURES9), ND2_GLIDE_EYE_FOG));
    assert(!nd2_features9(ND2_FEATURE_TAG9 | 15u, ND2_MRT_SRGB));
    assert(!nd2_features9(0xffffffffu, ND2_MRT_SRGB));
    assert(nd2_features9(get(ND2_GPU_FEATURES9), ND2_MRT_SRGB));
    assert(!nd2_features9(ND2_FEATURE_TAG9 | 31u, ND2_GDI_OVAL_MIX));
    assert(!nd2_features9(0xffffffffu, ND2_GDI_OVAL_MIX));
    assert(nd2_features9(get(ND2_GPU_FEATURES9), ND2_GDI_OVAL_MIX));
    assert(!nd2_features9(get(ND2_GPU_FEATURES9), ND2_OFFSCREEN_565_MS));
    device.gpu_capacity = 4;
    assert(nd2_features9(get(ND2_GPU_FEATURES9), ND2_OFFSCREEN_565_MS));
    device.gpu_capacity = 0;
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 0x7fff, ND2_OFFSCREEN_565));
    // Offscreen R5G6B5 uses texture ID 1 even on a 32-bit desktop.
    // Average 2 x 2 primaries at native precision, rounding half up.
    ND2Rect rgb = q;
    rgb.bits = 1;
    const uint16_t colors[] = {0xf800, 0x07e0, 0x001f, 0xffff};
    memcpy(src, colors, 4);
    memcpy(src+row, colors+2, 4);
    memset(dst, 0x8a, 4*row);
    assert(rectangle(rgb) == ND2_OK);
    uint16_t result;
    memcpy(&result, dst+row+2, 2);
    assert(result == 0x8410 && dst[row+1] == 0x8a && dst[row+4] == 0x8a);
    rgb.operation = ND2_RECT_FILL;
    rgb.color = 0x10817ff9;
    assert(rectangle(rgb) == ND2_OK);
    memcpy(&result, dst+row+2, 2);
    assert(result == 0x83ff && dst[row+1] == 0x8a && dst[row+4] == 0x8a);
    rgb.operation = ND2_RECT_COPY;
    rgb.source.x = 1;
    assert(rectangle(rgb) == ND2_OK);
    memcpy(&result, dst+row+2, 2);
    assert(result == 0x07e0 && dst[row+1] == 0x8a && dst[row+4] == 0x8a);
    rgb.target.pitch = 4;
    assert(rectangle(rgb) == ND2_INVALID);
    for (unsigned i = 0; i < 6; ++i) {
        unsigned size = i < 3 ? 2 : 4, bytes = size << (i%3);
        const unsigned *data = size == 2 ? f16 : f32;
        q.bits = 32 + i;
        q.operation = ND2_RECT_LINEAR;
        q.color = 2 | (2<<16);
        q.width = q.height = 1;
        memset(dst,0x8a,4*row);
        for (unsigned n = 0; n < 4; ++n)
            for (unsigned k = 0; k < bytes; k += size)
                memcpy(src + (n/2)*row + (n%2)*bytes+k, data+n, size);
        assert(rectangle(q) == ND2_OK);
        unsigned half = i < 3 ? 0x3800 : 0x3f000000;
        for (unsigned k = 0; k < bytes; k += size) assert(!memcmp(dst+row+bytes+k,&half,size));
        assert(dst[row+bytes-1] == 0x8a && dst[row+bytes*2] == 0x8a);
        q.operation = ND2_RECT_POINT;
        assert(rectangle(q) == ND2_OK && !memcmp(dst+row+bytes,data+3,size));
        q.operation = ND2_RECT_COPY;
        q.width = q.height = 2;
        assert(rectangle(q) == ND2_OK);
        for (unsigned y = 0; y < 2; ++y)
            assert(!memcmp(dst+(y+1)*row+bytes,src+y*row,2*bytes));
        q.operation = ND2_RECT_FILL;
        q.color = 0x00ff00ff;
        assert(rectangle(q) == ND2_OK);
        for (unsigned k = 0; k < bytes; k += size) {
            unsigned one = (k/size)%2 ? 0 : i < 3 ? 0x3c00 : 0x3f800000;
            assert(!memcmp(dst+row+bytes+k,&one,size));
        }
        ND2Rect bad = q;
        bad.target.base = 0;
        assert(rectangle(bad) == ND2_INVALID);
        bad = q;
        bad.target.pitch = 4*bytes - 4;
        assert(rectangle(bad) == ND2_INVALID);
        bad = q;
        bad.bits = 38;
        assert(rectangle(bad) == ND2_INVALID);
        assert(!device.dirty);
        device.scan_base = B;
        assert(rectangle(q) == ND2_INVALID);
        device.scan_base = A;
        bad = q;
        bad.operation = ND2_RECT_COPY;
        assert(rectangle(bad) == ND2_INVALID);
        device.scan_base = 0;
    }
    // Wire codes 28..31 cover both 10:10:10:2 layouts, G16R16 and
    // A16B16G16R16. Test the native words, including their low bits.
    assert(nd2_features6(get(ND2_GPU_FEATURES6), ND2_UNORM_TARGETS));
    assert(nd2_features6(get(ND2_GPU_FEATURES6), ND2_VERTEX_CXV8U8));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_DEPTH_TEXTURES | ND2_D15S1));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 63, ND2_D15S1));
    for (unsigned f = 28; f <= 31; ++f) {
        unsigned n = f == 31 ? 8 : 4;
        const uint32_t mixed[4][2] = {
            {0x80000000u | (513u << 20) | (257u << 10) | 127u},
            {0x4090ff01u},
            {0x80000000u | (127u << 20) | (257u << 10) | 513u},
            {0x4090ff01u, 0x80017ffdu}
        };
        const uint32_t expected[4][2] = {
            {0x40000000u | (257u << 20) | (129u << 10) | 64u},
            {0x20487f81u},
            {0x40000000u | (64u << 20) | (129u << 10) | 257u},
            {0x20487f81u, 0x40013fffu}
        };
        q.bits = f;
        q.width = q.height = 1;
        q.color = 2 | (2<<16);
        q.version = ND2_RECT_FLOAT;
        memset(dst, 0x8a, 4*row);
        memset(src, 0, 4*row);
        memcpy(src, mixed[f-28], n);
        memcpy(src+row+n, mixed[f-28], n);
        q.operation = ND2_RECT_LINEAR;
        assert(rectangle(q) == ND2_OK && !memcmp(dst+row+n, expected[f-28], n));
        q.operation = ND2_RECT_POINT;
        q.version = ND2_RECT_FLOAT_TEXTURE;
        assert(rectangle(q) == ND2_OK && !memcmp(dst+row+n, mixed[f-28], n));
        q.operation = ND2_RECT_COPY;
        assert(rectangle(q) == ND2_OK && !memcmp(dst+row+n, mixed[f-28], n));
        q.operation = ND2_RECT_FILL;
        q.color = 0xa58b3d09;
        assert(rectangle(q) == ND2_INVALID);
        q.version = ND2_RECT_FLOAT;
        const uint32_t fill[4][2] = {
            {0x80000000u | (36u << 20) | (245u << 10) | 558u},
            {0x3d3d8b8bu},
            {0x80000000u | (558u << 20) | (245u << 10) | 36u},
            {0x3d3d8b8bu, 0xa5a50909u}
        };
        assert(rectangle(q) == ND2_OK && !memcmp(dst+row+n, fill[f-28], n));
        assert(dst[row+n-1] == 0x8a && dst[row+n*2] == 0x8a);
        ND2Rect bad = q;
        bad.target.pitch = 4*n - 4;
        assert(rectangle(bad) == ND2_INVALID);
        bad = q;
        bad.bits = 27;
        assert(rectangle(bad) == ND2_INVALID);
    }
    free(device.gpu);
    device.gpu = NULL;
}

static void depth_rectangles(void)
{
    enum { A = ND2_DD_FIRST + 16384, B = A + 8192, W = 12, H = 7, SIZE = 4096 };
    ND2Rect q = {ND2_RECT_DEPTH, sizeof q, ND2_RECT_COPY, 16, W, H, 1,
                 {B, 64, W, H, 0, 0}, {A, 60, W, H, 0, 0}};
    assert(!device.gpu && rectangle(q) == ND2_INVALID);
    device.gpu = calloc(9, ND2_GPU_BYTES);
    assert(device.gpu && nd2_features5(get(ND2_GPU_FEATURES5), ND2_DEPTH_COPY));
    uint8_t *src = (uint8_t *)pixels + A, *dst = (uint8_t *)pixels + B;
    uint8_t original[SIZE], expected[SIZE];
    for (unsigned i = 0; i < SIZE; ++i) original[i] = (uint8_t)(i*19 + i/47);
    memcpy(src, original, SIZE);
    q.color = 9;
    assert(rectangle(q) == ND2_INVALID && !device.gpu_capacity);
    device.gpu_capacity = 9;
    assert(rectangle(q) == ND2_INVALID);
    device.banks9 = calloc(1, sizeof *device.banks9);
    assert(device.banks9);
    for (unsigned k = 0; k < 2; ++k) {
        uint8_t *data = device.banks9->data[k];
        for (unsigned i = 0; i < SIZE; ++i) data[A+i] = original[i] ^ (41+k);
    }
    const unsigned counts[] = {1, 2, 4, 9};
    for (unsigned bits = 16; bits <= 32; bits += 16)
        for (unsigned i = 0; i < sizeof counts / sizeof *counts; ++i)
            for (unsigned padding = 0; padding < 4; ++padding) {
                unsigned n = counts[i], width = W*(bits/8);
                q.bits = bits;
                q.color = n;
                q.source.pitch = width + (padding & 1 ? 12 : 0);
                q.target.pitch = width + (padding & 2 ? 4 : 0);
                device.written = 0;
                device.texture_epoch = 7;
                memset(dst, 0x6d, SIZE);
                memset(expected, 0x6d, SIZE);
                unsigned rows = H*(n == 9 ? 3 : n);
                for (unsigned k = 0; k < 2; ++k) memset(device.banks9->data[k]+B, 0x6d, SIZE);
                for (unsigned y = 0; y < rows; ++y)
                    memcpy(expected + y*q.target.pitch, original + y*q.source.pitch, width);
                assert(rectangle(q) == ND2_OK && !device.dirty && !device.texture_epoch);
                assert(device.written == B + (rows-1)*q.target.pitch + width);
                for (unsigned k = 0; k < 2; ++k) {
                    uint8_t *data = device.banks9->data[k];
                    for (unsigned j = 0; j < SIZE; ++j) {
                        int copied = n == 9 && j / q.target.pitch < rows && j % q.target.pitch < width;
                        assert(data[B+j] == (copied ? expected[j] ^ (41+k) : 0x6d));
                    }
                }
                assert(!memcmp(dst, expected, SIZE) && !memcmp(src, original, SIZE));
            }

    // A bad last plane must not even change the first row.
    memset(dst, 0x81, SIZE);
    memset(expected, 0x81, SIZE);
    device.texture_epoch = 7;
    device.written = 0;
#define BAD_DEPTH(field, value) do { ND2Rect bad = q; bad.field = (value); \
        assert(rectangle(bad) == ND2_INVALID); } while (0)
    BAD_DEPTH(operation, ND2_RECT_FILL); BAD_DEPTH(operation, ND2_RECT_LINEAR);
    BAD_DEPTH(operation, ND2_RECT_PROBE); BAD_DEPTH(bits, 24); BAD_DEPTH(bits, 0);
    BAD_DEPTH(color, 0); BAD_DEPTH(color, 3); BAD_DEPTH(color, ~0u);
    BAD_DEPTH(width, W-1); BAD_DEPTH(height, H-1);
    BAD_DEPTH(target.x, 1); BAD_DEPTH(source.y, 1);
    BAD_DEPTH(target.width, W+1); BAD_DEPTH(source.height, H+1);
    BAD_DEPTH(target.base, 0); BAD_DEPTH(source.base, 0);
    BAD_DEPTH(source.base, B); BAD_DEPTH(target.base, A + 2*H*q.source.pitch);
    BAD_DEPTH(target.pitch, 4); BAD_DEPTH(source.pitch, 4097);
    BAD_DEPTH(target.base, ND2_DD_END - 2*H*q.target.pitch);
    BAD_DEPTH(target.base, ND2_DD_END - 3*H*q.target.pitch + 4);
    BAD_DEPTH(source.base, ND2_DD_END - 3*H*q.source.pitch + 4);
    BAD_DEPTH(target.base, A + 3*H*q.source.pitch - 4);
    device.scan_base = B + 2*H*q.target.pitch;
    assert(rectangle(q) == ND2_INVALID);
    device.scan_base = A + 2*H*q.source.pitch;
    BAD_DEPTH(target.base, ND2_DD_END - 4*H*q.target.pitch);
    device.scan_base = 0;
#undef BAD_DEPTH
    assert(device.texture_epoch == 7 && !device.written && !device.dirty);
    assert(!memcmp(dst, expected, SIZE) && !memcmp(src, original, SIZE));
    unsigned active = device.state.active;
    device.state.active = ND2_XRGB;
    q.version = ND2_RECT_VERSION;
    q.operation = ND2_RECT_COPY | ND2_RECT_PAIR9;
    q.width = q.height = 3;
    q.target.x = q.target.y = 1;
    q.source.x = q.source.y = 2;
    assert(rectangle(q) == ND2_OK);
    for (unsigned k = 0; k < 2; ++k) {
        uint8_t *data = device.banks9->data[k];
        for (unsigned y = 0; y < 3; ++y)
            assert(!memcmp(data+B+(y+1)*q.target.pitch+4, data+A+(y+2)*q.source.pitch+8, 12));
    }
    q.operation = ND2_RECT_FILL | ND2_RECT_PAIR9;
    assert(rectangle(q) == ND2_INVALID);
    q.operation |= ND2_RECT_REPEAT9;
    assert(rectangle(q) == ND2_INVALID);
    q.operation = ND2_RECT_FILL | ND2_RECT_REPEAT9;
    q.color = 0xab3038dc;
    assert(rectangle(q) == ND2_OK);
    for (unsigned k = 0; k < 2; ++k) {
        uint8_t *data = device.banks9->data[k];
        for (unsigned y = 0; y < 3; ++y)
            assert(!memcmp(data+B+(y+1)*q.target.pitch+4, dst+(y+1)*q.target.pitch+4, 12));
    }
    q.target.base = 0;
    assert(rectangle(q) == ND2_INVALID);
    // A 9x R5G6B5 attachment in XRGB mode uses three independent
    // banks. A paired copy preserves differences, a fill broadcasts.
    ND2Rect rgb = {ND2_RECT_FLOAT, sizeof rgb, ND2_RECT_COPY | ND2_RECT_PAIR9, 1, 3, 3, 0,
                   {B, 64, W, H, 1, 1}, {A, 60, W, H, 2, 2}};
    for (unsigned bank = 0; bank < 3; ++bank) {
        uint8_t *page = bank ? device.banks9->data[bank-1] : (uint8_t *)pixels;
        memset(page+B, 0xdd, SIZE);
        for (unsigned i = 0; i < SIZE; ++i) page[A+i] = original[i] ^ (bank*31);
    }
    assert(rectangle(rgb) == ND2_OK);
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (pass) {
            rgb.operation = ND2_RECT_FILL | ND2_RECT_REPEAT9;
            rgb.color = 0x10817ff9;
            assert(rectangle(rgb) == ND2_OK);
        }
        for (unsigned bank = 0; bank < 3; ++bank) {
            const uint8_t *page = bank ? device.banks9->data[bank-1] : (uint8_t *)pixels;
            memset(expected, 0xdd, SIZE);
            for (unsigned y = 0; y < 3; ++y) {
                uint8_t *out = expected + (y+1)*64 + 2;
                if (pass) memcpy(out, (uint16_t[]){0x83ff, 0x83ff, 0x83ff}, 6);
                else memcpy(out, page+A+(y+2)*60+4, 6);
            }
            assert(!memcmp(page+B, expected, SIZE));
        }
        ND2Rect bad = rgb;
        bad.bits = 32;
        assert(rectangle(bad) == ND2_INVALID);
        bad = rgb;
        bad.operation |= ND2_RECT_PAIR9 | ND2_RECT_REPEAT9;
        assert(rectangle(bad) == ND2_INVALID);
        device.state.active = ND2_RGB565;
        assert(rectangle(rgb) == ND2_INVALID);
        device.state.active = ND2_XRGB;
    }
    rgb.version = ND2_RECT_FLOAT_TEXTURE;
    rgb.operation = ND2_RECT_COPY | ND2_RECT_PAIR9;
    assert(rectangle(rgb) == ND2_INVALID);
    rgb.operation = ND2_RECT_COPY | ND2_RECT_REPEAT9;
    assert(rectangle(rgb) == ND2_OK);
    for (unsigned k = 0; k < 2; ++k) assert(!memcmp(device.banks9->data[k]+B, dst, SIZE));
    // A 2K scaled blit needs all 2048 horizontal taps. Four white
    // neighbours also exercise the largest rounded accumulation.
    enum { SIDE = 2048, BASE = 16 << 20 };
    q = (ND2Rect){ND2_RECT_VERSION, sizeof q, ND2_RECT_LINEAR, 32, SIDE, SIDE, 2 | (2u << 16),
                  {BASE, 4*SIDE, SIDE, SIDE, 0, 0}, {A, 8, 2, 2, 0, 0}};
    memset(src, 255, 16);
    pixels[BASE/4 - 1] = pixels[BASE/4 + SIDE*SIDE] = 0x11223344;
    assert(rectangle(q) == ND2_OK);
    for (unsigned i = 0; i < SIDE*SIDE; ++i) assert(pixels[BASE/4 + i] == UINT32_MAX);
    assert(pixels[BASE/4 - 1] == 0x11223344 && pixels[BASE/4 + SIDE*SIDE] == 0x11223344);
    q.height = q.target.height = 1;
    q.operation = ND2_RECT_FILL | ND2_RECT_REPEAT9;
    assert(rectangle(q) == ND2_INVALID);
    q.version = ND2_RECT_DEPTH;
    q.operation = ND2_RECT_COPY;
    q.source = q.target;
    q.source.base = A;
    q.color = 2;
    assert(rectangle(q) == ND2_INVALID);
    q.color = 1;
    assert(rectangle(q) == ND2_OK);
    device.state.active = active;
    free(device.banks9);
    device.banks9 = NULL;
    device.gpu_capacity = 0;
    free(device.gpu);
    device.gpu = NULL;
}

// Texture inputs can exceed the largest scanout in either direction.
// The destination and the legacy rectangle protocol keep their limits.
static void texture_rectangles(unsigned bits)
{
    enum { A = ND2_DD_FIRST + 131072, B = ND2_DD_FIRST + 32768, SIZE = 256 };
    unsigned bytes = bits/8;
    ND2Rect q = {ND2_RECT_TEXTURE, sizeof q, ND2_RECT_POINT, bits, 2, 1, 4096 | (1<<16),
                 {B, 32, 4, 3, 1, 1}, {A, 4096*bytes, 4096, 3, 0, 2}};
    assert(!device.gpu && rectangle(q) == ND2_INVALID);
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    uint8_t *src = (uint8_t *)pixels + A, *dst = (uint8_t *)pixels + B;
    uint8_t expected[SIZE];
    for (unsigned i = 0; i < 3*4096*bytes; ++i) src[i] = (uint8_t)(i*17 + i/241);
    memset(dst, 0x45, SIZE);
    memset(expected, 0x45, SIZE);
    memcpy(expected+32+bytes, src+(8192+1024)*bytes, bytes);
    memcpy(expected+32+2*bytes, src+(8192+3072)*bytes, bytes);
    assert(rectangle(q) == ND2_OK && !memcmp(dst, expected, SIZE));
    q.source = (ND2Plane){A, 3*bytes, 3, 4096, 1, 4095};
    q.operation = ND2_RECT_COPY;
    memcpy(expected+32+bytes, src+(3*4095+1)*bytes, 2*bytes);
    assert(rectangle(q) == ND2_OK && !memcmp(dst, expected, SIZE));
    q.operation = ND2_RECT_LINEAR;
    q.color = 2 | (1<<16);
    q.width = 4;
    q.target.x = 0;
    assert(rectangle(q) == ND2_OK);
    assert(!memcmp(dst+32, src+(3*4095+1)*bytes, bytes));
    assert(!memcmp(dst+32+3*bytes, src+(3*4095+2)*bytes, bytes));

    q.version = ND2_RECT_OPAQUE_TEXTURE;
    assert(rectangle(q) == (bits == 32 ? ND2_OK : ND2_INVALID));
    if (bits == 32) {
        assert(dst[35] == 255 && dst[47] == 255);
        assert(!memcmp(dst+32, src+(3*4095+1)*bytes, 3));
        assert(!memcmp(dst+44, src+(3*4095+2)*bytes, 3));
        q.version = ND2_RECT_OPAQUE;
        assert(rectangle(q) == ND2_INVALID);
    }

    // Full-width RGBA32F. Keep the final texel exactly at heap end.
    q.version = ND2_RECT_FLOAT_TEXTURE;
    q.bits = 37;
    q.width = q.height = 1;
    q.operation = ND2_RECT_POINT;
    q.target = (ND2Plane){B, 64, 4, 3, 1, 1};
    q.source = (ND2Plane){ND2_DD_END-65536,65536,4096,1,4095,0};
    q.color = 1 | (1<<16);
    uint8_t *last = (uint8_t *)pixels+ND2_DD_END-16;
    for (unsigned i = 0; i < 16; ++i) last[i] = (uint8_t)(i*13+1);
    assert(rectangle(q) == ND2_OK && !memcmp(dst+80, last, 16));
    memcpy(expected,dst,SIZE);
    device.texture_epoch = 3;
    device.written = 0;
#define BAD_TEX(field, value) do { ND2Rect bad = q; bad.field = (value); \
        assert(rectangle(bad) == ND2_INVALID); } while (0)
    BAD_TEX(version, ND2_RECT_FLOAT); BAD_TEX(bits, 99);
    BAD_TEX(operation, ND2_RECT_FILL); BAD_TEX(operation, ND2_RECT_PROBE);
    BAD_TEX(source.base, 0); BAD_TEX(source.base, q.source.base + 16);
    BAD_TEX(source.base, A + 1); BAD_TEX(source.base, B);
    BAD_TEX(source.width, 4097); BAD_TEX(source.height, 4097);
    BAD_TEX(source.height, 4096); BAD_TEX(source.pitch, 65520);
    BAD_TEX(source.x, ~0u); BAD_TEX(color, 2 | (1<<16));
    BAD_TEX(target.width, 4096); BAD_TEX(target.height, 769);
    q.source.base = A;
    BAD_TEX(source.pitch, 65552);
    device.scan_base = A + 65520;
    assert(rectangle(q) == ND2_INVALID);
    device.scan_base = 0;
#undef BAD_TEX
    assert(device.texture_epoch == 3 && !device.written && !device.dirty);
    assert(!memcmp(dst, expected, SIZE));
    free(device.gpu);
    device.gpu = NULL;
}

static unsigned send_key(ND2Rect q, unsigned bg, bool direct)
{
    if (!nd2_dual_key(q.version)) return direct ? submit_rect(q) : rectangle(q);
    ND2DualRect pair = {q, bg | 0x9a000000};
    pair.rect.size = sizeof pair;
    memcpy(ram + PACKET, &pair, sizeof pair);
    if (!direct) return command(ND2_RECT);
    put(ND2_RECT_SUBMIT, PACKET);
    return get(0x3c);
}

static bool key_allows(const uint8_t *src, const uint8_t *dst, unsigned step,
                       bool dest, bool dual, unsigned key, unsigned bg)
{
    unsigned n = step == 2 ? 2 : 3;
    if ((!dest || dual) && reference_texel(src, n) == key) return false;
    return !dest || reference_texel(dst, n) == bg;
}

// Use exactly the same guest code on a separate buffer. The reference
// above derives the selection from the original, unmodified pixels.
static void guest_blt(ND2Rect q, unsigned bg, const uint8_t *before,
                      const uint8_t *expected, size_t bytes)
{
    uint8_t *area = malloc(bytes);
    assert(area);
    memcpy(area, before, bytes);
    const ND2Plane *t = &q.target, *s = &q.source;
    unsigned step = q.bits / 8;
    uint8_t *dst = area + (t->base - ND2_DD_FIRST) + t->pitch * t->y + step * t->x;
    const uint8_t *src = area + (s->base - ND2_DD_FIRST) + s->pitch * s->y + step * s->x;
    assert(!missing_blt_feature(&q, get(ND2_GPU_FEATURES7), get(ND2_GPU_FEATURES8)));
    assert(missing_blt_feature(&q, 0, 0));
    assert(restore_blt(dst, src, &q, step, bg));
    assert(memcmp(area, expected, bytes) == 0);
    free(area);
}

// Compare keyed copies against an untouched snapshot, including overlapping
// horizontal shifts on the same scanline and unaligned RGB565 crops.
static void dd_color_keys(unsigned bits, bool dest, bool dual)
{
    enum { COLS = 75, ROW = 304, ROWS = 16, N = ROW*ROWS };
    const unsigned widths[] = {1, 3, 4, 5, 7, 8, 9, 11, 15, 16, 17, 31, 32, 33, 65};
    unsigned step = bits/8, key = bits == 16 ? 0xf81fu : 0x2b8613u;
    unsigned bg = dual ? (key ^ 0x0241) : key;
    uint8_t *heap = (uint8_t *)pixels + ND2_DD_FIRST;
    uint8_t before[2*N], expected[2*N];
    memset(before, 0xa5, sizeof before);
    for (unsigned y = 0; y < ROWS; ++y) for (unsigned x = 0; x < COLS; ++x) {
        unsigned v = (x+2*y)%3 ? y*COLS+x : key;
        if (dual && (x+y)%5 == 0) v = bg;
        if (bits == 32) v |= ((x*17+y*73)&255) << 24;
        memcpy(before + y*ROW + x*step, &v, step);
        unsigned d = (x+3*y)%4 ? v ^ 0x241 : bg;
        if (bits == 32) d ^= 0xb6000000;
        memcpy(before + N + y*ROW + x*step, &d, step);
    }
    ND2Plane view = {ND2_DD_FIRST, ROW, COLS, ROWS, 5, 5};
    unsigned kind = dual ? ND2_RECT_DUAL_KEY : dest ? ND2_RECT_DEST_KEYED : ND2_RECT_KEYED;
    unsigned scale = dual ? ND2_RECT_DD_SCALE_DUAL : dest ? ND2_RECT_DD_SCALE_DEST : ND2_RECT_DD_SCALE_KEYED;
    ND2Rect q = {kind, sizeof q, ND2_RECT_COPY, bits, 11, 6, key|0xff000000u, view, view};
    assert(!device.gpu && send_key(q, bg, false) == ND2_INVALID);
    assert(!nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_SUBMIT));
    put(ND2_RECT_SUBMIT, TARGET);
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_REPLY));
    put(ND2_RECT_PORT, TARGET);
    assert(!get(ND2_RECT_PORT));
    assert(get(0x34) == PACKET && get(0x3c) == ND2_INVALID);
    bool diagnostics = device.track_gdi;
    device.track_gdi = true;
    uint64_t *copies = dual ? &device.dd_dual_blits : dest ? &device.dd_dest_blits : &device.dd_keyed_blits;
    *copies = 0;
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu && nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_SOURCE_KEY | ND2_DD_SUBMIT));
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_DEST_KEY));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 63, ND2_DD_DEST_KEY));
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_DEST_KEY | ND2_DD_DUAL_KEY));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 127, ND2_DD_DUAL_KEY));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 127, ND2_DD_SUBMIT));
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_REPLY));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 8191, ND2_DD_REPLY));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_MIRROR));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 4095, ND2_DD_MIRROR));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_STRETCH));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 8191, ND2_DD_STRETCH));
    const uint32_t port = ND2_CONTROL + ND2_RECT_SUBMIT;
    nd2_write(&device, port, 1, PACKET);
    nd2_write(&device, port, 2, PACKET);
    nd2_write(&device, port - 1, 4, PACKET << 8);
    nd2_write(&device, port + 1, 4, PACKET);
    assert(!get(ND2_RECT_SUBMIT) && get(0x34) == PACKET && get(0x3c) == ND2_INVALID);
    assert(!*copies);
    blocked = ND2_PAGE;
    assert(send_key(q, bg, true) == ND2_INVALID);
    put(ND2_RECT_PORT, PACKET);
    assert(get(ND2_RECT_PORT) == (ND2_GDI_RESULT | ND2_INVALID));
    blocked = UINT32_MAX;
    device.accelerate = false;
    assert(!nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_SOURCE_KEY));
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_DEST_KEY | ND2_DD_DUAL_KEY));
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_DEST_KEY));
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_DUAL_KEY));
    assert(!nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_MIRROR));
    assert(!nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_STRETCH));
    assert(!nd2_features7(get(ND2_GPU_FEATURES7), ND2_DD_SUBMIT));
    assert(send_key(q, bg, false) == ND2_UNSUPPORTED && send_key(q, bg, true) == ND2_UNSUPPORTED);
    device.accelerate = true;
    for (unsigned n = 0; n < sizeof widths / sizeof *widths; ++n) {
        q.width = widths[n];
        for (unsigned separate = 0; separate <= 1; ++separate) {
            q.target.base = ND2_DD_FIRST + separate*N;
            for (unsigned y = 0; y <= 10; ++y) for (unsigned x = 0; x <= 10; ++x) {
                q.target.x = x; q.target.y = y;
                memcpy(heap, before, sizeof before);
                memcpy(expected, before, sizeof before);
                for (unsigned j = 0; j < q.height; ++j) for (unsigned i = 0; i < q.width; ++i) {
                    const uint8_t *p = before + (5+j)*ROW + (5+i)*step;
                    unsigned at = separate*N + (y+j)*ROW + (x+i)*step;
                    bool copy = key_allows(p, before + at, step, dest, dual, key, bg);
                    if (copy) memcpy(expected + at, p, step);
                }
                guest_blt(q, bg, before, expected, sizeof before);
                assert(send_key(q, bg, false) == ND2_OK && !memcmp(heap,expected,sizeof expected));
                memcpy(heap, before, sizeof before);
                assert(send_key(q, bg, true) == ND2_OK && !memcmp(heap,expected,sizeof expected));
                // The legacy write left the same packet (including both keys) in RAM.
                memcpy(heap, before, sizeof before);
                put(ND2_RECT_PORT, PACKET);
                assert(get(ND2_RECT_PORT) == (ND2_GDI_RESULT | ND2_OK));
                assert(!memcmp(heap, expected, sizeof expected));
            }
        }
    }
    // Unsupported stores must not borrow the last successful status.
    assert(get(0x3c) == ND2_OK);
    device.accelerate = false;
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_DD_REPLY));
    put(ND2_RECT_PORT, TARGET);
    assert(get(0x34) == PACKET && get(0x3c) == ND2_OK && !get(ND2_RECT_PORT));
    device.accelerate = true;
    for (unsigned n = 1; n <= 4; n *= 2)
        for (unsigned off = ND2_RECT_PORT - 3; off <= ND2_RECT_PORT + 3; ++off)
            if (off != ND2_RECT_PORT || n != 4) nd2_write(&device, ND2_CONTROL + off, n, TARGET);
    assert(get(0x34) == PACKET && get(0x3c) == ND2_OK && !memcmp(heap, expected, sizeof expected));
    device.texture_epoch = 29;
    if (dual) {
        // A 76-byte packet cannot carry two keys. A valid extension
        // must be readable even if just its last word is on the next page.
        assert(rectangle(q) == ND2_INVALID);
        ND2DualRect split = {q, bg};
        split.rect.size = sizeof split;
        unsigned at = 3*ND2_PAGE - sizeof q;
        memcpy(ram + at, &split, sizeof split);
        blocked = 3*ND2_PAGE;
        put(ND2_RECT_SUBMIT, at);
        blocked = UINT32_MAX;
        assert(get(0x3c) == ND2_INVALID && !memcmp(heap, expected, sizeof expected));
        split.rect.version = ND2_RECT_DEST_KEYED;
        assert(submit_rect(split.rect) == ND2_INVALID);
    }
#define REJECT_KEY(field, value) do { ND2Rect bad = q; bad.field = (value); \
    assert(send_key(bad, bg, false) == ND2_INVALID && send_key(bad, bg, true) == ND2_INVALID && !memcmp(heap,expected,sizeof expected)); } while (0)
    REJECT_KEY(operation, ND2_RECT_MIRROR_X | ND2_RECT_POINT);
    REJECT_KEY(operation, ND2_RECT_MIRROR_Y | ND2_RECT_FILL);
    REJECT_KEY(operation, ND2_RECT_MIRROR_X | ND2_RECT_REPEAT9 | ND2_RECT_COPY);
    REJECT_KEY(operation, ND2_RECT_POINT);
    REJECT_KEY(operation, ND2_RECT_COPY | ND2_RECT_REPEAT9);
    REJECT_KEY(operation, ND2_RECT_COPY | ND2_RECT_PAIR9);
    REJECT_KEY(operation, ND2_RECT_FILL);
    REJECT_KEY(operation, ND2_RECT_PROBE);
    REJECT_KEY(source.x, 11);
    REJECT_KEY(target.base, ND2_DD_FIRST + 4);
    REJECT_KEY(target.pitch, 99);
    REJECT_KEY(target.y, UINT32_MAX);
    REJECT_KEY(bits, 48-bits);
#undef REJECT_KEY
    assert(device.texture_epoch == 29);
    assert(*copies == 3 * 2 * 11 * 11 * (sizeof widths / sizeof *widths));
    // Reflect just the crop. Cover odd pitches relative to the crop,
    // X bytes, both submission paths and the last pixel of the last row.
    for (unsigned dir = 1; dir < 4; ++dir) for (unsigned keyed = 0; keyed < 2; ++keyed) {
        q.version = keyed ? kind : ND2_RECT_VERSION;
        q.operation = ND2_RECT_COPY | (dir & 1 ? ND2_RECT_MIRROR_X : 0) | (dir & 2 ? ND2_RECT_MIRROR_Y : 0);
        for (unsigned n = 0; n < sizeof widths / sizeof *widths; ++n) {
            q.width = widths[n];
            q.source = view;
            q.target = view;
            q.target.base += N;
            q.target.x = COLS - q.width;
            q.target.y = ROWS - q.height;
            memcpy(expected, before, sizeof before);
            for (unsigned j = 0; j < q.height; ++j) for (unsigned i = 0; i < q.width; ++i) {
                const uint8_t *p = before + (5+j)*ROW + (5+i)*step;
                unsigned tx = q.target.x + (dir & 1 ? q.width-1-i : i);
                unsigned ty = q.target.y + (dir & 2 ? q.height-1-j : j);
                unsigned at = N + ty*ROW + tx*step;
                bool copy = key_allows(p, before + at, step, dest, dual, key, bg);
                if (!keyed || copy) memcpy(expected + at, p, step);
            }
            memcpy(heap, before, sizeof before);
            guest_blt(q, bg, before, expected, sizeof before);
            assert(send_key(q, bg, false) == ND2_OK && !memcmp(heap, expected, sizeof expected));
            memcpy(heap, before, sizeof before);
            assert(send_key(q, bg, true) == ND2_OK && !memcmp(heap, expected, sizeof expected));
        }
        q.target = view;
        q.target.x++;
        device.texture_epoch = 17;
        assert(send_key(q, bg, true) == ND2_INVALID && device.texture_epoch == 17);
        assert(!memcmp(heap, expected, sizeof expected));
    }
    // Integer pixel selections on NT5, with ties on both axes. The
    // runtime switches to edge sampling when either axis is reflected.
    static const struct axis { unsigned s, d; uint8_t x[11], y[11]; } sizes[] = {
        {4, 7, {0,0,1,1,2,3,3}, {0,0,1,2,2,3,3}},
        {6, 9, {0,0,1,2,2,3,4,4,5}, {0,1,1,2,3,3,4,5,5}},
        {11, 6, {0,2,4,6,7,9}, {0,2,4,6,7,9}},
        {7, 4, {0,2,4,5}, {0,2,4,5}},
        {2, 1, {1}, {1}},
        {1, 11, {0,0,0,0,0,0,0,0,0,0,0}, {0,0,0,0,0,0,0,0,0,0,0}},
        {8, 3, {1,4,6}, {1,4,6}},
        {11, 11, {0,1,2,3,4,5,6,7,8,9,10}, {0,1,2,3,4,5,6,7,8,9,10}},
    };
    device.dd_stretch_blits = *copies = 0;
    unsigned stretches = 0;
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i)
    for (unsigned j = 0; j < sizeof sizes / sizeof *sizes; ++j) {
        const struct axis *a = sizes + i, *b = sizes + j;
        if (a->s == a->d && b->s == b->d) continue;
        q.width = (a->s << 16) | a->d;
        q.height = (b->s << 16) | b->d;
        q.source = view;
        for (unsigned dir = 0; dir < 4; ++dir) for (unsigned keyed = 0; keyed < 2; ++keyed)
        for (unsigned separate = 0; separate < 2; ++separate) {
            q.version = keyed ? scale : ND2_RECT_DD_SCALE;
            q.operation = ND2_RECT_POINT | (dir & 1 ? ND2_RECT_MIRROR_X : 0) | (dir & 2 ? ND2_RECT_MIRROR_Y : 0);
            q.target = view;
            q.target.base += separate*N;
            q.target.x = COLS - a->d;
            q.target.y = ROWS - b->d;
            memcpy(expected, before, sizeof before);
            for (unsigned y = 0; y < b->d; ++y) for (unsigned x = 0; x < a->d; ++x) {
                unsigned sx = dir ? x*a->s/a->d : a->x[x];
                unsigned sy = dir ? y*b->s/b->d : b->y[y];
                const uint8_t *p = before + (5+sy)*ROW + (5+sx)*step;
                unsigned tx = q.target.x + (dir & 1 ? a->d-1-x : x);
                unsigned ty = q.target.y + (dir & 2 ? b->d-1-y : y);
                unsigned at = separate*N + ty*ROW + tx*step;
                bool copy = key_allows(p, before + at, step, dest, dual, key, bg);
                if (!keyed || copy) memcpy(expected + at, p, step);
            }
            memcpy(heap, before, sizeof before);
            guest_blt(q, bg, before, expected, sizeof before);
            assert(send_key(q, bg, false) == ND2_OK && !memcmp(heap, expected, sizeof expected));
            memcpy(heap, before, sizeof before);
            assert(send_key(q, bg, true) == ND2_OK && !memcmp(heap, expected, sizeof expected));
            stretches += 2;
        }
    }
    assert(device.dd_stretch_blits == stretches && *copies == stretches/2);
    q.version = scale;
    q.operation = ND2_RECT_POINT;
    q.width = (7u<<16) | 11u;
    q.height = (8u<<16) | 9u;
    q.target.x = q.target.y = 6;
    device.texture_epoch = 19;
#define REJECT_SCALE(field, value) do { ND2Rect bad = q; bad.field = (value); \
    assert(send_key(bad, bg, false) == ND2_INVALID && send_key(bad, bg, true) == ND2_INVALID); } while (0)
    REJECT_SCALE(operation, ND2_RECT_COPY);
    REJECT_SCALE(operation, ND2_RECT_LINEAR);
    REJECT_SCALE(operation, ND2_RECT_POINT | ND2_RECT_REPEAT9);
    REJECT_SCALE(operation, ND2_RECT_POINT | ND2_RECT_PAIR9);
    REJECT_SCALE(width, 11);
    REJECT_SCALE(height, 8u << 16);
    REJECT_SCALE(width, UINT32_MAX);
    REJECT_SCALE(width, (71u<<16) | 11u);
    REJECT_SCALE(height, (12u<<16) | 9u);
    REJECT_SCALE(target.base, view.base);
    REJECT_SCALE(target.base, view.base + 4);
    REJECT_SCALE(bits, 48-bits);
#undef REJECT_SCALE
    assert(device.texture_epoch == 19 && device.dd_stretch_blits == stretches);
    assert(*copies == stretches/2 && !memcmp(heap, expected, sizeof expected));
    device.dd_stretch_blits = *copies = 0;
    assert(!device.dd_keyed_blits && !device.dd_dest_blits && !device.dd_dual_blits);
    device.track_gdi = diagnostics;
    free(device.gpu);
    device.gpu = NULL;
}

static void dd_rectangles(unsigned bits)
{
    unsigned bytes = bits / 8;
    unsigned w = bytes == 2 ? 640 : 1024, h = bytes == 2 ? 480 : 768;
    memset(events, 0, sizeof events);
    device.display_event = observe;
    put(8, w); put(12, h); put(16, bits); put(20, w*bytes);
    put(24, bits == 16 ? ND2_RGB565 : 1);
    assert(get(16) == bits);
    device.dirty = device.resized = false;
    dd_stretch(bits, 0);
    dd_stretch(bits, ND2_RECT_YUY2);
    dd_stretch(bits, ND2_RECT_UYVY);
    if (bits == 32) {
        dd_stretch(bits, ND2_RECT_OPAQUE);
        dd_stretch(bits, ND2_RECT_OPAQUE_TEXTURE);
    }
    fp_rectangles();
    depth_rectangles();
    texture_rectangles(bits);
    dd_color_keys(bits, false, false);
    dd_color_keys(bits, true, false);
    dd_color_keys(bits, true, true);
    device.written = 0;
    enum { ROW = 96, ROWS = 16, N = ROW * ROWS };
    uint8_t reference[N], before[N];
    uint8_t *heap = (uint8_t *)pixels + ND2_DD_FIRST;
    for (unsigned i = 0; i < N; ++i) before[i] = (uint8_t)(i*37 + i/13);
    ND2Plane view = {ND2_DD_FIRST, ROW, 21, ROWS, 5, 5};
    ND2Rect q = {ND2_RECT_VERSION, sizeof q, ND2_RECT_COPY, bits, 11, 6, 0, view, view};
    for (unsigned y = 0; y <= 10; ++y) {
        for (unsigned x = 0; x <= 10; ++x) {
            memcpy(reference,before,N);
            memcpy(heap,before,N);
            q.target.x = x; q.target.y = y;
            for (unsigned i = 0; i < q.height; ++i)
                memcpy(reference + (y+i)*ROW + x*bytes, before + (5+i)*ROW + 5*bytes, 11*bytes);
            assert(rectangle(q) == ND2_OK && !memcmp(heap, reference, N) && !device.dirty);
        }
    }
    q.operation = ND2_RECT_FILL;
    q.color = 0x1254f80f;
    device.texture_epoch = 23;
    assert(rectangle(q) == ND2_OK && !device.dirty && !device.texture_epoch);
    for (unsigned y = 0; y < q.height; ++y)
        for (unsigned x = 0; x < q.width; ++x)
            memcpy(reference + (y+10)*ROW + (x+10)*bytes, &q.color, bytes);
    assert(!memcmp(heap, reference, N) && device.written == ND2_DD_FIRST + ROW*(ROWS-1) + 21*bytes);
    q.source = q.target;
    q.operation = ND2_RECT_COPY;
    q.target = (ND2Plane){0, w*bytes, w, h, w-q.width, h-q.height};
    device.accelerate = false;
    assert(rectangle(q) == ND2_UNSUPPORTED);
    device.accelerate = true;
    blocked = 4096;
    assert(rectangle(q) == ND2_INVALID);
    blocked = UINT32_MAX;
#define FAIL(field, bad) do { ND2Rect x = q; x.field = bad; assert(rectangle(x) == ND2_INVALID); } while (0)
    FAIL(version, 2); FAIL(size, 4096); FAIL(bits, 48-bits);
    FAIL(width, UINT32_MAX); FAIL(height, 0); FAIL(source.pitch, 4097);
    FAIL(target.width, w-1); FAIL(target.pitch, w*bytes+4); FAIL(target.x, w-10);
    FAIL(source.base, 4); FAIL(source.base, ND2_DD_END - N + 4); FAIL(source.base, UINT32_MAX);
    FAIL(source.y, UINT32_MAX); FAIL(source.x, 11); FAIL(source.pitch, 1); FAIL(source.height, UINT32_MAX);
    FAIL(source.width, 1025); FAIL(source.pitch, UINT32_MAX);
    assert(!device.dirty && !memcmp(heap,reference,N));
    assert(rectangle(q) == ND2_OK && device.dirty);
    assert(!memcmp((uint8_t *)pixels + w*h*bytes - bytes, &q.color, bytes));
    device.dirty = false;
    q.target = q.source;
    FAIL(target.base, ND2_DD_FIRST+4);
    FAIL(target.pitch, ROW + 4);
#undef FAIL
    assert(events[ND2_DISPLAY_MODE] == 1 && !events[ND2_DISPLAY_COPY]);
    ND2Rect full = {ND2_RECT_VERSION, sizeof q, ND2_RECT_COPY, bits, w, h, 0,
                    {0, w*bytes, w, h, 0, 0}, {ND2_DD_FIRST, w*bytes, w, h, 0, 0}};
    // A full-size keyed copy may keep every destination pixel. Do not
    // consume a pending whole-frame presentation on either kind of key.
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    full.version = ND2_RECT_KEYED;
    assert(rectangle(full) == ND2_OK && !events[ND2_DISPLAY_COPY]);
    full.version = ND2_RECT_DEST_KEYED;
    assert(rectangle(full) == ND2_OK && !events[ND2_DISPLAY_COPY]);
    free(device.gpu);
    device.gpu = NULL;
    full.version = ND2_RECT_VERSION;
    assert(rectangle(full) == ND2_OK && events[ND2_DISPLAY_COPY] == 1);
    full.height--;
    assert(rectangle(full) == ND2_OK && events[ND2_DISPLAY_COPY] == 1);
    if (bits == 16) {
        put(ND2_SCAN, ND2_DD_FIRST);
        put(ND2_SCAN, ND2_DD_FIRST);
        put(ND2_SCAN, 4);
        assert(events[ND2_DISPLAY_FLIP] == 1);
        nd2_scanout(&device);
        device.dirty = false;
        q.operation = ND2_RECT_FILL;
        q.color = 0x7e0;
        assert(rectangle(q) == ND2_OK && device.dirty);
        assert(nd2_scanout(&device)[10 * ROW / 2 + 10] == 0xff00);
    }
    device.display_event = NULL;
}

static void video_1555(void)
{
    const unsigned w = 640, count = w*480;
    put(24, 2);
    put(8, w); put(12, 480); put(16, 16); put(20, 2*w); put(24, ND2_RGB565);
    assert(!device.gpu && !device.argb1555 && command(ND2_1555_ON) == ND2_UNSUPPORTED);
    assert(!nd2_features6(get(ND2_GPU_FEATURES6), ND2_GLIDE_1555));
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu && nd2_features6(get(ND2_GPU_FEATURES6), ND2_GLIDE_1555 | ND2_GLIDE_EQ));
    memset(pixels, 0, count*2);
    for (unsigned i = 0; i <= 0xffff; ++i) nd2_write(&device, ND2_BASE+2*i, 2, i);
    const uint32_t *out = nd2_scanout(&device);
    assert(out[0x8000] == 0x840000);
    device.dirty = device.resized = false;
    assert(command(ND2_1555_ON) == ND2_OK && device.argb1555 && device.dirty);
    assert(nd2_scanout(&device) == out);
    for (unsigned i = 0; i <= 0xffff; ++i) {
        unsigned rgb = 0;
        for (unsigned k = 0; k < 3; ++k) {
            unsigned v = (i >> (k*5)) & 31;
            rgb |= ((v << 3) | (v >> 2)) << (k*8);
        }
        assert(out[i] == rgb && nd2_read(&device, ND2_BASE+2*i, 2) == i);
    }
    device.dirty = false;
    assert(command(ND2_1555_ON) == ND2_OK && !device.dirty);
    nd2_write(&device, ND2_BASE + 0x10001, 1, 0x7c);
    assert(device.dirty && nd2_scanout(&device)[0x8000] == 0xff0000);
    device.dirty = false;
    assert(command(ND2_1555_OFF) == ND2_OK && device.dirty && !device.argb1555);
    assert(nd2_scanout(&device)[0x8000] == 0x7b8200);
    assert(command(ND2_1555_ON) == ND2_OK);
    memset((uint8_t *)pixels + ND2_DD_FIRST, 0, count*2);
    for (unsigned i = 1; i < 32; i += 2)
        nd2_write(&device, ND2_BASE + ND2_DD_FIRST + 2*i, 2, 0x8421);
    put(ND2_SCAN, ND2_DD_FIRST);
    assert(nd2_scanout(&device)[3] == 0x080808);
    assert(command(ND2_FILTER_ON) == ND2_OK && nd2_scanout(&device)[3] == 0x040404);
    uint16_t ramp[3][256] = {0};
    ramp[0][4] = 0x5500; ramp[1][4] = 0xaa00; ramp[2][4] = 0x3300;
    ramp[0][8] = 0xaa00; ramp[1][8] = 0x3300; ramp[2][8] = 0x5500;
    memcpy(ram + PACKET, ramp, sizeof ramp);
    assert(command(ND2_SET_RAMP) == ND2_OK && nd2_scanout(&device)[3] == 0x55aa33);
    assert(command(ND2_FILTER_OFF) == ND2_OK && nd2_scanout(&device)[3] == 0xaa3355);
    put(24, ND2_RGB565);
    assert(!device.argb1555 && !device.smooth && !device.ramp);
    assert(command(ND2_1555_ON) == ND2_OK);
    put(24, 2);
    assert(!device.argb1555 && command(ND2_1555_ON) == ND2_UNSUPPORTED);
    put(16, 32); put(20, 4*w); put(24, ND2_XRGB);
    assert(device.state.active == ND2_XRGB && command(ND2_1555_ON) == ND2_UNSUPPORTED);
    put(24, 2);
    free(device.gpu);
    device.gpu = NULL;
    puts("ND2: ARGB1555 scanout, 65536 words, byte stores, flips, filter and ramp OK");
}

static void video_filter(void)
{
    unsigned w = 640, count = 640 * 480;
    const unsigned step = 0x821;
    put(24, 2);
    put(8, w); put(12, 480); put(16, 16); put(20, 2*w); put(24, ND2_RGB565);
    assert(!device.gpu && !device.smooth && command(ND2_FILTER_ON) == ND2_UNSUPPORTED);
    assert(!nd2_features3(get(ND2_GPU_FEATURES3), ND2_SMOOTH_565));
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu && nd2_features3(get(ND2_GPU_FEATURES3), ND2_SMOOTH_565));
    memset(pixels, 0, count*2);
    for (unsigned x = 11; x < 30; x += 2) nd2_write(&device, ND2_BASE + x*2, 2, step);
    nd2_write(&device, ND2_BASE + 80, 2, 0xf821); // hard red edge, soft green and blue
    nd2_write(&device, ND2_BASE + 82, 2, 0x800);
    nd2_write(&device, ND2_BASE + 2*(w-1), 2, step);
    nd2_write(&device, ND2_BASE + 2*(count-1), 2, step);
    const uint32_t *out = nd2_scanout(&device);
    assert(out[11] == 0x080408 && !out[12]);
    device.dirty = device.resized = false;
    put(8, 800); // pending geometry isn't the width of the active mode
    assert(command(ND2_FILTER_ON) == ND2_OK && device.dirty && device.smooth);
    assert(nd2_scanout(&device) == out);
    for (unsigned x = 11; x <= 27; ++x) {
        assert(out[x] == 0x040204);
        assert(nd2_read(&device, ND2_BASE+x*2, 2) == ((x & 1) ? step : 0));
    }
    assert(out[39] == 0x000102 && out[40] == 0xff0102);
    assert(out[w-1] == 0x060306 && !out[w] && out[count-1] == 0x060306);
    device.dirty = false;
    assert(command(ND2_FILTER_ON) == ND2_OK && !device.dirty);
    for (unsigned i = 0; i < 2; ++i) {
        nd2_write(&device, ND2_BASE + 200 + i, 1, step >> (i * 8));
        assert(device.dirty && nd2_scanout(&device) == out);
        for (unsigned x = 98; x <= 101; ++x) assert(out[x] == (i ? 0x020102 : 0x000102));
        assert(!out[97] && !out[102]);
        device.dirty = false;
    }
    uint16_t ramp[3][256] = {0};
    ramp[0][4] = 0x5500; ramp[1][2] = 0xaa00; ramp[2][4] = 0x3300;
    memcpy(ram + PACKET, ramp, sizeof ramp);
    assert(command(ND2_SET_RAMP) == ND2_OK && nd2_scanout(&device)[12] == 0x55aa33);
    memset((uint8_t *)pixels + ND2_DD_FIRST, 0xff, 2*count);
    put(ND2_SCAN, ND2_DD_FIRST);
    assert(device.smooth && !nd2_scanout(&device)[12]);
    put(ND2_SCAN, 0);
    assert(nd2_scanout(&device)[12] == 0x55aa33);
    device.dirty = false;
    assert(command(ND2_FILTER_OFF) == ND2_OK && device.dirty && !nd2_scanout(&device)[12]);
    assert(command(ND2_FILTER_ON) == ND2_OK);
    put(8, w); put(24, ND2_RGB565);
    assert(!device.smooth && !device.ramp && nd2_scanout(&device)[11] == 0x080408);
    assert(command(ND2_FILTER_ON) == ND2_OK);
    put(24, 2);
    assert(!device.smooth && command(ND2_FILTER_ON) == ND2_UNSUPPORTED);
    put(16, 32); put(20, 4*w); put(24, ND2_XRGB);
    assert(device.state.active == ND2_XRGB && command(ND2_FILTER_ON) == ND2_UNSUPPORTED);
    put(24, 2);
    free(device.gpu);
    device.gpu = NULL;
    puts("RS-GPU: Glide video filter, byte stores, scanlines, DAC order, raw pages and reset OK");
}

static unsigned overlay_request(ND2Overlay packet)
{
    memcpy(ram + PACKET, &packet, sizeof packet);
    return command(ND2_SET_OVERLAY);
}

// Area under one source texel, or the centre weight for a linear
// axis. Integrate with doubles independently of the integer mixer.
static double video_weight(unsigned sample, unsigned at, unsigned src, unsigned dst)
{
    double begin = (double)at*src/dst, end = (double)(at+1)*src/dst;
    if (src > 2*dst) {
        double a = begin > sample ? begin : sample;
        double b = end < sample+1 ? end : sample+1;
        return b > a ? (b-a) / (end-begin) : 0;
    }
    double centre = (begin+end-1)*0.5;
    if (centre < 0) centre = 0;
    if (centre > src-1) centre = src-1;
    double d = centre > sample ? centre-sample : sample-centre;
    return d < 1 ? 1-d : 0;
}

static void video_reduce(void)
{
    // Vary which single-pixel lines fall between sample centres.
    // A padded pitch and a cropped origin keep the two axes distinct.
    const int shapes[][4] = {{0,0,5,4}, {-2,-1,9,6}, {-4,3,42,5},
                             {1,-3,7,26}, {635,474,9,7}, {0,0,1,1}, {7,5,15,10}};
    ND2Overlay p = {.size=sizeof p, .width=32, .height=24, .pitch=68,
        .base=ND2_DD_END-68*24, .left=1, .top=2, .columns=29, .rows=19};
    uint8_t *video = (uint8_t *)pixels + p.base;
    for (unsigned reverse=0; reverse<2; ++reverse) {
        p.format = reverse ? ND2_RECT_UYVY : ND2_RECT_YUY2;
        memset(video, 0, 68*24);
        for (unsigned y=0; y<p.height; ++y) for (unsigned x=0; x<p.width; ++x) {
            uint8_t *pixel = video+y*p.pitch+2*x;
            pixel[reverse] = x%5 && y%7 ? 235 : 16;
            pixel[1-reverse] = 128;
        }
        for (unsigned i=0; i<sizeof shapes/sizeof shapes[0]; ++i) {
            p.x = shapes[i][0]; p.y = shapes[i][1];
            p.dest_width = shapes[i][2]; p.dest_height = shapes[i][3];
            assert(overlay_request(p) == ND2_OK);
            const uint32_t *out = nd2_scanout(&device);
            for (unsigned y=0; y<p.dest_height; ++y) for (unsigned x=0; x<p.dest_width; ++x) {
                unsigned dx = x + p.x, dy = y + p.y;
                if (dx >= 640 || dy >= 480) continue;
                double value = 0;
                for (unsigned j=0; j<p.rows; ++j) for (unsigned k=0; k<p.columns; ++k) {
                    if ((k+p.left)%5 && (j+p.top)%7)
                        value += 255 * video_weight(k, x, p.columns, p.dest_width)
                                     * video_weight(j, y, p.rows, p.dest_height);
                }
                unsigned grey = (unsigned)(value + 0.500000001);
                assert((out[dy*640+dx]&0xffffff) == grey*0x010101);
            }
        }
    }
    assert(command(ND2_HIDE_OVERLAY) == ND2_OK);
}

// For 1-pixel strokes on white, a large reduction changes contrast
// but must not discard a complete stroke between sampling points.
static void video_strokes(void)
{
    const unsigned percent[] = {60, 50, 35, 33, 25, 20, 13};
    ND2Overlay p = {.size=sizeof p, .format=ND2_RECT_YUY2, .base=ND2_DD_END-4096};
    uint8_t *video = (uint8_t *)pixels + p.base;
    for (unsigned axis=0; axis<2; ++axis) {
        p.columns = p.width = axis ? 2 : 720;
        p.rows = p.height = axis ? 480 : 2;
        p.pitch = 2*p.width;
        unsigned count = axis ? 10 : 15, offset = axis ? 15 : 10;
        for (unsigned y=0; y<p.rows; ++y) for (unsigned x=0; x<p.columns; ++x) {
            uint8_t *sample = video + y*p.pitch + 2*x;
            sample[0] = (axis ? y : x)%50 == offset ? 16 : 235;
            sample[1] = 128;
        }
        for (unsigned i=0; i<sizeof percent/sizeof percent[0]; ++i) {
            p.dest_width = axis ? 2 : (p.columns * percent[i]+50)/100;
            p.dest_height = axis ? (p.rows * percent[i]+50)/100 : 2;
            assert(overlay_request(p) == ND2_OK);
            const uint32_t *out = nd2_scanout(&device);
            unsigned visible = 0;
            bool ink = false;
            for (unsigned j=0; j<(axis ? p.dest_height : p.dest_width); ++j) {
                bool dark = (out[axis ? 640*j : j] & 255) < 255;
                if (dark && !ink) ++visible;
                ink = dark;
            }
            assert(visible == count);
        }
    }
    // Maximum horizontal linear denominator and vertical footprint.
    // Clip all but one column, including its full set of source rows.
    p.width = 2; p.columns = 1; p.left = 1;
    p.height = p.rows = ND2_OVERLAY_EDGE;
    p.pitch = 4; p.base = ND2_DD_END-p.rows*p.pitch;
    p.dest_width = ND2_OVERLAY_EDGE; p.x = 1-ND2_OVERLAY_EDGE;
    p.dest_height = 1;
    video = (uint8_t *)pixels + p.base;
    for (unsigned y=0; y<p.rows; ++y)
        memcpy(video+y*p.pitch, (uint8_t[]){16,128,235,128}, 4);
    assert(overlay_request(p) == ND2_OK);
    assert((nd2_scanout(&device)[0]&0xffffff) == 0xffffff);
    assert(command(ND2_HIDE_OVERLAY) == ND2_OK);
}

static void video_overlay(void)
{
    assert(!device.gpu && !get(ND2_GPU_FEATURES9));
    assert(command(ND2_SET_OVERLAY) == ND2_UNSUPPORTED);
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu && device.output && device.accelerate);
    assert(nd2_features9(get(ND2_GPU_FEATURES9), ND2_DD_OVERLAY));
    assert(!nd2_features9(ND2_FEATURE_TAG9 | 63, ND2_DD_OVERLAY));
    for (unsigned bits = 16; bits <= 32; bits += 16) {
        put(24, 2);
        assert(command(ND2_SET_OVERLAY) == ND2_UNSUPPORTED);
        put(8, 640); put(12, 480); put(16, bits); put(20, 640 * bits/8);
        put(24, bits == 16 ? ND2_RGB565 : ND2_XRGB);
        assert(!device.overlay.format);
        video_reduce();
        video_strokes();
        const uint32_t offset = ND2_DD_END - 32;
        uint8_t *video = (uint8_t *)pixels + offset;
        const uint8_t source[32] = {
            16,128,235,128, 81,90,145,240, 0,0,0,0, 0,0,0,0,
            41,240,210,110, 32,65,200,169, 0,0,0,0, 0,0,0,0};
        const uint32_t colors[] = {0,0xffffff,0xff0000,0xff4a4a,
                                   0x0000ff,0xc5c5ff,0x540a00,0xffcd57};
        unsigned bytes = bits / 8, stride = 640*bytes;
        uint8_t *primary = (uint8_t *)pixels;
        memset(primary, 0, stride*480);
        ND2Overlay p = {.size=sizeof p, .format=ND2_RECT_YUY2, .base=offset, .pitch=16,
            .width=4, .height=2, .columns=4, .rows=2, .x=7, .y=3, .dest_width=4, .dest_height=2};
        ND2Overlay zero = {0};
        for (unsigned reverse = 0; reverse < 2; ++reverse) {
            p.format = reverse ? ND2_RECT_UYVY : ND2_RECT_YUY2;
            for (unsigned i = 0; i < 32; ++i) video[i] = source[i ^ reverse];
            readonly = ND2_PAGE;
            assert(overlay_request(p) == ND2_OK);
            readonly = UINT32_MAX;
            const uint32_t *out = nd2_scanout(&device);
            assert(out == device.output);
            for (unsigned y = 0; y < 480; ++y) for (unsigned x = 0; x < 640; ++x) {
                unsigned rgb = x-7 < 4 && y-3 < 2 ? colors[(y-3)*4+x-7] : 0;
                assert((out[y*640+x] & 0xffffff) == rgb);
                unsigned raw = 0;
                memcpy(&raw, primary+y*stride+x*bytes, bytes);
                assert(!raw);
            }
            for (unsigned i=0; i<32; ++i) assert(video[i] == source[i ^ reverse]);
            device.dirty = device.resized = false;
            assert(nd2_scanout(&device) == out);
        }
        // A nonzero destination key compares before the DAC. Ignore X
        // in XRGB, and compare the native 565 value on the narrow page.
        unsigned green = bits == 16 ? 0x7e0 : 0x005a00, rgb = bits == 16 ? 0xff00 : green;
        for (unsigned y=0; y<480; ++y) for (unsigned x=0; x<640; ++x) {
            unsigned v = ((x+3*y) & 1) ? green : 0;
            if (bytes == 4) v |= 0x81000000u;
            memcpy(primary+y*stride+x*bytes, &v, bytes);
        }
        // Odd crop in the first pair. Include negative and entirely
        // offscreen destinations, the right edge, and one-pixel crops.
        const int positions[][4] = {{-2,-1,7,5}, {635,477,9,7}, {0,0,1,1}, {3,5,18,14},
                                    {INT32_MAX,0,1,2}, {0,INT32_MIN,1,2}, {-2044,-2045,2048,2048}};
        p.flags = ND2_OVERLAY_DEST_KEY;
        p.key = green;
        p.left = 1;
        for (unsigned i = 0; i < sizeof positions/sizeof *positions; ++i) {
            p.columns = i == 3 ? 1 : 3;
            p.x = positions[i][0]; p.y = positions[i][1];
            p.dest_width = positions[i][2]; p.dest_height = positions[i][3];
            device.resized = device.dirty = false;
            assert(overlay_request(p) == ND2_OK && device.dirty);
            const uint32_t *out = nd2_scanout(&device);
            for (unsigned y=0; y<480; ++y) for (unsigned x=0; x<640; ++x) {
                int64_t dx = (int64_t)x - p.x, dy = (int64_t)y - p.y;
                bool keyed = (x+3*y)&1;
                unsigned expected = keyed ? rgb : 0;
                if (keyed && dx >= 0 && dx < p.dest_width && dy >= 0 && dy < p.dest_height) {
                    double u = (dx+.5)*p.columns/p.dest_width - .5, v = (dy+.5)*2/p.dest_height - .5;
                    u = u < 0 ? 0 : u > p.columns-1 ? p.columns-1 : u;
                    v = v < 0 ? 0 : v > 1 ? 1 : v;
                    unsigned left = 1+(unsigned)u, right = left + (left < p.columns);
                    u -= (unsigned)u;
                    expected = 0;
                    for (unsigned k=0; k<24; k+=8) {
                        double top = ((colors[left] >> k)&255)*(1-u) + ((colors[right] >> k)&255)*u;
                        double lower = ((colors[left+4] >> k)&255)*(1-u) + ((colors[right+4] >> k)&255)*u;
                        expected |= (unsigned)(top*(1-v) + lower*v + .50000001) << k;
                    }
                }
                assert((out[y*640+x] & 0xffffff) == expected);
            }
        }

        // Failed updates must leave the visible plane intact. In
        // particular, validate all rows including the final packed pair.
        device.resized = device.dirty = false;
        blocked = ND2_PAGE;
        assert(overlay_request(p) == ND2_INVALID);
        blocked = UINT32_MAX;
#define BAD_VIDEO(field, value) do { ND2Overlay bad = p; bad.field = (value); \
    assert(overlay_request(bad) == ND2_INVALID && !device.dirty); \
    assert(!memcmp(&device.overlay, &p, sizeof p)); } while (0)
        BAD_VIDEO(size, 63); BAD_VIDEO(format, 0); BAD_VIDEO(flags, 2); BAD_VIDEO(key, 1u<<24);
        if (bits == 16) BAD_VIDEO(key, 65536);
        BAD_VIDEO(flags, 0); BAD_VIDEO(base, 0); BAD_VIDEO(base, ND2_DD_FIRST-4);
        BAD_VIDEO(base, offset+4); BAD_VIDEO(base, offset-1); BAD_VIDEO(pitch, 4);
        BAD_VIDEO(pitch, 9); BAD_VIDEO(pitch, UINT32_MAX-3); BAD_VIDEO(width, 3);
        BAD_VIDEO(width, 0); BAD_VIDEO(width, 0x80000004u); BAD_VIDEO(height, 0);
        BAD_VIDEO(height, 0x40000002u); BAD_VIDEO(left, UINT32_MAX); BAD_VIDEO(top, 1);
        BAD_VIDEO(columns, 4); BAD_VIDEO(rows, 3); BAD_VIDEO(columns, 0); BAD_VIDEO(rows, 0);
        BAD_VIDEO(dest_width, ND2_OVERLAY_EDGE+1); BAD_VIDEO(dest_height, UINT32_MAX);
        BAD_VIDEO(dest_height, 0); BAD_VIDEO(dest_width, 0);
#undef BAD_VIDEO
        if (bits == 16) assert(command(ND2_1555_ON) == ND2_INVALID);
        put(ND2_SCAN, ND2_DD_END - stride*480);
        assert(!device.scan_base);
        put(ND2_SCAN, ND2_DD_FIRST);
        assert(device.scan_base == ND2_DD_FIRST);
        ND2Overlay overlap = p;
        overlap.base = ND2_DD_FIRST;
        assert(overlay_request(overlap) == ND2_INVALID && !memcmp(&device.overlay, &p, sizeof p));
        put(ND2_SCAN, 0);
        p.x = p.y = 0;
        p.left = p.top = 0;
        p.columns = p.dest_width = 4;
        p.rows = p.dest_height = 2;
        p.flags = p.key = 0;
        assert(overlay_request(p) == ND2_OK && (nd2_scanout(&device)[1] & 0xffffff) == 0xffffff);
        device.resized = device.dirty = false;
        nd2_write(&device, ND2_BASE + offset, 4, 0x10801080);
        assert(device.dirty && !(nd2_scanout(&device)[1] & 0xffffff));
        p.base -= 32;
        memcpy(video-32, video, 32);
        nd2_write(&device, ND2_BASE + p.base, 4, 0xeb80eb80);
        assert(overlay_request(p) == ND2_OK && (nd2_scanout(&device)[1] & 0xffffff) == 0xffffff);
        assert(command(ND2_HIDE_OVERLAY) == ND2_OK);
        assert(device.dirty && !memcmp(&device.overlay, &zero, sizeof zero));
        assert((nd2_scanout(&device)[1] & 0xffffff) == rgb);
        assert(command(ND2_HIDE_OVERLAY) == ND2_OK);
        device.accelerate = false;
        assert(!nd2_features9(get(ND2_GPU_FEATURES9), ND2_DD_OVERLAY));
        assert(overlay_request(p) == ND2_UNSUPPORTED);
        device.accelerate = true;
        assert(overlay_request(p) == ND2_OK);
        put(24, 2);
        assert(!device.overlay.format);
    }
    puts("RS-GPU video: keyed crops, 4:2:2, scaling, flips, 16/32-bit primary, clipping and recovery OK");
    free(device.gpu);
    device.gpu = NULL;
}

static void display_ramps(void)
{
    uint16_t words[3][256];
    assert(!device.gpu && command(ND2_SET_RAMP) == ND2_UNSUPPORTED);
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu && nd2_features(get(ND2_GPU_FEATURES), ND2_DISPLAY_RAMP));
    for (unsigned bits = 16; bits <= 32; bits += 16) {
        put(24, 2);
        assert(!device.ramp && command(ND2_SET_RAMP) == ND2_UNSUPPORTED);
        put(8, 640); put(12, 480); put(16, bits); put(20, 640 * bits/8);
        put(24, bits == 16 ? ND2_RGB565 : ND2_XRGB);
        put(ND2_SCAN, ND2_DD_FIRST);
        uint8_t *src = (uint8_t *)pixels + ND2_DD_FIRST;
        for (unsigned i = 0; i < 65536; ++i) {
            unsigned c = bits == 16 ? i : 0x5a000000 | (i << 8) | ((i * 69) & 255);
            memcpy(src + i * (bits/8), &c, bits/8);
        }
        assert(nd2_scanout(&device));
        device.resized = device.dirty = false;
        for (unsigned i = 0; i < 256; ++i) {
            words[0][i] = ((255-i) << 8) | 255;
            words[1][i] = ((i ^ 0xa5) << 8) | 128;
            words[2][i] = (i >> 1) << 8;
        }
        memcpy(ram + PACKET, words, sizeof words);
        readonly = ND2_PAGE;
        assert(command(ND2_SET_RAMP) == ND2_OK && device.ramp && device.dirty);
        readonly = UINT32_MAX;
        const uint32_t *out = nd2_scanout(&device);
        for (unsigned i = 0; i < 65536; ++i) {
            unsigned raw = 0;
            memcpy(&raw, src + i * (bits/8), bits/8);
            unsigned r = i >> 8, g = i & 255, b = (i*69) & 255, a = 0x5a000000;
            if (bits == 16) {
                assert(raw == i);
                r = i >> 11; g = (i >> 5) & 63; b = i & 31; a = 0;
                r = (r << 3) | (r >> 2);
                g = (g << 2) | (g >> 4);
                b = (b << 3) | (b >> 2);
            } else assert(raw == (a | (i << 8) | b));
            assert(out[i] == (a | ((255-r) << 16) | ((g ^ 0xa5) << 8) | (b >> 1)));
        }
        device.dirty = false;
        assert(command(ND2_SET_RAMP) == ND2_OK && !device.dirty);
        memset(ram + PACKET, 0, sizeof words);
        blocked = ND2_PAGE;
        assert(command(ND2_SET_RAMP) == ND2_INVALID && !device.dirty && device.ramp->red[0] == 255);
        blocked = UINT32_MAX;
        assert(command(ND2_SET_RAMP) == ND2_OK && device.ramp && !(nd2_scanout(&device)[9] & 0xffffff));
        // Both the API's initial 0..255 WORDs and the full-range
        // identity restore normal output. An actual fade stays black.
        for (unsigned i = 0; i < 256; ++i) words[0][i] = words[1][i] = words[2][i] = i;
        words[1][73] = 0;
        memcpy(ram + PACKET, words, sizeof words);
        assert(command(ND2_SET_RAMP) == ND2_OK && device.ramp);
        words[1][73] = 73;
        memcpy(ram + PACKET, words, sizeof words);
        assert(command(ND2_SET_RAMP) == ND2_OK && !device.ramp && (nd2_scanout(&device)[9] & 0xffffff));
        for (unsigned i = 0; i < 256; ++i) words[0][i] = words[1][i] = words[2][i] = i * 257;
        memcpy(ram + PACKET, words, sizeof words);
        assert(command(ND2_SET_RAMP) == ND2_OK && !device.ramp);
        memset(ram + PACKET, 0, sizeof words);
        assert(command(ND2_SET_RAMP) == ND2_OK && device.ramp);
    }
    put(24, 2);
    assert(!device.ramp);
    puts("NPDISP RS: 131072 ramp samples, raw VRAM, fades and NT5 restores OK");
}

static void paged_pointer(void)
{
    enum { W = 640, H = 480 };
    assert(device.gpu && device.pointer && !device.state.active);
    assert(command(ND2_SET_POINTER) == ND2_UNSUPPORTED);
    for (unsigned bits = 16; bits <= 32; bits += 16) {
        unsigned step = bits/8;
        put(8,W); put(12,H); put(16,bits); put(20,W*step);
        put(24,bits == 16 ? ND2_RGB565 : ND2_XRGB);
        assert(nd2_features3(get(ND2_GPU_FEATURES3),ND2_PAGE_CURSOR));
        device.pointer = false;
        assert(!nd2_features3(get(ND2_GPU_FEATURES3),ND2_PAGE_CURSOR));
        assert(command(ND2_SET_POINTER) == ND2_UNSUPPORTED);
        device.pointer = true;
        unsigned red = bits == 16 ? 0xf800 : 0xff0000;
        unsigned green = bits == 16 ? 0x07e0 : 0x00ff00;
        for (unsigned i=0; i<8; ++i) {
            nd2_write(&device,ND2_BASE+i*step,step,red);
            nd2_write(&device,ND2_BASE+ND2_DD_FIRST+i*step,step,green);
        }
        // A two-pixel monochrome cursor. Invert the first dot, force
        // white on the second. Clip its leftmost dot at the hot spot.
        uint32_t q[] = {0x10000,48,ND2_SET_POINTER,1,0,0,32,16};
        uint16_t image[] = {1,0,2,1,2,0x101,0x80,0xc0};
        memcpy(ram+PACKET,q,sizeof q);
        memcpy(ram+PACKET+sizeof q,image,sizeof image);
        assert(command(0x16) == ND2_UNSUPPORTED && command(ND2_SET_POINTER) == ND2_OK);
        const uint32_t *p = nd2_scanout(&device);
        assert(p[0] == 0xffffff && p[1] == 0xff0000);
        device.resized = device.dirty = false;
        q[1] = 32; q[3] = 2; q[4] = 3;
        memcpy(ram+PACKET,q,sizeof q);
        assert(command(ND2_SET_POINTER) == ND2_OK && device.dirty);
        p = nd2_scanout(&device);
        assert(p[0] == 0xff0000 && p[2] == 0x00ffff && p[3] == 0xffffff);
        device.dirty = false;
        assert(nd2_scanout(&device)[2] == 0x00ffff);
        put(ND2_SCAN,ND2_DD_FIRST);
        p = nd2_scanout(&device);
        assert(p[0] == 0x00ff00 && p[2] == 0xff00ff && p[3] == 0xffffff);
        device.dirty = false;
        nd2_write(&device,ND2_BASE+ND2_DD_FIRST+2*step,step,red);
        assert(nd2_scanout(&device)[2] == 0x00ffff);
        q[3] = 3;
        memcpy(ram+PACKET,q,sizeof q);
        assert(command(ND2_SET_POINTER) == ND2_OK);
        p = nd2_scanout(&device);
        assert(p[2] == 0xff0000 && p[3] == 0x00ff00);
        for (unsigned i=0; i<8; ++i) {
            assert(nd2_read(&device,ND2_BASE+i*step,step) == red);
            assert(nd2_read(&device,ND2_BASE+ND2_DD_FIRST+i*step,step) == (i==2 ? red : green));
        }
        q[3] = 2;
        memcpy(ram+PACKET,q,sizeof q);
        assert(command(ND2_SET_POINTER) == ND2_OK && nd2_scanout(&device)[2] == 0x00ffff);
        q[3] = 4;
        memcpy(ram+PACKET,q,sizeof q);
        assert(command(ND2_SET_POINTER) == ND2_OK && !device.shape && nd2_scanout(&device)[2] == 0xff0000);
        put(24,2);
    }
    puts("RS-GPU: pointer hot spot, move, hide, clear, 16/32-bit page flips and untouched VRAM OK");
}

static uint64_t scan_tick;
static uint32_t scan_hz;
static unsigned scan_reads, scan_polls;
static uint64_t scan_clock(uint32_t *hz, unsigned wait_ns)
{
    *hz = scan_hz;
    assert(!wait_ns || wait_ns == 10000);
    if (wait_ns) ++scan_polls;
    else ++scan_reads;
    return scan_tick;
}

static unsigned page_count;
static uint32_t page_color;
static void show(void *context, const uint32_t *image, uint32_t width, uint32_t height,
                 uint64_t id, uint64_t ends)
{
    assert(context == &device && !device.swap.request && !id && !ends);
    assert(image && width == device.state.width && height == device.state.height);
    assert((image[0] & 0xffffff) == page_color);
    ++page_count;
}

static void swap_history(unsigned bits, unsigned lines, unsigned total)
{
    assert(nd2_features4(get(ND2_GPU_FEATURES4), ND2_GLIDE_HISTORY));
    assert(!get(ND2_SWAP_CONTROL) && !get(ND2_SWAP_HISTORY));
    scan_hz = total * 60;
    scan_tick = 65535ull * total + lines - 1;
    put(ND2_SWAP_CONTROL, ND2_HISTORY_START);
    assert(get(ND2_SWAP_CONTROL) == ND2_HISTORY_START && !get(ND2_SWAP_HISTORY));
    unsigned polls = scan_polls;
    put(ND2_QUEUE_FLIP, ND2_DD_FIRST);
    assert(!get(ND2_SWAP_HISTORY) && device.swap.request);
    ++scan_tick;
    assert(get(ND2_SWAP_HISTORY) == 1 && !device.swap.request);
    put(ND2_SCAN, 0);
    assert(get(ND2_SWAP_HISTORY) == 0x10);
    scan_tick = 65536ull * total; // line zero must not count a second time
    put(ND2_SCAN, ND2_DD_FIRST);
    assert(get(ND2_SWAP_HISTORY) == 0x100);
    put(ND2_QUEUE_FLIP, 0);
    put(ND2_SCAN, ND2_DD_FIRST); // cancel the queued flip
    assert(!device.swap.request && get(ND2_SWAP_HISTORY) == 0x100);
    static const unsigned gaps[] = {0, 2, 15, 16, 1, 8, 12, 3, 4, 65536, 0, 10};
    for (unsigned i = 0; i < sizeof gaps / sizeof *gaps; ++i) {
        scan_tick += (uint64_t)total * gaps[i];
        put(ND2_SCAN, i & 1 ? ND2_DD_FIRST : 0);
    }
    assert(get(ND2_SWAP_HISTORY) == 0x18c34f0a && scan_polls == polls);
    put(ND2_SWAP_HISTORY, 0);
    nd2_write(&device, ND2_CONTROL + ND2_SWAP_CONTROL, 1, ND2_HISTORY_STOP & 255);
    assert(get(ND2_SWAP_CONTROL) == ND2_HISTORY_START && get(ND2_SWAP_HISTORY) == 0x18c34f0a);
    put(ND2_SWAP_CONTROL, ND2_HISTORY_STOP);
    assert(!get(ND2_SWAP_CONTROL) && !get(ND2_SWAP_HISTORY));
    put(ND2_SWAP_CONTROL, ND2_HISTORY_START);
    put(ND2_SCAN, 0);
    assert(get(ND2_SWAP_CONTROL) == ND2_HISTORY_START && !get(ND2_SWAP_HISTORY));
    put(ND2_QUEUE_FLIP, ND2_DD_FIRST);
    assert(device.swap.request);
    put(ND2_SWAP_CONTROL, ND2_HISTORY_START);
    assert(!get(ND2_SWAP_CONTROL) && device.swap.request);
    put(ND2_SCAN, 0);
    scan_tick = (uint64_t)UINT32_MAX * total + lines - 1;
    put(ND2_SWAP_CONTROL, ND2_HISTORY_START);
    put(ND2_SWAP_CONTROL, 0);
    ++scan_tick;
    put(ND2_SCAN, ND2_DD_FIRST);
    assert(get(ND2_SWAP_HISTORY) == 1 && device.history.retrace == 0);
    put(24, bits == 16 ? ND2_RGB565 : ND2_XRGB);
    assert(!get(ND2_SWAP_CONTROL));
}

static void scheduled_pages(unsigned bits, unsigned lines, unsigned total)
{
    const unsigned queue = ND2_CONTROL + ND2_QUEUE_FLIP, back = ND2_DD_FIRST;
    const uint32_t last = 0xffff0000u | ND2_RASTER_VALID | (lines - 1);
    assert(get(ND2_QUEUE_FLIP) == ND2_QUEUE_V1);
    device.display_event = observe;
    device.present = show;
    device.present_context = &device;
    memset(events, 0, sizeof events);
    page_count = 0;
    scan_hz = total * 60;
    scan_tick = 65535ull * total + lines - 1;
    scan_polls = 0;
    nd2_write(&device, ND2_BASE, bits / 8, bits == 16 ? 0xf800 : 0xff0000);
    nd2_write(&device, ND2_BASE + back, bits / 8, bits == 16 ? 0x07e0 : 0x00ff00);
    assert((nd2_scanout(&device)[0] & 0xffffff) == 0xff0000);
    device.dirty = false;
    // A partial or unaligned write cannot arm the command, even when
    // the lane would complete a valid offset from a read/modify/write.
    nd2_write(&device, queue, 2, back);
    nd2_write(&device, queue - 1, 4, back << 8);
    put(ND2_QUEUE_FLIP, 0);
    put(ND2_QUEUE_FLIP, 4);
    put(ND2_QUEUE_FLIP, back + 1);
    put(ND2_QUEUE_FLIP, ND2_DD_END - 4);
    assert(!device.swap.request && !get(ND2_GPU_STATE));
    put(ND2_QUEUE_FLIP, back);
    assert(device.swap.request == last && device.swap.target == back);
    assert(nd2_swap_valid(&device.state, 0, device.swap));
    assert(!nd2_swap_valid(&device.state, 0, (ND2Swap){back, last + 1}));
    assert(!nd2_swap_valid(&device.state, 0, (ND2Swap){back, last | ND2_VBLANK}));
    assert(!nd2_swap_valid(&device.state, 0, (ND2Swap){back, 0}));
    assert(!nd2_swap_valid(&device.state, back + 4, device.swap));
    put(ND2_QUEUE_FLIP, back + 4096);
    put(ND2_SCAN, back + 1);
    assert(get(ND2_SCAN) == back && !device.scan_base);
    assert(!nd2_read(&device, ND2_CONTROL + ND2_FLIP_POLL, 2));
    assert(get(ND2_GPU_STATE) == ND2_GPU_FLIP && !scan_polls);
    assert(get(ND2_FLIP_POLL) == ND2_GPU_FLIP && scan_polls == 1);
    assert(command(ND2_RECT) == ND2_INVALID);
    ND2Rect fill = {.version=ND2_RECT_VERSION, .size=sizeof fill, .operation=ND2_RECT_FILL,
                    .bits=bits, .width=1, .height=1, .color=0,
                    .target={0, get(20), get(8), get(12), 0, 0}};
    assert(submit_rect(fill) == ND2_INVALID && device.swap.request == last && scan_polls == 1);
    put(ND2_RECT_PORT, PACKET);
    assert(get(ND2_RECT_PORT) == (ND2_GDI_RESULT | ND2_INVALID));
    assert(device.swap.request == last && scan_polls == 1);
    // Even on the desktop page a queued flip owns both surfaces.
    // This is a valid cosmetic rectangle that would overwrite pixel 0.
    if (bits == 32) {
        const uint32_t outline[] = {0x10000,116,0x11,1,1, 0,0, 0,0, 0,0,0,0, 4,0,0,
                                    0,0,16*8,16*8, 0x112233,0,0x0d0d,0,1,1,0,0,0};
        assert(sizeof outline == 116);
        memcpy(ram + PACKET, outline, sizeof outline);
        assert(command(0x11) == ND2_INVALID);
        put(ND2_OUTPUT_PORT, PACKET);
        assert(get(ND2_OUTPUT_PORT) == (ND2_GDI_RESULT | ND2_INVALID));
        assert(device.swap.request == last && device.swap.target == back);
        assert((nd2_scanout(&device)[0] & 0xffffff) == 0xff0000);
    }
    nd2_frame_end(&device);
    assert(!device.dirty && !page_count && !events[ND2_DISPLAY_FLIP]);
    assert((nd2_scanout(&device)[0] & 0xffffff) == 0xff0000);
    ++scan_tick;
    page_color = 0x00ff00;
    assert(!get(ND2_FLIP_POLL) && scan_polls == 1);
    assert(device.scan_base == back && page_count == 1 && !device.dirty);
    nd2_frame_end(&device);
    assert(!get(ND2_GPU_STATE) && events[ND2_DISPLAY_FLIP] == 1 && page_count == 1);
    // In blank a write can finish immediately. Overlapping visible
    // ranges are rejected even if both start at individually valid bases.
    put(ND2_QUEUE_FLIP, back + 4);
    assert(get(ND2_SCAN) == back && page_count == 1);
    page_color = 0xff0000;
    put(ND2_QUEUE_FLIP, 0);
    assert(!device.scan_base && !device.swap.request && page_count == 2);
    scan_tick = 65535ull * total + 1;
    put(ND2_QUEUE_FLIP, back);
    scan_tick = 65536ull * total; // skipped the entire blank, counter wrapped
    page_color = 0x00ff00;
    nd2_frame_end(&device);
    assert(device.scan_base == back && page_count == 3 && events[ND2_DISPLAY_FLIP] == 3);
    put(ND2_QUEUE_FLIP, 0);
    assert(!get(ND2_SCAN) && get(ND2_GPU_STATE) == ND2_GPU_FLIP);
    scan_tick += lines;
    page_color = 0xff0000;
    assert(get(ND2_RASTER_STATUS) & ND2_VBLANK);
    assert(!device.scan_base && page_count == 4);
    scan_tick += total - lines;
    put(ND2_QUEUE_FLIP, back);
    put(ND2_SCAN, 0); // return to GDI before the edge
    assert(!device.swap.request && !get(ND2_SCAN) && page_count == 4);
    put(ND2_QUEUE_FLIP, back);
    page_color = 0x00ff00;
    scan_hz = 0;
    assert(!get(ND2_GPU_STATE) && page_count == 5 && device.scan_base == back);
    put(ND2_QUEUE_FLIP, 0);
    assert(!device.swap.request);
    scan_hz = total * 60;
    put(ND2_QUEUE_FLIP, 0);
    assert(device.swap.request);
    put(24, device.state.active);
    assert(!device.swap.request && !device.scan_base && events[ND2_DISPLAY_FLIP] == 5);
    if (bits == 32) {
        // The same request can draw after returning to page zero.
        assert(command(0x11) == ND2_OK);
        assert((nd2_scanout(&device)[0] & 0xffffff) == 0x112233);
    }
    device.display_event = NULL;
    device.present = NULL;
    device.present_context = NULL;
}

static void scan_timing(void)
{
    static const unsigned w[] = {640,800,1024,320,320,400,512,640,640,640,960,856,512,400};
    static const unsigned h[] = {480,600,768,200,240,256,384,200,350,400,720,480,256,300};
    static const unsigned n[] = {525,628,806,225,263,270,403,225,449,449,748,497,269,314};
    static const unsigned clocks[] = {800,1056,1344,400,400,528,672,800,800,800,1248,1088,672,528};
    _Static_assert(sizeof w / sizeof *w == 3 + ND2_EXTRA_COUNT, "Keep independent mode expectations");
    assert(device.gpu && !(get(ND2_GPU_FEATURES) & (ND2_RASTER | ND2_WAIT_FLIP)));
    assert(!get(ND2_QUEUE_FLIP));
    assert(!nd2_features4(get(ND2_GPU_FEATURES4), ND2_GLIDE_HISTORY));
    assert(!get(ND2_RASTER_POSITION));
    assert(!get(ND2_RASTER_STATUS) && !get(ND2_RASTER_POLL));
    assert(!nd2_features2(get(ND2_GPU_FEATURES2), ND2_GAME_MODES));
    put(8, 512); put(12, 384); put(16, 16); put(20, 1024); put(24, ND2_RGB565);
    assert(!device.state.active);
    device.display_clock = scan_clock;
    assert(nd2_features2(get(ND2_GPU_FEATURES2), ND2_GAME_MODES));
    assert(nd2_features(get(ND2_GPU_FEATURES), ND2_RASTER | ND2_WAIT_FLIP));
    assert(!get(ND2_FLIP_POLL));
    assert(!get(ND2_RASTER_STATUS) && !get(ND2_RASTER_POLL));
    for (unsigned bits = 16; bits <= 32; bits += 16) {
        for (unsigned i = 0; i < sizeof w / sizeof *w; ++i) {
            put(8, w[i]); put(12, h[i]); put(16, bits); put(20, w[i] * bits / 8);
            if (i >= 3) {
                put(24, 1);
                assert(!device.state.active);
            }
            put(24, bits == 16 ? ND2_RGB565 : ND2_XRGB);
            assert(nd2_valid(&device.state) && device.state.active &&
                   device.state.mode == (i < 3 ? i : 17 + i - 3));
            assert(get(8) == w[i] && get(12) == h[i] && get(16) == bits && get(20) == w[i] * bits / 8);
            ND2State bad = device.state;
            bad.mode = 17 + ND2_EXTRA_COUNT;
            assert(!nd2_valid(&bad));
            scan_hz = 0;
            assert(!get(ND2_RASTER_STATUS) && !get(ND2_RASTER_POSITION));
            put(ND2_SWAP_CONTROL, ND2_HISTORY_START);
            assert(!get(ND2_SWAP_CONTROL));
            scan_hz = 60 * n[i] * 7319;
            scan_polls = scan_reads = 0;
            for (unsigned y = 0; y < n[i]; ++y) {
                uint32_t sample = 0xffff0000u | ND2_RASTER_VALID | y | (y < h[i] ? 0 : ND2_VBLANK);
                scan_tick = (65535ull * n[i] + y) * 7319;
                assert(get(ND2_RASTER_STATUS) == sample);
                assert(get(ND2_RASTER_POSITION) == (sample & 65535));
                scan_tick += 7318;
                assert(get(ND2_RASTER_POLL) == sample);
                assert(get(ND2_RASTER_POSITION) == (((clocks[i] - 1) << 16) | (sample & 65535)));
            }
            ++scan_tick;
            assert(get(ND2_RASTER_STATUS) == ND2_RASTER_VALID);
            put(ND2_RASTER_STATUS, UINT32_MAX);
            put(ND2_RASTER_POLL, UINT32_MAX);
            put(ND2_RASTER_POSITION, UINT32_MAX);
            assert(!nd2_read(&device, ND2_CONTROL + ND2_RASTER_POSITION, 2));
            // A split read must not sample or advance the display clock.
            // Its high byte is the low byte of the static capability word.
            assert(nd2_read(&device, ND2_CONTROL + ND2_RASTER_POSITION + 1, 4) ==
                   (get(ND2_GPU_FEATURES2) << 24));
            assert(!nd2_read(&device, ND2_CONTROL + ND2_RASTER_POLL, 2));
            assert(!nd2_read(&device, ND2_CONTROL + ND2_RASTER_POLL - 1, 4));
            assert(scan_polls == n[i] && scan_reads == 3 * n[i] + 1);
            scan_hz = 235929601; // inexact divisor at 60 Hz
            scan_tick = UINT64_MAX;
            __uint128_t time = (__uint128_t)scan_tick * 60;
            unsigned sample = get(ND2_RASTER_STATUS);
            assert((sample >> 16) == (uint16_t)(time / scan_hz));
            assert((sample & ND2_LINE) == (time * n[i] / scan_hz) % n[i]);
            unsigned x = (time * n[i] * clocks[i] / scan_hz) % clocks[i];
            assert(get(ND2_RASTER_POSITION) == ((x << 16) | (sample & 65535)));
            scheduled_pages(bits, h[i], n[i]);
            swap_history(bits, h[i], n[i]);
            put(24, 2);
            assert(nd2_valid(&device.state) && device.state.mode < 17);
            assert(!get(ND2_RASTER_STATUS));
        }
    }
    put(24, 1);
    assert(!get(ND2_RASTER_STATUS));
    put(24, 2);
    device.display_clock = NULL;
    puts("NPDISP RS: 28 modes at 60 Hz, scheduled flips, 16/32-bit swap history, raster edges, polling and counter wrap OK");
}

static unsigned warms;
static ND2 startup;

static void warm(void)
{
    assert(!startup.gpu_warm);
    ++warms;
}

static void first_frame(void)
{
    startup.gpu_warm = warm;
    nd2_destroy(&startup);
    nd2_frame_begin(&startup);
    assert(!warms);
    for (unsigned i = 1; i <= 2; ++i) {
        startup.gpu_warm = warm;
        nd2_frame_begin(&startup);
        nd2_frame_end(&startup);
        nd2_frame_begin(&startup);
        nd2_frame_end(&startup);
        nd2_destroy(&startup);
        assert(warms == i);
    }
    puts("NPDISP RS: warm the active adapter on its first frame, skip superseded resets");
}

static unsigned drains;
static void drain(void)
{
    ++drains;
}

static void event_wait(void)
{
    assert(device.gpu && !device.fence && !device.gpu_finish);
    unsigned flags = ND2_PS2A | ND2_PS2_STATIC | ND2_PS2_DYNAMIC | ND2_SMOOTH_565 |
                     ND2_ANISOTROPY16 | ND2_TEXTURE_4K | ND2_PROJECTED | ND2_SM30 | ND2_FLOAT_TEXTURES | ND2_FLOAT_TARGETS |
                     ND2_MIXED_TARGETS | ND2_GLIDE_DITHER | ND2_LINES | ND2_POLYGON_FILL | ND2_SMOOTH_LINES;
    assert(nd2_features3(get(ND2_GPU_FEATURES3), flags));
    unsigned a = get(ND2_GPU_FEATURES), b = get(ND2_GPU_FEATURES2), c = get(ND2_GPU_FEATURES3);
    assert(!nd2_features3(c & ~ND2_FLOAT_TEXTURES, ND2_FLOAT_TEXTURES));
    assert(!nd2_features3(c & ~ND2_FLOAT_TARGETS, ND2_FLOAT_TARGETS));
    assert(nd2_features3(c & ~ND2_FLOAT_TARGETS, ND2_FLOAT_TEXTURES));
    assert(!nd2_features3(c & ~ND2_MIXED_TARGETS, ND2_MIXED_TARGETS));
    assert(nd2_features3(c & ~ND2_MIXED_TARGETS, ND2_FLOAT_TARGETS));
    assert(!nd2_features3(c & ~ND2_GLIDE_DITHER, ND2_GLIDE_DITHER));
    assert(nd2_sm30(a,b,c & ~ND2_GLIDE_DITHER));
    assert(!nd2_features3(c & ~ND2_LINES, ND2_LINES));
    assert(!nd2_features3(c & ~ND2_POLYGON_FILL, ND2_POLYGON_FILL));
    assert(nd2_features3(c & ~ND2_POLYGON_FILL, ND2_LINES));
    assert(!nd2_features3(c & ~ND2_SMOOTH_LINES, ND2_LINES | ND2_SMOOTH_LINES));
    assert(!nd2_features3(c & ~ND2_LINES, ND2_LINES | ND2_SMOOTH_LINES));
    assert(!nd2_features3(b, ND2_LINES) && !nd2_features3(~0u, ND2_LINES));
    assert(nd2_sm30(a,b,c & ~ND2_LINES) && nd2_features3(c & ~ND2_LINES, ND2_GLIDE_DITHER));
    assert(nd2_sm30(a,b,c & ~ND2_FLOAT_TEXTURES));
    assert(nd2_sm30(a,b,c) && !nd2_sm30(a,b,b) && !nd2_sm30(a,~0u,c) && !nd2_sm30(0,b,c));
    assert(!nd2_sm30(a & ~ND2_TWO_SIDED,b,c) && !nd2_sm30(a & ~ND2_ADDRESS_MODES,b,c));
    assert(!nd2_sm30(a & ~ND2_USER_CLIP,b,c) && !nd2_sm30(a,b & ~ND2_VOLUME,c));
    assert(!nd2_sm30(a,b & ~ND2_VERTEX_FORMATS,c) && !nd2_sm30(a,b & ~ND2_VS2X,c));
    for (unsigned bit=1; bit<=ND2_SM30; bit*=2)
        assert(nd2_sm30(a,b,c & ~bit) == (bit == ND2_SMOOTH_565));
    assert(nd2_read(&device, ND2_CONTROL + ND2_GPU_FEATURES3 - 3, 4) == (flags << 24));
    assert(!nd2_features3(get(ND2_GPU_FEATURES), ND2_PS2A));
    assert(!nd2_features3(get(ND2_GPU_FEATURES2), ND2_PS2A));
    assert(!nd2_features3(0, ND2_PS2A) && !nd2_features3(~0u, ND2_PS2A));
    assert(nd2_features2(get(ND2_GPU_FEATURES2), ND2_VERTEX_FORMATS));
    assert(!nd2_features2(get(ND2_GPU_FEATURES2), ND2_QUERY_EVENT) && !get(ND2_GPU_WAIT));
    device.gpu_finish = drain;
    uint32_t features = get(ND2_GPU_FEATURES2);
    assert(nd2_features2(features, ND2_VERTEX_FORMATS | ND2_QUERY_EVENT));
    put(ND2_GPU_WAIT, 1);
    for (unsigned n = 1; n <= 4; n *= 2) {
        for (int dx = 1 - (int)n; dx < 4; ++dx) {
            if (!dx && n == 4) continue;
            uint32_t expected = dx < 0 ? features >> (8 * (4 + dx)) : 0;

            assert(nd2_read(&device, ND2_CONTROL + ND2_GPU_WAIT + dx, n) == expected);
        }
    }
    assert(!drains);
    // A submission can have staged work even when no fence is pending.
    assert(get(ND2_GPU_WAIT) == ND2_GPU_IDLE && drains == 1);
    ND2Fence pending = {0};
    device.fence = &pending;
    assert(!get(ND2_GPU_WAIT) && drains == 2 && device.fence == &pending);
    device.fence = NULL;
    device.gpu_finish = NULL;
    puts("NPDISP RS: only a full aligned GPU wait drains work, unfinished fences never report idle");
}

static unsigned bind_linear(ND2Lfb p)
{
    memcpy(ram + PACKET, &p, sizeof p);
    return command(ND2_LFB_BEGIN);
}

static void linear_texture_heap(void)
{
    assert(nd2_create(&device, page, ram));
    device.ddb = true;
    assert(nd2_expand_vram(&device));
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    pixels = device.pixels;
    enum { W = 640, H = 480, ROW = 2 * ND2_LFB_PITCH21, SIZE = ROW * H,
           TOP = ND2_TEXTURE_END - SIZE, RGB = 4 << 20 };
    put(8, W); put(12, H); put(16, 16); put(20, W*2); put(24, ND2_RGB565);
    ND2Lfb p = {.version=ND2_LFB_RAW, .window=TOP, .stride=ROW, .width=W, .height=H,
                .color=RGB, .pitch=2*W, .right=W, .bottom=H, .test=7, .src=4, .write_rgb=1};
    for (unsigned i = 0; i < 6; ++i) {
        ND2Lfb bad = p;
        if (i == 0) bad.window += 4;
        if (i == 1) bad.window = ND2_SIZE - 4;
        if (i == 2) bad.window = ND2_DDB_FIRST;
        if (i == 3) bad.color = ND2_SIZE;
        if (i == 4) { bad.version = ND2_LFB_READ_RGB; bad.readback = TOP + 4; }
        if (i == 5) { bad.version = ND2_LFB_READ_RGB; bad.readback = TOP - 4; }
        assert(bind_linear(bad) == ND2_INVALID && !device.lfb.window);
    }
    uint16_t *rgb = (uint16_t *)((uint8_t *)pixels + RGB);
    rgb[0] = 0x07e0;
    rgb[W*H-1] = 0xf800;
    unsigned last = (H-1)*ROW + (W-1)*2;
    assert(bind_linear(p) == ND2_OK);
    assert(nd2_read(&device, ND2_BASE + TOP, 2) == 0x07e0);
    assert(nd2_read(&device, ND2_BASE + TOP + last, 2) == 0xf800);
    uint32_t pair = 0x001ff800;
    assert(nd2_copy_forward(&device, ND2_BASE + TOP, (const uint8_t *)&pair, 4));
    assert(rgb[0] == 0xf800 && rgb[1] == 31);
    assert(!nd2_copy_forward(&device, ND2_BASE + TOP, (const uint8_t *)rgb, 4));
    assert(command(ND2_LFB_END) == ND2_OK);
    p.version = ND2_LFB_READ_RGB;
    p.window = ND2_SIZE;
    p.readback = TOP - SIZE;
    assert(bind_linear(p) == ND2_OK);
    nd2_write(&device, ND2_BASE + p.window + last, 2, 31);
    assert(rgb[W*H-1] == 31 && nd2_read(&device, ND2_BASE + p.readback + last, 2) == 31);
    assert(device.written <= ND2_SIZE && command(ND2_LFB_END) == ND2_OK);
    for (unsigned i = 0; i < ND2_EXTRA_PAGES; ++i) {
        unsigned at = ND2_SIZE + i * ND2_PAGE;
        bool expected = (at >= TOP && at < ND2_TEXTURE_END) ||
                        i == last / ND2_PAGE || i == (p.readback + last - ND2_SIZE) / ND2_PAGE;
        assert(((device.vram->bits[i / 64] >> (i % 64)) & 1) == expected);
    }
    nd2_destroy(&device);
    puts("RS-GPU LFB: sparse seeds, paired readback, heap boundaries and ordered copies OK");
}

static void linear_1555(void)
{
    enum { W = 640, H = 480, WIN = 16 << 20, RGB = 4 << 20, Z = 8 << 20 };
    const unsigned address = ND2_BASE + WIN;
    uint16_t *rgb = (uint16_t *)((uint8_t *)pixels + RGB);
    uint16_t *z = (uint16_t *)((uint8_t *)pixels + Z);
    ND2Lfb p = {.version=ND2_LFB_1555, .window=WIN, .stride=4096, .format=5,
                .width=W, .height=H, .color=RGB, .pitch=1280, .z=Z, .z_pitch=1296,
                .right=W, .bottom=H, .alpha=255, .compare=1, .test=7, .src=4,
                .write_rgb=1, .write_z=1, .depth=0x1234, .mode=1};
    put(24, 2);
    put(8, W); put(12, H); put(16, 16); put(20, W*2); put(24, ND2_RGB565);
    assert(bind_linear(p) == ND2_INVALID);
    assert(!nd2_lfb_active_valid(&device, &device.state, 0, false, &p));
    assert(command(ND2_1555_ON) == ND2_OK);
    assert(nd2_lfb_active_valid(&device, &device.state, 0, true, &p));
    for (unsigned i = 0; i < 6; ++i) {
        ND2Lfb q = p;
        if (!i) q.version = ND2_LFB_REPLY;
        if (i == 1) q.dither = 7;
        if (i == 2) q.dither = 16;
        if (i == 3) { q.mode = ND2_LFB_AUX_ALPHA; q.compare = 7; }
        if (i == 4 || i == 5) {
            q.version = i == 4 ? ND2_LFB_READ_RGB : ND2_LFB_READ_Z;
            q.readback = WIN + 4096 * H;
            assert(nd2_lfb_active_valid(&device, &device.state, 0, false, &q));
        }
        assert(!nd2_lfb_active_valid(&device, &device.state, 0, true, &q));
        assert(bind_linear(q) == ND2_INVALID);
    }
    assert(bind_linear(p) == ND2_OK);
    assert(command(ND2_1555_OFF) == ND2_INVALID && device.argb1555);
    z[0] = z[1] = 0x3210;
    nd2_write(&device, address, 4, 0x7f00ff00);
    nd2_write(&device, address + 4, 4, 0x80ff0000);
    assert(rgb[0] == 0x03e0 && rgb[1] == 0xfc00 && z[0] == 0x1234 && z[1] == 0x1234);
    nd2_write(&device, address, 4, 0xffff00ff);
    assert(rgb[0] == 0x03e0 && command(ND2_LFB_END) == ND2_OK);
    p.mode = p.write_z = 0;
    p.src = 3; p.dst = 7; // DST_ALPHA, ONE_MINUS_DST_ALPHA
    for (unsigned i = 0; i < 4; ++i) {
        p.dither = i << 2;
        assert(bind_linear(p) == ND2_OK);
        rgb[0] = 0x03e0; rgb[1] = 0x83e0;
        nd2_write(&device, address, 4, 0xffff0000);
        nd2_write(&device, address + 4, 4, 0x00ff0000);
        assert(rgb[0] == (i & 1 ? 0x03e0 : 0x83e0));
        assert(rgb[1] == (i & 2 ? 0xfc00 : 0x7c00));
        assert(z[0] == 0x1234 && z[1] == 0x1234);
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    // Independent 15bpp equations. The old opaque green contributes
    // its alpha before the separate one-bit result is quantized.
    for (unsigned c = 0; c < 3; ++c) for (unsigned a = 0; a < 3; ++a) {
        p.src = p.dst = 4;
        p.dither = ND2_LFB_H5 | (c << 4) | (a << 6) | 8;
        assert(bind_linear(p) == ND2_OK);
        rgb[0] = 0x83e0;
        nd2_write(&device, address, 4, 0x40ff0000);
        unsigned color = c == 0 ? 0x7fe0 : c == 1 ? 0x7c00 : 0x03e0;
        assert(rgb[0] == (color | (a == 1 ? 0 : 0x8000)) && z[0] == 0x1234);
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    p.version = ND2_LFB_RAW1555;
    p.dither = p.dst = 0; p.src = 4;
    p.format = 2;
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 1);
    for (unsigned i = 0; i < 16; ++i) {
        p.layout = i;
        rgb[0] = 0x801f;
        assert(bind_linear(p) == ND2_OK);
        unsigned at = address + ((!!(i & 4) ^ !!(i & 8)) * 2);
        uint16_t c = i & 1 ? 0x7c00 : 31;
        c = i & 2 ? (c << 1) | 1 : c | 0x8000;
        if (i & 4) c = __builtin_bswap16(c);
        assert(nd2_read(&device, at, 2) == c);
        nd2_write(&device, at, 2, (uint16_t)~c);
        assert(rgb[0] == 0x7fe0 && get(ND2_STIPPLE_DATA) == 1);
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    assert(get(ND2_PIXELS_OUT) == 16);
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);
    p.write_z = 1; p.layout = 0;
    p.alpha = 0;
    for (unsigned i = 12; i <= 14; ++i) {
        p.format = i;
        rgb[0] = 0x83e0;
        z[0] = 0x1234;
        assert(bind_linear(p) == ND2_OK);
        unsigned c = i == 12 ? 0x07e0 : i == 13 ? 0x03e0 : 0x83e0;
        assert(nd2_read(&device, address, 4) == (0x12340000 | c));
        nd2_write(&device, address + 2, 2, 0x4567);
        assert(rgb[0] == 0x83e0 && z[0] == 0x4567);
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    assert(command(ND2_1555_OFF) == ND2_OK);
}

static void raw_argb(ND2Lfb p, uint32_t *rgb, uint32_t *z)
{
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_GLIDE_RAW32));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 31, ND2_GLIDE_RAW32));
    unsigned address = ND2_BASE + p.window;
    p.version = ND2_LFB_RAW32;
    p.mode = p.write_z = 0;
    p.wide = (ND2Lfb32){.alpha_func=7, .rgb_src=4, .alpha_src=4};
    unsigned saved = rgb[0] = 0xc1ff0000;
    for (unsigned i = 0; i < 17; ++i) {
        ND2Lfb q = p;
        switch (i) {
        case 0: q.format = 12; break;
        case 1: q.format = 8; break;
        case 2: q.format = 15; break;
        case 3: q.format = 3; break;
        case 4: q.write_rgb = 7; break;
        case 5: q.write_z = 1; break;
        case 6: q.mode = 1; break;
        case 7: q.left = 1; break;
        case 8: --q.bottom; break;
        case 9: q.chroma = 1; break;
        case 10: q.fog = 1; break;
        case 11: q.dither = 1; break;
        case 12: q.wide.stencil = 1; break;
        case 13: q.wide.alpha_func = 2; break;
        case 14: q.wide.rgb_src = 1; break;
        case 15: q.wide.alpha_dst = 1; break;
        case 16: q.wide.rgb_op = 1; break;
        }
        assert(!nd2_lfb_active_valid(&device, &device.state, 0, false, &q));
        assert(bind_linear(q) == ND2_INVALID && !device.lfb.window && rgb[0] == saved);
    }
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 1);
    unsigned writes = 0;
    for (unsigned i = 0; i < 5; ++i) for (unsigned origin = 0; origin < 2; ++origin)
    for (unsigned layout = 0; layout < 16; ++layout) {
        p.layout = layout;
        p.origin = origin;
        p.format = i < 3 ? i : i + 1;
        unsigned size = i < 3 ? 2 : 4;
        unsigned swap = size == 2 && (!!(layout & 4) != !!(layout & 8));
        unsigned dst = address + (origin ? p.height-1 : 0)*p.stride;
        rgb[0] = saved;
        rgb[1] = 0x55271639;
        rgb[2] = 0x1bc0a527;
        z[0] = z[1] = 0xa9738c54;
        unsigned red = layout & 1 ? 0xff : 0xff0000;
        if (size == 2) {
            red = layout & 1 ? 31 : i ? 0x7c00 : 0xf800;
            if (i && (layout & 2)) red = (red << 1) | (i == 2);
            else if (i == 2) red |= 0x8000;
            if (layout & 4) red = __builtin_bswap16((uint16_t)red);
        } else {
            if (i == 4) red |= 0xc1000000;
            if (layout & 2) red = (red << 8) | (red >> 24);
            if (layout & 8) red = (red << 16) | (red >> 16);
            if (layout & 4) red = __builtin_bswap32(red);
        }
        assert(bind_linear(p) == ND2_OK);
        assert(nd2_read(&device, dst + swap*size, size) == red);
        assert(get(ND2_PIXELS_OUT) == writes && rgb[1] == 0x55271639);
        unsigned at = dst + (swap ^ 1)*size;
        nd2_write(&device, at, size, red);
        nd2_write(&device, at, size, red);
        writes += 2;
        assert(command(ND2_LFB_END) == ND2_OK);
        assert(rgb[0] == saved && rgb[2] == 0x1bc0a527);
        assert(rgb[1] == (i == 4 ? saved : i == 2 ? 0xffff0000 : 0x80ff0000));
        assert(z[0] == 0xa9738c54 && z[1] == z[0] && get(ND2_STIPPLE_DATA) == 1);
        assert(!get(ND2_PIXELS_IN) && !get(ND2_ALPHA_FAIL) && !get(ND2_CHROMA_FAIL) &&
               !get(ND2_Z_FAIL) && get(ND2_PIXELS_OUT) == writes);
    }
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);
    assert(writes == 320);
    puts("RS-GPU ARGB raw colour locks: 160 initial mappings, 320 stores, 17 invalid requests OK");
}

static void raw_argb_depth(ND2Lfb p, uint32_t *rgb, uint32_t *z)
{
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_GLIDE_RAW_Z32));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 255, ND2_GLIDE_RAW_Z32));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_DEPTH_TEXTURES | ND2_PACKED_SHADOWS));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 511, ND2_PACKED_SHADOWS));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_FLOAT_DEPTH));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 1023, ND2_FLOAT_DEPTH));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_FLOAT_DEPTH | ND2_DEPTH_TEXTURES | ND2_FLOAT_SHADOW));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 2047, ND2_FLOAT_SHADOW));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_D24FS8));
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_D32 | ND2_D32_SHADOW));
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_SIGNED_VOLUMES));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | ND2_GLIDE_WINDOW565, ND2_SIGNED_VOLUMES));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 16383, ND2_D24FS8));
    assert(nd2_features7(get(ND2_GPU_FEATURES7), ND2_D24FS8 | ND2_DEPTH_TEXTURES | ND2_D24FS8_SHADOW));
    assert(!nd2_features7(ND2_FEATURE_TAG7 | 32767, ND2_D24FS8_SHADOW));
    p.version = ND2_LFB_RAW_Z32;
    p.mode = p.write_rgb = 0;
    p.format = 8;
    p.wide = (ND2Lfb32){.alpha_func=7, .rgb_src=4, .alpha_src=4};
    z[0] = 0x12345678;
    rgb[0] = 0x87654321;
    for (unsigned i = 0; i < 16; ++i) {
        ND2Lfb q = p;
        switch (i) {
        case 0: q.version = ND2_LFB_RAW32; break;
        case 1: q.format = 5; q.write_rgb = 15; break;
        case 2: q.format = 12; break;
        case 3: q.write_rgb = 15; break;
        case 4: q.format = 14; q.write_rgb = 7; break;
        case 5: q.write_z = 0; break;
        case 6: q.mode = 1; break;
        case 7: q.top = 1; break;
        case 8: q.z = q.z_pitch = 0; break;
        case 9: q.z = q.window; break;
        case 10: q.z = q.color; break;
        case 11: q.z_pitch = 1280; break;
        case 12: q.wide.stencil = 1; break;
        case 13: q.wide.alpha_op = 1; break;
        case 14: q.format = 15; q.write_rgb = 15; break;
        case 15: q.format = 7; break;
        }
        assert(!nd2_lfb_active_valid(&device, &device.state, 0, false, &q));
        assert(bind_linear(q) == ND2_INVALID && !device.lfb.window);
        assert(z[0] == 0x12345678 && rgb[0] == 0x87654321);
    }

    put(ND2_STATS_CONTROL, ND2_STATS_START);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 1);
    unsigned writes = 0;
    for (unsigned i = 0; i < 5; ++i) for (unsigned origin = 0; origin < 2; ++origin)
    for (unsigned layout = 0; layout < 16; ++layout) {
        p.format = i < 3 ? i + 12 : i == 3 ? 8 : 15;
        p.write_rgb = i < 3 ? 15 : 0;
        p.layout = layout;
        p.origin = origin;
        unsigned size = i == 4 ? 2 : 4;
        unsigned swap = size == 2 && (!!(layout & 4) != !!(layout & 8));
        unsigned at = ND2_BASE + p.window + (origin ? p.height-2 : 1)*p.stride;
        uint32_t *c = rgb + p.pitch/4, *d = z + p.z_pitch/4;
        c[0] = 0xc1fb0307; c[1] = 0x55271639; c[2] = 0x1bc0a527;
        d[0] = 0x12457839; d[1] = 0xd16f8c54; d[2] = 0x654321ab;
        unsigned seed, value;
        if (i < 3) {
            unsigned red = layout & 1 ? 31 : i ? 0x7c00 : 0xf800;
            if (i && (layout & 2)) red = (red << 1) | (i == 2);
            else if (i == 2) red |= 0x8000;
            seed = 0x12450000 | red;
            // Change depth on pixel 0 and colour on pixel 1. The
            // unused X bit of 555 does not constitute a colour edit.
            if (i == 1) red |= layout & 2 ? 1 : 0x8000;
            value = 0xd16f0000 | red;
        } else {
            seed = i == 3 ? d[0] : d[0] >> 16;
            value = i == 3 ? 0xd16f7ea2 : 0xd16f;
        }
        if (size == 4 && (layout & 8)) {
            seed = (seed >> 16) | (seed << 16);
            value = (value >> 16) | (value << 16);
        }
        if (layout & 4) {
            seed = size == 4 ? __builtin_bswap32(seed) : __builtin_bswap16((uint16_t)seed);
            value = size == 4 ? __builtin_bswap32(value) : __builtin_bswap16((uint16_t)value);
        }
        assert(bind_linear(p) == ND2_OK && get(ND2_PIXELS_OUT) == writes);
        assert(nd2_read(&device, at + swap*size, size) == seed);
        nd2_write(&device, at + swap*size, size, value);
        nd2_write(&device, at + (swap^1)*size, size, value);
        nd2_write(&device, at + (swap^1)*size, size, value);
        writes += 3;
        assert(command(ND2_LFB_END) == ND2_OK);
        assert(c[0] == 0xc1fb0307 && c[2] == 0x1bc0a527 && d[2] == 0x654321ab);
        assert(c[1] == (i >= 3 ? 0x55271639 : i == 2 ? 0xffff0000 : 0x80ff0000));
        assert(d[0] == (i == 3 ? 0xd16f7e39 : 0xd16fd139));
        assert(d[1] == (i < 3 ? 0xd16f8c54 : i == 3 ? 0xd16f7e54 : 0xd16fd154));
        assert(get(ND2_STIPPLE_DATA) == 1 && !get(ND2_PIXELS_IN) && !get(ND2_ALPHA_FAIL) &&
               !get(ND2_CHROMA_FAIL) && !get(ND2_Z_FAIL) && get(ND2_PIXELS_OUT) == writes);
    }
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);
    assert(writes == 480);
    puts("RS-GPU ARGB raw AUX and colour/Z: 160 mappings, 480 stores, 16 invalid requests OK");
}

static void linear_argb(void)
{
    enum { W = 640, H = 480, WIN = 16 << 20, RGB = 4 << 20, Z = 8 << 20 };
    const unsigned address = ND2_BASE + WIN;
    uint32_t *rgb = (uint32_t *)((uint8_t *)pixels + RGB);
    uint32_t *z = (uint32_t *)((uint8_t *)pixels + Z);
    ND2Lfb p = {.version=ND2_LFB_ARGB, .window=WIN, .stride=4096, .format=5,
                .width=W, .height=H, .color=RGB, .pitch=2560, .z=Z, .z_pitch=2592,
                .right=W, .bottom=H, .alpha=128, .depth=0x123456,
                .mode=1, .compare=3, .write_z=1, .write_rgb=15,
                .wide={.alpha_func=7, .stencil=1, .st_func=7, .st_pass=6, .st_write=255,
                       .rgb_src=1, .rgb_dst=5, .alpha_src=4, .constant=0xff112233}};
    assert(nd2_features5(get(ND2_GPU_FEATURES5), ND2_GLIDE_LFB32));
    assert(nd2_features5(get(ND2_GPU_FEATURES5), ND2_D24X4S4));
    assert(nd2_features5(get(ND2_GPU_FEATURES5), ND2_GLIDE_BIG));
    assert(nd2_features5(get(ND2_GPU_FEATURES5), ND2_DEPTH_COPY));
    assert(!nd2_features5(ND2_FEATURE_TAG4 | ND2_DEPTH_COPY, ND2_DEPTH_COPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_GLIDE_BIG, ND2_DEPTH_COPY));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_D24X4S4, ND2_GLIDE_BIG));
    assert(!nd2_features5(ND2_FEATURE_TAG4 | ND2_GLIDE_BIG, ND2_GLIDE_BIG));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_GLIDE_LFB32, ND2_D24X4S4));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | ND2_GLIDE_Z24, ND2_GLIDE_LFB32));
    put(8, W); put(12, H); put(16, 16); put(20, W*2); put(24, ND2_RGB565);
    assert(bind_linear(p) == ND2_INVALID && !nd2_lfb_active_valid(&device, &device.state, 0, false, &p));
    put(16, 32); put(20, W*4); put(24, ND2_XRGB);
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_GLIDE_WINDOW_PIPE));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | ND2_D32_SHADOW, ND2_GLIDE_WINDOW_PIPE));
    {
        // A 391x225 window on a 640x480 display. The bottom-right
        // colour and depth have different pitches. No screen alias.
        ND2Lfb w = p;
        w.version = ND2_LFB_WINDOW32;
        w.width = w.right = 391;
        w.height = w.bottom = 225;
        w.origin = 1;
        unsigned dst = (w.height-1) * w.pitch / 4 + w.width-1;
        unsigned aux = (w.height-1) * w.z_pitch / 4 + w.width-1;
        pixels[dst] = rgb[dst+1] = z[aux+1] = 0x12344321;
        rgb[dst] = 0xff0000ff;
        z[aux] = 0xfffffffe;
        assert(nd2_lfb_active_valid(&device, &device.state, 0, false, &w));
        assert(!nd2_lfb_active_valid(&device, &device.state, 3u<<20, false, &w));
        assert(bind_linear(w) == ND2_OK);
        put(ND2_SCAN, RGB);
        assert(!get(ND2_SCAN));
        for (unsigned i = 0; i < 2; ++i) nd2_write(&device, address + 390*4, 4, 0x80ff0000);
        assert(rgb[dst] == 0x80c0003f && z[aux] == 0x12345600);
        assert(pixels[dst] == 0x12344321 && rgb[dst+1] == 0x12344321 && z[aux+1] == 0x12344321);
        assert(command(ND2_LFB_END) == ND2_OK);
        for (unsigned i = 0; i < 10; ++i) {
            ND2Lfb bad = w;
            switch (i) {
            case 0: bad.color = 0; break;
            case 1: bad.color = 3 * 1024 * 1024 - 4; break;
            case 2: bad.window = bad.color; break;
            case 3: bad.right++; break;
            case 4: bad.z = bad.color; break;
            case 5: bad.version = ND2_LFB_ARGB; break;
            case 6: bad.width = 1025; break;
            case 7: bad.height = ND2_WINDOW_ROWS + 1; break;
            case 8: bad.format = 0; bad.layout = 4; break;
            case 9: bad.format = 15; bad.layout = 8; break;
            }
            assert(bind_linear(bad) == ND2_INVALID && !device.lfb.window);
        }
        w.format = 0;
        assert(bind_linear(w) == ND2_OK && command(ND2_LFB_END) == ND2_OK);
    }
    assert(nd2_lfb_active_valid(&device, &device.state, RGB, false, &p));
    assert(!nd2_lfb_active_valid(&device, &device.state, RGB + 4, false, &p));
    assert(!nd2_lfb_active_valid(&device, &device.state, Z, false, &p));
    assert(!nd2_lfb_active_valid(&device, &device.state, WIN, false, &p));
    for (unsigned i = 0; i < 32; ++i) {
        ND2Lfb q = p;
        switch (i) {
        case 0: q.version = ND2_LFB_REPLY; break;
        case 1: q.version = ND2_LFB_RAW; break;
        case 2: q.window = 4; break;
        case 3: q.window = UINT32_MAX - 3; break;
        case 4: q.stride = 2048; break;
        case 5: q.pitch -= 4; break;
        case 6: q.color = WIN - 4; break;
        case 7: q.z = RGB + 4; break;
        case 8: q.z_pitch = 1280; break;
        case 9: q.z = WIN + (H-1)*p.stride; break;
        case 10: q.z = q.z_pitch = 0; break;
        case 11: q.format = 7; break;
        case 12: q.depth = 0x1000000; break;
        case 13: q.mode = ND2_LFB_AUX_ALPHA; break;
        case 14: q.write_rgb = 16; break;
        case 15: q.chroma = ND2_LFB_RANGE; q.key = 1; break;
        case 16: q.fog = ND2_LFB_MULT2; break;
        case 17: q.layout = 16; break;
        case 18: q.origin = 2; break;
        case 19: q.wide.alpha_func = 8; break;
        case 20: q.wide.st_func = 8; break;
        case 21: q.wide.st_fail = 8; break;
        case 22: q.wide.st_zfail = 8; break;
        case 23: q.wide.st_pass = 8; break;
        case 24: q.wide.rgb_src = 10; break;
        case 25: q.wide.rgb_dst = 16; break;
        case 26: q.wide.alpha_src = 6; break;
        case 27: q.wide.alpha_dst = 15; break;
        case 28: q.wide.rgb_op = 3; break;
        case 29: q.wide.alpha_op = 3; break;
        case 30: q.wide.stencil = 2; break;
        case 31: q.width = 0; break;
        }
        assert(!nd2_lfb_active_valid(&device, &device.state, 0, false, &q));
        assert(bind_linear(q) == ND2_INVALID && !device.lfb.window);
    }

    raw_argb(p, rgb, z);
    raw_argb_depth(p, rgb, z);

    // Repeat identical stores with different strides. A second blend
    // must see the first result, including the wrapped stencil byte.
    uint32_t *row = rgb + W, *aux = z + 648;
    row[1] = 0xff0000ff;
    aux[1] = 0xfffffffe;
    assert(bind_linear(p) == ND2_OK && bind_linear(p) == ND2_INVALID);
    put(ND2_SCAN, WIN);
    assert(!get(ND2_SCAN));
    nd2_write(&device, address + 4100, 4, 0x80ff0000);
    assert(row[1] == 0x8080007f && aux[1] == 0x123456ff);
    nd2_write(&device, address + 4100, 4, 0x80ff0000);
    assert(row[1] == 0x80c0003f && aux[1] == 0x12345600);
    assert(command(ND2_LFB_END) == ND2_OK);

    // A clipped, keyed or alpha-rejected fragment cannot alter stencil.
    // Stencil-fail, Z-fail and pass each have distinct masked operations.
    ND2Lfb q = p;
    q.left = 1;
    q.right = 6;
    q.chroma = ND2_LFB_RANGE | 0xeeeeee;
    q.key = 0xaaaaaa;
    q.wide.alpha_func = 4;
    q.wide.alpha_ref = 4;
    q.wide.st_func = 2;
    q.wide.st_ref = 0x57;
    q.wide.st_read = 0xf0;
    q.wide.st_write = 15;
    q.wide.st_fail = 2;
    q.wide.st_zfail = 5;
    q.write_rgb = 5;
    uint32_t line[] = {0xff112233,0xffeeeeee,0x04112233,0xff112233,0xff112233,0xff112233,0xff112233};
    for (unsigned i = 0; i < 7; ++i) {
        rgb[i] = 0x76543210;
        z[i] = i == 3 ? 0x44444420 : i == 4 ? 0x12345552 : 0x1234575f;
    }
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    assert(get(ND2_STATS_CONTROL) == ND2_STATS_START);
    assert(get(ND2_STIPPLE_CONTROL) == ND2_STIPPLE_TAG && !get(ND2_STIPPLE_DATA));
    assert(bind_linear(q) == ND2_OK);
    assert(nd2_copy_forward(&device, address, (const uint8_t *)line, sizeof line));
    assert(!get(ND2_PIXELS_IN) && get(ND2_CHROMA_FAIL) == 1 && get(ND2_Z_FAIL) == 1 &&
           get(ND2_ALPHA_FAIL) == 1 && get(ND2_PIXELS_OUT) == 1);
    for (unsigned i = 0; i < 7; ++i) {
        assert(rgb[i] == (i == 5 ? 0x76113233 : 0x76543210));
        assert(z[i] == (i == 3 ? 0x44444427 : i == 4 ? 0x1234555d : i == 5 ? 0x12345650 : 0x1234575f));
    }
    assert(command(ND2_LFB_END) == ND2_OK);

    // The mask runs before the stencil operation and does not change
    // the counters. A write to the pattern port during the lock is ignored.
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 0x40000001);
    z[5] = 0x1234575f;
    assert(bind_linear(q) == ND2_OK);
    put(ND2_STIPPLE_DATA, ~0u);
    nd2_write(&device, address+5*4, 4, 0xff559977);
    assert(z[5] == 0x1234575f && get(ND2_PIXELS_OUT) == 1 && get(ND2_STIPPLE_DATA) == 0x80000002);
    nd2_write(&device, address+5*4, 4, 0xff112233);
    assert(z[5] == 0x12345650 && get(ND2_PIXELS_OUT) == 2 && get(ND2_STIPPLE_DATA) == 5);
    assert(command(ND2_LFB_END) == ND2_OK);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG);
    assert(!get(ND2_STIPPLE_DATA));
    // A covered pixel still passes when RGB is disabled. Check the
    // stencil write and keep both clipped pixels out of the counters.
    q.write_rgb = 0;
    z[5] = 0x1234575f;
    assert(bind_linear(q) == ND2_OK);
    nd2_write(&device, address+5*4, 4, 0xff559977);
    assert(get(ND2_PIXELS_OUT) == 3 && z[5] == 0x12345650 && rgb[5] == 0x76113233);
    assert(command(ND2_LFB_END) == ND2_OK);
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);

    // Compare against the constant but store the Z from the pixel.
    // The fractional byte of Z32 cannot leak into the stencil plane.
    q = p;
    q.mode = 3;
    q.origin = 1;
    q.wide.rgb_src = 4;
    q.wide.rgb_dst = q.wide.stencil = 0;
    unsigned at = address + (H - 1)*p.stride;
    const unsigned formats[] = {0,1,2,4,5,8,12,13,14,15};
    const uint32_t input[] = {0xf800,0x7c00,0xfc00,0x80ff0000,0xffff0000,0xaf239406,
                              0xcdeff800,0xcdef7c00,0xcdeffc00,0xfedc};
    for (unsigned i = 0; i < 10; ++i) {
        q.format = formats[i];
        rgb[0] = 0;
        z[0] = 0x123456bd;
        assert(bind_linear(q) == ND2_OK);
        nd2_write(&device, at, i < 3 || i == 9 ? 2 : 4, input[i]);
        assert(rgb[0] == (i == 5 || i == 9 ? 0x80112233 :
                          i == 2 || i == 4 || i == 8 ? 0xffff0000 : 0x80ff0000));
        assert(z[0] == (i < 5 ? 0x123456bd : i == 5 ? 0xaf2394bd : i == 9 ? 0xfedcfebd : 0xcdefcdbd));
        assert(command(ND2_LFB_END) == ND2_OK);
    }

    // No auxiliary attachment. Pre-fog destination weight, independent
    // reverse alpha subtraction, byte reversal and RGB lane order.
    q = p;
    q.z = q.z_pitch = q.mode = q.write_z = q.wide.stencil = 0;
    q.layout = 5;
    q.fog = 1;
    q.fog_color = 0xffffff;
    q.wide.rgb_src = 0;
    q.wide.rgb_dst = 15;
    q.wide.alpha_dst = 4;
    q.wide.alpha_op = 2;
    rgb[0] = 0xff80ff00;
    assert(bind_linear(q) == ND2_OK);
    nd2_write(&device, address, 4, 0x8040ff7f);
    assert(rgb[0] == 0x80404000);
    assert(command(ND2_LFB_END) == ND2_OK);
    q.format = 8;
    assert(bind_linear(q) == ND2_INVALID);
    q.format = 5;
    q.layout = 0;
    q.fog = 0;
    q.wide.rgb_src = 8;
    q.wide.rgb_dst = 9;
    q.wide.rgb_op = 1;
    rgb[0] = 0xff0000ff;
    assert(bind_linear(q) == ND2_OK);
    nd2_write(&device, address, 4, 0xff8040ff);
    assert(rgb[0] == 0x004010ff);
    put(24, 2);
    assert(!device.lfb.window);
    puts("RS-GPU ARGB LFB: all 10 input formats, D24S8, separate blending, channel masks and resume checks OK");
}

static void linear_writes(void)
{
    enum { W = 640, H = 480, WIN = 16 << 20, RGB = 4 << 20, Z = 8 << 20 };
    const unsigned address = ND2_BASE + WIN;
    ND2Lfb p = {.version=ND2_LFB_REPLY, .window=WIN, .stride=4096, .format=5,
                .width=W, .height=H, .color=RGB, .pitch=1280, .z=Z, .z_pitch=1296,
                .right=W, .bottom=H, .alpha=255, .compare=1, .test=7, .src=1,
                .dst=5, .write_rgb=1};
    assert(nd2_features2(get(ND2_GPU_FEATURES2), ND2_PIXEL_PIPE | ND2_LFB_READBACK | ND2_VOLUME | ND2_GLIDE_TMU |
                         ND2_AUTOGEN | ND2_VOLUME_FORMATS | ND2_VS2X | ND2_GLIDE_FOG | ND2_TABLE_FOG | ND2_PS2B));
    put(24, 2);
    assert(bind_linear(p) == ND2_UNSUPPORTED);
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    assert(!get(ND2_STATS_CONTROL));
    put(8, W); put(12, H); put(16, 16); put(20, W*2); put(24, ND2_RGB565);
    blocked = ND2_PAGE;
    assert(bind_linear(p) == ND2_INVALID && !device.lfb.window);
    blocked = UINT32_MAX;
    assert(nd2_features4(get(ND2_GPU_FEATURES4), ND2_GLIDE_AUX_ALPHA));
    for (unsigned i = 0; i < 31; ++i) {
        ND2Lfb q = p;
        switch (i) {
        case 0: q.window = 0; break;
        case 1: q.window = UINT32_MAX - 3; break;
        case 2: q.stride = 2048; break;
        case 3: q.stride = 4100; break;
        case 4: q.color = WIN - 4; break;
        case 5: q.z = RGB + W * 2; break;
        case 6: q.z = WIN + (H - 1) * p.stride; break;
        case 7: q.z_pitch--; break;
        case 8: q.width--; break;
        case 9: q.height++; break;
        case 10: q.bottom++; break;
        case 11: q.left = UINT32_MAX; break;
        case 12: q.format = 3; break;
        case 13: q.format = 15; break;
        case 14: q.src = 14; break;
        case 15: q.origin = 2; break;
        case 16: q.test = 8; break;
        case 17: q.depth = 65536; break;
        case 18: q.version++; break;
        case 19: q.format = 12; q.z = q.z_pitch = 0; break;
        case 20: q.color = 4; break;
        case 21: q.layout = 16; break;
        case 22: q.pitch = 1240; break;
        case 23: q.z = ND2_SIZE - 64; break;
        case 24: q.fog = ND2_LFB_MULT2; break;
        case 25: q.fog = ND2_LFB_ADD2 | 5; break;
        case 26: q.fog = 0x401; break;
        case 27: q.fog = UINT32_MAX; break;
        case 28: q.mode = ND2_LFB_AUX_ALPHA; break;
        case 29: q.mode = ND2_LFB_AUX_ALPHA + 4; q.compare = 7; break;
        case 30: q.mode = ND2_LFB_AUX_ALPHA; q.compare = 7; q.z = q.z_pitch = 0; break;
        }
        assert(bind_linear(q) == ND2_INVALID && !device.lfb.window);
    }
    put(ND2_SCAN, WIN);
    assert(bind_linear(p) == ND2_INVALID);
    put(ND2_SCAN, 0);
    uint16_t *rgb = (uint16_t *)((uint8_t *)pixels + RGB);
    uint16_t *z = (uint16_t *)((uint8_t *)pixels + Z);
    // An odd-width D16 window has padded rows independent of the
    // desktop. Preserve the primary and both neighbouring words.
    {
        assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_GLIDE_WINDOW565));
        ND2Lfb w = p;
        w.version = ND2_LFB_WINDOW565;
        w.width = w.right = 391;
        w.height = w.bottom = 225;
        w.pitch = 784;
        w.z_pitch = 800;
        w.left = w.top = w.origin = w.write_z = w.mode = 1;
        w.depth = 1234;
        w.compare = 3;
        unsigned at = 224*392+390, aux = 224*400+390;
        uint16_t *front = (uint16_t *)pixels;
        front[at] = rgb[at-1] = rgb[at+1] = z[aux+1] = 0x3456;
        rgb[at] = 31;
        z[aux] = 65535;
        assert(!nd2_lfb_active_valid(&device, &device.state, RGB, false, &w));
        assert(!nd2_lfb_active_valid(&device, &device.state, 0, true, &w));
        assert(bind_linear(w) == ND2_OK);
        nd2_write(&device, address + 390*4, 4, 0x80ff0000);
        assert(rgb[at] == 0x800f && z[aux] == 1234);
        nd2_write(&device, address + 390*4, 4, 0x80ff0000);
        assert(rgb[at] == 0xc007 && z[aux] == 1234);
        assert(command(ND2_LFB_END) == ND2_OK);
        w.depth++;
        assert(bind_linear(w) == ND2_OK);
        nd2_write(&device, address + 390*4, 4, 0xff00ff00);
        assert(rgb[at] == 0xc007 && z[aux] == 1234);
        assert(front[at] == 0x3456 && rgb[at-1] == 0x3456 && rgb[at+1] == 0x3456 && z[aux+1] == 0x3456);
        assert(command(ND2_LFB_END) == ND2_OK);
        for (unsigned i = 0; i < 9; ++i) {
            ND2Lfb q = w;
            switch (i) {
            case 0: q.color = 0; break;
            case 1: q.color = (3 << 20) - 4; break;
            case 2: q.pitch = 780; break;
            case 3: q.z = q.color; break;
            case 4: q.window = q.z; break;
            case 5: q.format = 0; q.layout = 4; break;
            case 6: q.format = 2; q.layout = 8; break;
            case 7: q.version = ND2_LFB_REPLY; break;
            case 8: q.height = 769; break;
            }
            assert(bind_linear(q) == ND2_INVALID && !device.lfb.window);
        }
        w.format = 15;
        w.mode = w.color = w.pitch = w.write_rgb = 0;
        assert(bind_linear(w) == ND2_OK);
        nd2_write(&device, address + 390*2, 2, 0x4321);
        assert(rgb[at] == 0xc007 && z[aux] == 0x4321 && z[aux+1] == 0x3456);
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    // Reject an inclusive box before either the RGB or depth write.
    // Each neighbouring colour differs in a single byte and still passes.
    assert(nd2_features4(get(ND2_GPU_FEATURES4), ND2_GLIDE_RANGE | ND2_GLIDE_STATS));
    assert(nd2_features4(get(ND2_GPU_FEATURES4), ND2_VOLUME_NPOT));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | ND2_YUV_BLIT, ND2_VOLUME_NPOT));
    assert(nd2_features4(get(ND2_GPU_FEATURES4), ND2_CUBE_NPOT));
    assert(!nd2_features4(ND2_FEATURE_TAG4 | ND2_VOLUME_NPOT, ND2_CUBE_NPOT));
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    assert(get(ND2_STATS_CONTROL) == ND2_STATS_START);
    assert(get(ND2_STIPPLE_CONTROL) == ND2_STIPPLE_TAG);
    put(ND2_STIPPLE_DATA, 0xffffffff);
    assert(!get(ND2_STIPPLE_DATA));
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_PATTERN);
    put(ND2_STIPPLE_DATA, 0x10004080);
    ND2Lfb masked = p;
    masked.mode = masked.write_z = 1;
    masked.depth = 0x11ac;
    masked.src = 4;
    masked.dst = 0;
    masked.right = 9;
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 10; ++x)
        rgb[y*W+x] = z[y*648+x] = 0xffff;
    assert(bind_linear(masked) == ND2_OK);
    // Reprogramming a mask during the active mapping must not take effect.
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 0);
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 10; ++x) {
        nd2_write(&device, address + y*masked.stride + x*4, 4, 0xff00ff00);
        bool pass = y != 2 && x < 9 && x%8 == y;
        assert(rgb[y*W+x] == (pass ? 0x07e0 : 0xffff));
        assert(z[y*648+x] == (pass ? 0x11ac : 0xffff));
        rgb[y*W+x] = z[y*648+x] = 0;
    }
    assert(command(ND2_LFB_END) == ND2_OK);
    assert(!get(ND2_PIXELS_IN) && get(ND2_PIXELS_OUT) == 4 && !get(ND2_Z_FAIL));
    assert(get(ND2_STIPPLE_DATA) == 0x10004080);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 0x80000003);
    masked.mode = masked.write_z = 0;
    masked.right = 2;
    assert(bind_linear(masked) == ND2_OK);
    nd2_write(&device, address + 8, 4, 0xff0000ff);
    nd2_write(&device, address + 4, 4, 0xffff0000);
    nd2_write(&device, address, 4, 0xff00ff00);
    assert(command(ND2_LFB_END) == ND2_OK);
    assert(!rgb[0] && rgb[1] == 0xf800 && !rgb[2] && get(ND2_STIPPLE_DATA) == 14);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG);
    assert(!get(ND2_STIPPLE_DATA));
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    ND2Lfb range = p;
    range.mode = range.write_z = 1;
    range.depth = 0x2345;
    range.src = 4;
    range.dst = 0;
    range.key = 0x204060;
    range.chroma = 2;
    assert(bind_linear(range) == ND2_INVALID && !device.lfb.window);
    range.chroma = ND2_LFB_RANGE | 0x803f90;
    assert(bind_linear(range) == ND2_INVALID && !device.lfb.window);
    range.chroma = ND2_LFB_RANGE | 0x8090a0;
    assert(bind_linear(range) == ND2_OK);
    uint32_t colors[] = {0x00204060,0x7f8090a0,0xff407080,0x001f4060,0x11203f60,0x2220405f,
                         0x338190a0,0x448091a0,0x558090a1};
    for (unsigned i = 0; i < sizeof colors / sizeof *colors; ++i) rgb[i] = z[i] = 0xffff;
    assert(nd2_copy_forward(&device, address, (uint8_t *)colors, sizeof colors));
    for (unsigned i = 0; i < sizeof colors / sizeof *colors; ++i) {
        uint32_t v = colors[i];
        uint16_t expected = ((v >> 8) & 0xf800) | ((v >> 5) & 0x7e0) | ((v >> 3) & 31);
        assert(rgb[i] == (i < 3 ? 0xffff : expected));
        assert(z[i] == (i < 3 ? 0xffff : 0x2345));
        rgb[i] = z[i] = 0;
    }
    assert(command(ND2_LFB_END) == ND2_OK);
    assert(!get(ND2_PIXELS_IN) && get(ND2_CHROMA_FAIL) == 3 && get(ND2_PIXELS_OUT) == 6);
    // A write that fails all three tests reports only its first failing
    // stage. Linear writes never add to the triangle input counter.
    range.test = 4;
    range.reference = 128;
    range.right = 3;
    assert(bind_linear(range) == ND2_OK);
    z[1] = z[2] = 0xffff;
    nd2_write(&device, address, 4, 0x00204060);
    nd2_write(&device, address + 4, 4, 0x00204060);
    nd2_write(&device, address + 8, 4, 0x80000000);
    nd2_write(&device, address + 12, 4, 0xff0000ff);
    assert(get(ND2_Z_FAIL) == 1 && get(ND2_CHROMA_FAIL) == 4 && get(ND2_ALPHA_FAIL) == 1);
    assert(!get(ND2_PIXELS_IN) && get(ND2_PIXELS_OUT) == 6);
    z[1] = z[2] = 0;
    assert(command(ND2_LFB_END) == ND2_OK);
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);
    assert(!get(ND2_PIXELS_OUT));
    // A raw lock must expose the colour and depth already on the page.
    // Editing Z through a lower-left 555 pair cannot erase green bit 5.
    ND2Lfb raw = p;
    raw.version = ND2_LFB_RAW;
    raw.format = 13;
    raw.origin = raw.write_z = 1;
    raw.src = 4;
    raw.dst = 0;
    raw.stride = W * 4 + 32;
    uint32_t raw_row = address + (H - 1) * raw.stride;
    rgb[0] = 0x0823;
    z[0] = 0x6543;
    put(ND2_STATS_CONTROL, ND2_STATS_START);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
    put(ND2_STIPPLE_DATA, 1);
    raw.dither = 1;
    assert(bind_linear(raw) == ND2_INVALID && !device.lfb.window);
    raw.dither = 0;
    assert(bind_linear(raw) == ND2_OK);
    assert(nd2_read(&device, raw_row, 4) == 0x65430403 && !get(ND2_PIXELS_OUT));
    nd2_write(&device, raw_row, 4, 0xabcd0403);
    nd2_write(&device, raw_row + 2, 2, 0xabcd);
    assert(z[0] == 0xabcd && rgb[0] == 0x0823 && get(ND2_PIXELS_OUT) == 2);
    nd2_write(&device, raw_row, 2, 0x7fe0);
    assert(z[0] == 0xabcd && rgb[0] == 0xffe0 && get(ND2_PIXELS_OUT) == 3);
    assert(command(ND2_LFB_END) == ND2_OK);
    assert(get(ND2_STIPPLE_DATA) == 1);
    put(ND2_STIPPLE_CONTROL, ND2_STIPPLE_TAG);
    raw.format = 5;
    raw.layout = 6;
    raw.write_z = raw.z = raw.z_pitch = 0;
    rgb[0] = 0x07e0;
    assert(bind_linear(raw) == ND2_OK && nd2_read(&device, raw_row, 4) == 0xff00ff00);
    assert(command(ND2_LFB_END) == ND2_OK);
    raw.format = 15;
    raw.layout = 7;
    raw.z = p.z;
    raw.z_pitch = p.z_pitch;
    raw.color = raw.pitch = raw.write_rgb = 0;
    raw.write_z = 1;
    z[1] = 0x1234;
    assert(bind_linear(raw) == ND2_OK && nd2_read(&device, raw_row, 4) == 0xcdab3412);
    nd2_write(&device, raw_row, 2, 0x5678);
    assert(z[1] == 0x7856 && z[0] == 0xabcd && get(ND2_PIXELS_OUT) == 4);
    assert(command(ND2_LFB_END) == ND2_OK);
    z[1] = z[0] = rgb[0] = 0;
    put(ND2_STATS_CONTROL, ND2_STATS_STOP);
    // Blend black with alpha 128 over RGB565(10,28,25). The 4x4
    // case adds the inverted matrix before multiplication.
    for (unsigned mode = 0; mode <= 2; ++mode) {
        ND2Lfb blend = p;
        blend.dither = mode;
        assert(bind_linear(blend) == ND2_OK);
        for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 4; ++x) {
            unsigned at = y*W+x;
            rgb[at] = 0x5399;
            nd2_write(&device, address + y*p.stride + 4*x, 4, 0x80000000);
            bool low = !mode || (mode == 2 && x == y && !(x & 1));
            assert(rgb[at] == (low ? 0x29cc : 0x29cd));
            rgb[at] = 0;
        }
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    // The old auxiliary value contributes to both sums. The second
    // green store must observe the result of the first, even when
    // writing the same bit pattern to the same LFB address.
    ND2Lfb opacity = p;
    opacity.mode = ND2_LFB_AUX_ALPHA | 2;
    opacity.compare = 7;
    opacity.src = 3;
    opacity.dst = 7;
    opacity.write_z = 1;
    assert(bind_linear(opacity) == ND2_OK);
    rgb[0] = 31;
    z[0] = 0xab40;
    nd2_write(&device, address, 4, 0x6000ff00);
    assert(rgb[0] == 0x217 && z[0] == 160);
    nd2_write(&device, address, 4, 0x6000ff00);
    assert(rgb[0] == 0x5c8 && z[0] == 255);
    assert(command(ND2_LFB_END) == ND2_OK);
    opacity.write_z = 0;
    opacity.chroma = 1;
    opacity.key = 0x00ff00;
    assert(bind_linear(opacity) == ND2_OK);
    nd2_write(&device, address, 4, 0x0100ff00);
    assert(rgb[0] == 0x5c8 && z[0] == 255);
    nd2_write(&device, address, 4, 0x01ff0000);
    assert(rgb[0] == 0xf800 && z[0] == 255);
    assert(command(ND2_LFB_END) == ND2_OK);
    ND2Lfb eq = opacity;
    eq.chroma = 0;
    eq.write_z = 1;
    eq.src = eq.dst = 4;
    for (unsigned c = 0; c < 3; ++c) for (unsigned a = 0; a < 3; ++a) {
        eq.dither = ND2_LFB_H5 | (c << 4) | (a << 6);
        assert(bind_linear(eq) == ND2_OK);
        rgb[0] = 0x07e0;
        z[0] = 0x50;
        nd2_write(&device, address, 4, 0xc0ff0000);
        assert(rgb[0] == (c == 0 ? 0xffe0 : c == 1 ? 0xf800 : 0x07e0));
        assert(z[0] == (a == 0 ? 255 : a == 1 ? 112 : 0));
        assert(command(ND2_LFB_END) == ND2_OK);
    }
    // SAME_COLOR and its inverse refer to the same operand.
    eq.src = 8; eq.dst = 9;
    const unsigned invalid[] = {0, 16, ND2_LFB_H5 | 3, ND2_LFB_H5 | 4,
                                ND2_LFB_H5 | 48, ND2_LFB_H5 | 192, ND2_LFB_H5 | 256};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        eq.dither = invalid[i];
        assert(bind_linear(eq) == ND2_INVALID);
    }
    eq.dither = ND2_LFB_H5;
    assert(bind_linear(eq) == ND2_OK);
    rgb[0] = 0x0400;
    nd2_write(&device, address, 4, 0x00a00000);
    assert(rgb[0] == 0x61e0 && command(ND2_LFB_END) == ND2_OK);
    rgb[0] = z[0] = 0;
    // A retained read pointer needs a disjoint, fixed-pitch shadow.
    enum { READ = 24 << 20, PITCH = 1024 };
    ND2Lfb live = p;
    live.version = ND2_LFB_READ_RGB;
    const unsigned bad[] = {0, RGB, RGB-4, Z, Z+1280, WIN, WIN-4,
                            WIN+4096*H-4, READ+2, ND2_SIZE-2048*H+4, UINT32_MAX-3};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        live.readback = bad[i];
        assert(bind_linear(live) == ND2_INVALID);
    }
    live.readback = READ;
    put(ND2_SCAN, READ);
    assert(bind_linear(live) == ND2_INVALID);
    put(ND2_SCAN, 0);
    ND2Lfb missing = live;
    missing.z = missing.z_pitch = 0;
    missing.version = ND2_LFB_READ_Z;
    assert(bind_linear(missing) == ND2_INVALID);
    missing = live;
    missing.format = 15;
    missing.pitch = missing.color = missing.write_rgb = 0;
    assert(bind_linear(missing) == ND2_INVALID);
    uint16_t *view = (uint16_t *)((uint8_t *)pixels + READ);
    rgb[0] = view[0] = 31;
    view[1] = view[W] = 0xec81;
    assert(bind_linear(live) == ND2_OK);
    nd2_write(&device, address, 4, 0x80ff0000);
    assert(view[0] == 0x800f && rgb[0] == view[0]);
    nd2_write(&device, address, 4, 0x80ff0000);
    assert(view[0] == 0xc007 && rgb[0] == view[0]);
    nd2_write(&device, address + W*4, 4, 0xffffffff);
    assert(view[W] == 0xec81 && view[1] == 0xec81);
    assert(command(ND2_LFB_END) == ND2_OK);
    nd2_write(&device, address, 4, 0xffffffff);
    assert(view[0] == 0xc007);

    // Reversed origin, BGR read order, 16-bit write mode and a
    // rejected pixel must not corrupt a neighbour or old read value.
    live.format = 0;
    live.origin = live.layout = 1;
    live.src = 4;
    live.dst = 0;
    live.left = 1;
    live.test = 4;
    live.reference = 128;
    const unsigned last = address + (H-1)*2048;
    assert(bind_linear(live) == ND2_OK);
    view[(H-1)*PITCH] = 0xc1a0;
    nd2_write(&device, last, 4, 0x001fffff);
    assert(view[(H-1)*PITCH] == 0xc1a0 && view[(H-1)*PITCH+1] == 31);
    assert(rgb[1] == 0xf800 && view[1] == 0xec81 && view[0] == 0xc007);
    assert(command(ND2_LFB_END) == ND2_OK);
    live.format = 12;
    live.version = ND2_LFB_READ_Z;
    live.mode = live.write_z = 1;
    live.layout = 0;
    z[1] = z[2] = 0x8000;
    view[(H-1)*PITCH+2] = 0xaabb;
    uint32_t pair[] = {0x1357ffff,0xaabbf800};
    assert(bind_linear(live) == ND2_OK);
    assert(nd2_copy_forward(&device, address + (H-1)*4096 + 4, (uint8_t *)pair, sizeof pair));
    assert(view[(H-1)*PITCH+1] == 0x1357 && z[1] == 0x1357 && rgb[1] == 0xffff);
    assert(view[(H-1)*PITCH+2] == 0xaabb && z[2] == 0x8000);
    assert(command(ND2_LFB_END) == ND2_OK);
    puts("RS-GPU LFB: separate live 565/depth reads, fixed stride, origin, ordering and isolation OK");
    rgb[0] = 31;
    rgb[1] = 0x0823;
    z[0] = 0xabcd;
    assert(bind_linear(p) == ND2_OK);
    assert(bind_linear(p) == ND2_INVALID);
    put(ND2_SCAN, WIN);
    assert(!get(ND2_SCAN));
    // A change-only diff would lose the second blend.
    nd2_write(&device, address, 4, 0x80ff0000);
    assert(rgb[0] == 0x800f && z[0] == 0xabcd);
    nd2_write(&device, address, 4, 0x80ff0000);
    assert(rgb[0] == 0xc007 && rgb[1] == 0x0823);
    nd2_write(&device, address + W*4, 4, 0x80ffffff);
    assert(rgb[0] == 0xc007);
    assert(command(ND2_LFB_END) == ND2_OK);
    nd2_write(&device, address, 4, 0x80ff0000);
    assert(rgb[0] == 0xc007);

    p.src = 4; p.dst = 0; p.format = 12; p.mode = p.write_z = 1;
    p.origin = 1; p.left = 1; p.right = 4;
    for (unsigned i = 0; i < 5; ++i) rgb[W+i] = z[648+i] = 0x3456;
    unsigned line = address + (H-2)*p.stride;
    uint32_t row[] = {0x0088ffff,0x3456ffe0,0x1357f800,0x432107ff,0x1234001f};
    assert(bind_linear(p) == ND2_OK);
    assert(!nd2_copy_forward(&device, line, (uint8_t *)rgb, sizeof row));
    assert(nd2_copy_forward(&device, line, (uint8_t *)row, sizeof row));
    for (unsigned i = 0; i < 5; ++i) {
        assert(rgb[W+i] == (i == 2 ? 0xf800 : 0x3456));
        assert(z[648+i] == (i == 2 ? 0x1357 : 0x3456));
    }
    assert(command(ND2_LFB_END) == ND2_OK);

    p.mode = 3; p.depth = 0x2222; p.format = 0; p.layout = 4;
    p.test = 4; p.reference = 127; p.alpha = 128;
    p.chroma = 1; p.key = 0xff0000;
    assert(bind_linear(p) == ND2_OK);
    nd2_write(&device, line, 2, 0x00f8);
    assert(rgb[W+1] == 0x3456 && z[649] == 0x3456);
    nd2_write(&device, line, 2, 0xe007);
    assert(rgb[W+1] == 0x07e0 && z[649] == 0x2222);
    assert(command(ND2_LFB_END) == ND2_OK);
    p.format = 14; p.layout = 2; p.depth = 0;
    assert(bind_linear(p) == ND2_OK);
    nd2_write(&device, line + 4, 4, 0xcdef07fe);
    assert(rgb[W+1] == 0x07e0 && z[649] == 0x2222);
    nd2_write(&device, line + 4, 4, 0xcdef07ff);
    assert(rgb[W+1] == 0x07ff && z[649] == 0xcdef);
    put(24, 2);
    assert(!device.lfb.window);
    puts("RS-GPU LFB: repeated blends, mixed pitches, depth/alpha masks, ordered transfers and invalid locks OK");
}

// Use literal ABI offsets as an independent 0.4 guest. All three
// control blocks must survive a partial write or a failed fast command.
// Use raw driver words, including a header split across two guest
// pages. Compare pixel centres with the edge equations, independently
// of the scanline implementation. Right and bottom are exclusive.
static void shape_commands(void)
{
    assert(nd2_create(&device, page, ram));
    enum { CAP = 0x100020, OP = 0x11, SIZE = 116, PEN = 0x3067e3, FILL = 0x18c13c };
    uint32_t q[] = {0x10000, SIZE, OP, 3, 1, 9, 12, 0, 0, 0,0,0,0, 12, 0,0,
                    11*16,8*16,51*16,48*16, PEN,FILL,0xd0d,0xd0d,1,1,1,0,0,
                    0,0,24,60, 30,0,56,60};
    assert(sizeof q == SIZE + 32);
    memcpy(ram + PACKET, q, sizeof q);
    put(0x18, 1);
    assert(get(8) == 640 && !(get(0x28) & CAP) && command(OP) == ND2_UNSUPPORTED);
    device.shapes = device.submit = true;
    assert((get(0x28) & CAP) == CAP);
    device.effects = false;
    assert(!(get(0x28) & CAP) && command(OP) == ND2_UNSUPPORTED);
    device.effects = true;
    for (int bevel=0; bevel<2; ++bevel) for (int width=1; width<=32; ++width) {
        for (int clip=0; clip<3; ++clip) {
            q[1] = clip == 2 ? sizeof q : SIZE;
            q[3] = clip == 1 ? 1 : 3;
            q[7] = clip;
            q[8] = clip == 2 ? 2 : 0;
            q[9] = 16; q[10] = 6; q[11] = 45; q[12] = 55;
            q[13] = bevel ? 44 : 12;
            q[24] = width;
            memcpy(ram + PACKET, q, q[1]);
            memset(device.pixels, 0x88, 640*80*4);
            device.dirty = false;
            if (clip != 2) assert(command(OP) == ND2_OK);
            else {
                put(0x144, PACKET);
                assert(get(0x44) == ND2_OK);
            }
            assert(device.dirty);
            for (int y=0; y<80; ++y) for (int x=0; x<80; ++x) {
                bool covered = clip == 0 || (clip == 1 ?
                    x >= 25 && y >= 18 && x < 54 && y < 67 :
                    ((x >= 9 && x < 33) || (x >= 39 && x < 65)) && y >= 12 && y < 72);
                int a = 2*(x-20), b = 2*(60-x), c = 2*(y-20), d = 2*(60-y);
                bool outer = a >= -width && b > -width && c >= -width && d > -width;
                if (bevel) outer &= a+c >= -width && b+c > -width && a+d >= -width && b+d > -width;
                bool inner = a >= width && b > width && c >= width && d > width;
                uint32_t expected = 0x88888888;
                if (covered && outer && !inner) expected = PEN;
                else if (covered && inner && clip != 1) expected = FILL;
                assert(device.pixels[y*640+x] == expected);
            }
        }
    }
    // Windows 2000 SP4 DIB: geometric PS_JOIN_ROUND, Rectangle(20,20,61,61).
    // Per-width FNV-1a scan of 80x80 labels (background, stroke, fill).
    // Zero means changing the cap, direction or start can change the DIB
    // without changing the packet. The host must decline before writing.
    static const uint32_t reference[33] = {
        [ 1]=0x2a6c92a7u, [ 5]=0x351bb187u, [ 7]=0x466b1827u, [ 8]=0x2bae29bdu,
        [ 9]=0xe8a78ce7u, [11]=0x6f1266c7u, [13]=0x8891dec7u, [15]=0x4478b1e7u,
        [17]=0x8b503727u, [19]=0x6dd0cf87u, [21]=0xc3316407u, [23]=0x413e8fa7u,
        [25]=0x74b42367u, [27]=0x757e0047u, [29]=0x1c27ff47u, [31]=0x922c6767u,
    };
    uint32_t full[80][80];
    q[13] = 28;
    for (unsigned width=1; width<=33; ++width) {
        q[24] = width;
        q[1] = SIZE; q[3] = 3; q[7] = q[8] = 0;
        memset(device.pixels, 0x88, 640*80*4);
        device.dirty = false;
        memcpy(ram + PACKET, q, SIZE);
        if (width >= 33 || !reference[width]) {
            assert(command(OP) == ND2_UNSUPPORTED && !device.dirty);
            for (unsigned i=0; i<640*80; ++i) assert(device.pixels[i] == 0x88888888);
            continue;
        }
        assert(command(OP) == ND2_OK && device.dirty);
        uint32_t digest = 2166136261u;
        for (unsigned y=0; y<80; ++y) for (unsigned x=0; x<80; ++x) {
            uint32_t c = full[y][x] = device.pixels[y*640+x];
            assert(c == PEN || c == FILL || c == 0x88888888);
            digest = (digest ^ (c == PEN ? 1u : c == FILL ? 2u : 0u)) * 16777619u;
        }
        assert(digest == reference[width]);
        q[1] = sizeof q; q[3] = 1; q[7] = q[8] = 2;
        memset(device.pixels, 0x88, 640*80*4);
        memcpy(ram + PACKET, q, sizeof q);
        put(0x144, PACKET);
        assert(get(0x44) == ND2_OK);
        for (unsigned y=0; y<80; ++y) for (unsigned x=0; x<80; ++x) {
            bool visible = ((x >= 9 && x < 33) || (x >= 39 && x < 65)) && y >= 12 && y < 72;
            uint32_t expected = visible && full[y][x] == PEN ? PEN : 0x88888888;
            assert(device.pixels[y*640+x] == expected);
        }
    }
    // A one-pixel cosmetic pen covers both ends of every side once.
    q[1] = SIZE; q[3] = 1; q[7] = q[8] = 0; q[13] = 4; q[24] = 1;
    memcpy(ram + PACKET, q, SIZE);
    memset(device.pixels, 0, 640*80*4);
    assert(command(OP) == ND2_OK);
    for (int y=0; y<80; ++y) for (int x=0; x<80; ++x) {
        bool edge = ((x==20 || x==60) && y>=20 && y<=60) || ((y==20 || y==60) && x>=20 && x<=60);
        assert(device.pixels[y*640+x] == (edge ? PEN : 0));
    }
    // Feed NT5 words directly, with a nonzero origin. An XOR at
    // any visible corner must be applied exactly once.
    q[1] = sizeof q; q[7] = q[8] = 2;
    for (unsigned mode = 1; mode <= 16; ++mode) {
        bool paint = mode != 1 && mode != 6 && mode != 11 && mode != 16;
        q[20] = paint ? PEN : 0;
        q[22] = 257*mode;
        q[25] = paint ? 1 : 0;
        for (unsigned i=0; i<80*640; ++i) device.pixels[i] = i * 0x4f6dd6c3u;
        memcpy(ram + PACKET, q, sizeof q);
        device.dirty = false;
        assert(command(OP) == ND2_OK && device.dirty == (mode != 11));
        for (unsigned y=0; y<80; ++y) for (unsigned x=0; x<640; ++x) {
            unsigned i = y*640+x;
            uint32_t expected = i * 0x4f6dd6c3u;
            bool edge = ((x==20 || x==60) && y>=20 && y<=60) ||
                        ((y==20 || y==60) && x>=20 && x<=60);
            if (edge && (x<33 || x>=39)) {
                uint32_t old = expected;
                expected = 0;
                for (unsigned k=0; k<32; ++k) {
                    unsigned index = (((unsigned)PEN >> k & 1) << 1) | (old >> k & 1);
                    expected |= ((mode-1) >> index & 1u) << k;
                }
            }
            assert(device.pixels[i] == expected);
        }
    }
    q[20] = PEN; q[22] = 0x0707; q[25] = 1;
    const uint32_t broken[][2] = {{22,0}, {22,0x1111}, {22,0x070d}, {22,0x10707},
                                   {25,0}, {3,3}, {13,12}, {24,2}, {33,12}};
    memset(device.pixels, 0x88, 640*80*4);
    device.dirty = false;
    for (unsigned i=0; i<sizeof broken/sizeof *broken; ++i) {
        memcpy(ram + PACKET, q, sizeof q);
        store(PACKET + 4*broken[i][0], broken[i][1]);
        assert(command(OP) != ND2_OK && !device.dirty);
    }
    for (unsigned i=0; i<80*640; ++i) assert(device.pixels[i] == 0x88888888);
    q[22] = 0x0d0d;
    q[1] = sizeof q; q[3] = 3; q[7] = q[8] = 2; q[13] = 12; q[24] = 4;
    const uint32_t bad[][2] = {{0,1}, {1,SIZE+31}, {2,0x12}, {3,0}, {4,0}, {5,INT32_MAX},
        {6,INT32_MIN}, {7,3}, {8,65}, {13,28}, {13,60}, {13,36}, {14,1}, {15,2},
        {16,15}, {17,INT32_MIN}, {18,0}, {19,0}, {20,UINT32_MAX}, {21,UINT32_MAX},
        {22,0x707}, {23,0x606}, {24,0}, {24,257}, {33,12}};
    memset(device.pixels, 0x88, 640*80*4);
    device.dirty = false;
    for (unsigned i=0; i<sizeof bad/sizeof *bad; ++i) {
        memcpy(ram + PACKET, q, sizeof q);
        store(PACKET + 4*bad[i][0], bad[i][1]);
        assert(command(OP) != ND2_OK && !device.dirty);
    }
    unsigned late = ND2_PAGE*2 - SIZE - 16;
    memcpy(ram + late, q, sizeof q);
    blocked = ND2_PAGE*2;
    put(0x144, late);
    assert(get(0x44) == ND2_INVALID && !device.dirty);
    blocked = UINT32_MAX;
    for (unsigned i=0; i<640*80; ++i) assert(device.pixels[i] == 0x88888888);
    memcpy(ram + PACKET, q, sizeof q);
    put(0x18, ND2_XRGB);
    assert(!(get(0x28) & CAP) && command(OP) == ND2_UNSUPPORTED);
    put(0x18, ND2_RGB565);
    assert(!(get(0x28) & CAP) && command(OP) == ND2_UNSUPPORTED);
    nd2_destroy(&device);
    puts("NPDISP 0.4: solid rectangles, 32 pen widths, miters, bevels, round joins, split clips and fallback OK");
}

// Send the same split-page request through the legacy mailbox and
// the RS-GPU port. Check completion, drawing and failure atomicity.
static void gdi_ports(void)
{
    assert(nd2_create(&device, page, ram));
    blocked = readonly = UINT32_MAX;
    put(0x34, TARGET);
    put(ND2_BLIT_PORT, PACKET);
    assert(!get(ND2_BLIT_PORT) && get(0x34) == TARGET && !get(0x3c));
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_GDI_SUBMIT));
    device.gpu = calloc(1, ND2_GPU_BYTES);
    assert(device.gpu);
    device.accelerate = false;
    put(ND2_OUTPUT_PORT, PACKET);
    assert(!get(ND2_OUTPUT_PORT) && get(0x34) == TARGET);
    assert(!nd2_features8(get(ND2_GPU_FEATURES8), ND2_GDI_SUBMIT));
    device.accelerate = true;
    assert(nd2_features8(get(ND2_GPU_FEATURES8), ND2_GDI_SUBMIT));
    assert(!nd2_features8(0xffffffffu, ND2_GDI_SUBMIT));
    assert(!nd2_features8(ND2_FEATURE_TAG8 | 0x7ff, ND2_GDI_SUBMIT));
    put(24, ND2_XRGB);
    assert(get(8) == 640 && get(12) == 480 && !get(ND2_SCAN));
    const uint32_t fill[25] = {0x10000,100,0x10,9,1,0,0,0,0,RECT,0,0,BRUSH,0,0xf0f0};
    const uint32_t box[29] = {0x10000,116,0x11,1,1, 0,0, 0,0, 0,0,0,0, 4,0,0,
                              0,0,16*8,16*8, 0x112233,0,0x0d0d,0,1,1,0,0,0};
    const uint32_t line[39] = {0x10000,156,0x12,4,9, [16]=SURFACE,BRUSH,
                               [28]=1,2,10,2,0x0d0d,0x987654};
    const uint32_t *requests[] = {fill, box, line};
    const unsigned ports[] = {ND2_BLIT_PORT, ND2_OUTPUT_PORT, ND2_GDI_PORT};
    memcpy(ram + RECT, (int32_t[]){0, 0, 5, 5}, 16);
    store(BRUSH, 0x123456);
    uint32_t expected[640 * 12] = {0};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned port = ports[i];
        const uint32_t *q = requests[i];
        memcpy(ram + PACKET, q, q[1]);
        put(0x34, TARGET);
        for (unsigned n = 1; n <= 4; n *= 2)
            for (unsigned off = port - 3; off <= port + 3; ++off)
                if (off != port || n != 4) nd2_write(&device, ND2_CONTROL + off, n, PACKET);
        assert(get(0x34) == TARGET && !get(0x3c));
        assert(!memcmp(device.pixels, expected, sizeof expected));
        assert(command(q[2]) == ND2_OK);
        assert(memcmp(device.pixels, expected, sizeof expected));
        memcpy(expected, device.pixels, sizeof expected);
        memset(device.pixels, 0, sizeof expected);
        put(port, PACKET);
        assert(get(0x34) == PACKET && get(0x3c) == ND2_OK && get(port) == (ND2_GDI_RESULT | ND2_OK));
        assert(!memcmp(device.pixels, expected, sizeof expected));
        // A later failure must replace the prior successful completion.
        blocked = ND2_PAGE;
        put(port, PACKET);
        assert(get(0x3c) == ND2_INVALID && get(port) == (ND2_GDI_RESULT | ND2_INVALID));
        blocked = UINT32_MAX;
        put(ports[(i+1) % 3], PACKET);
        assert(get(0x3c) != ND2_OK && !memcmp(device.pixels, expected, sizeof expected));
        memset(device.pixels, 0, sizeof expected);
        memset(expected, 0, sizeof expected);
    }
    nd2_destroy(&device);
    puts("RS-GPU: BLIT, OUTPUT and GDI ports match the legacy path, including split-page failures");
}

static void submit_commands(void)
{
    assert(nd2_create(&device, page, ram));
    blocked = readonly = UINT32_MAX;
    assert(!(get(0x28) & 0x80000));
    put(0x104, PACKET);
    assert(!get(0x44));
    device.submit = true;
    assert(get(0x28) & 0x80000);
    put(0x34, 0xfffffffcu);
    put(0x38, 1);
    assert(get(0x3c) == ND2_INVALID && !get(0x44));
    uint32_t q[] = {0x10000, 20, 0x12, 0, TARGET};
    memcpy(ram + PACKET, q, sizeof q);
    store(TARGET, 25);
    store(TARGET + 4, 0);
    for (unsigned n = 1; n <= 4; n *= 2)
        for (unsigned off = 0x101; off <= 0x107; ++off)
            if (off != 0x104 || n != 4) nd2_write(&device, ND2_CONTROL + off, n, PACKET);
    assert(!get(0x44) && !read32(TARGET + 4));
    put(0x104, PACKET);
    assert(get(0x44) == ND2_OK && read32(TARGET + 4) == (25 ^ 0xa5a55a5au));
    assert(get(0x34) == 0xfffffffcu && get(0x3c) == ND2_INVALID);
    store(PACKET + 4, 16);
    put(0x108, PACKET);
    assert(get(0x44) == ND2_OK && read32(PACKET + 8) == 17);
    store(PACKET + 4, 52);
    store(PACKET + 8, 1);
    put(0x10c, PACKET);
    assert(get(0x44) == ND2_OK && read32(PACKET + 12) == 800);
    store(PACKET + 4, 12);
    put(0x110, PACKET);
    assert(get(0x44) == ND2_OK && get(8) == 800);
    put(0x17c, PACKET);
    assert(get(0x44) == ND2_UNSUPPORTED);
    put(0x44, 0);
    assert(get(0x44) == ND2_UNSUPPORTED);
    uint32_t move[] = {0x10000, 32, 0x16, 2, 65, 66, 0, 0};
    memcpy(ram + PACKET, move, sizeof move);
    nd2_write(&device, ND2_CONTROL + 0x48, 2, PACKET);
    assert(!device.cursor.x && !device.cursor.y);
    put(0x48, PACKET);
    assert(device.cursor.x == 65 && device.cursor.y == 66);
    put(0x48, UINT32_MAX);
    assert(get(0x34) == 0xfffffffcu && get(0x3c) == ND2_INVALID && get(0x44) == ND2_UNSUPPORTED);
    put(0x158, PACKET);
    assert(get(0x44) == ND2_OK && get(0x48) == ND2_RGB565);
    put(0x34, PACKET);
    assert(get(0x44) == ND2_OK && !get(0x3c));
    put(0x18, ND2_XRGB);
    assert(!(get(0x28) & 0x80000) && !get(0x44));
    put(0x44, ND2_DD_FIRST);
    put(0x158, PACKET);
    put(0x48, PACKET);
    assert(!device.cursor.x && get(0x44) == ND2_DD_FIRST);
    put(0x18, 1);
    assert((get(0x28) & 0x80000) && get(0x44) == ND2_OK);
    nd2_destroy(&device);
    puts("NPDISP 0.4: split submit, independent status, fast cursor, aligned stores and page ownership OK");
}

int main(void)
{
    bitmap_uploads(false);
    bitmap_uploads(true);
    large_uploads();
    assert(nd2_create(&device, page, ram));
    pixels = device.pixels;
    transport();
    rendering();
    regions();
    driver_bitmaps();
    text();
    pointer();
    lines();
    clipped_lines();
    effects();
    scaling();
    indexed_scaling();
    forward_copy();
    rgb565();
    dd_rectangles(32);
    dd_rectangles(16);
    video_1555();
    video_filter();
    video_overlay();
    display_ramps();
    paged_pointer();
    scan_timing();
    first_frame();
    event_wait();
    linear_writes();
    linear_1555();
    linear_argb();
    puts("NPDISP RS: 16/32-bit DirectDraw, 242 overlapping copies, 5184 scaled rectangles, fills and invalid spans OK");
    nd2_destroy(&device);
    assert(!device.pixels && !device.scratch);
    linear_texture_heap();
    offscreen_bitmaps();
    shape_commands();
    submit_commands();
    gdi_ports();
    puts("NPDISP2K: capabilities, mode table, split requests, clipped blits, 4624 overlapping blits and fallback OK");
    return 0;
}
