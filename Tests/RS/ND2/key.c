// NP2A-RS | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
// Time complete DirectDraw source-key copies, including request validation.
// Compare the full destination and its untouched margins with a scalar result.
#include "nd2.c"
#include <assert.h>
#include <time.h>

static uint8_t packet[ND2_PAGE];

static uint8_t *page(void *context, uint32_t addr, bool write)
{
    (void)context;
    assert(!write && addr == ND2_PAGE);
    return packet;
}

static void blit_key(ND2 *d)
{
    nd2_write(d, ND2_CONTROL + 0x34, 4, ND2_PAGE);
    nd2_write(d, ND2_CONTROL + 0x38, 4, ND2_RECT);
    assert(nd2_read(d, ND2_CONTROL + 0x3c, 4) == ND2_OK);
}

static void measure(ND2 *d, unsigned bits, unsigned w, unsigned h, unsigned percent)
{
    unsigned step = bits / 8, pitch = (w * step + 19) & ~3u, size = pitch * h;
    unsigned key = bits == 16 ? 0x1234 : 0x123456;
    ND2Plane src = {ND2_DD_FIRST, pitch, w + 4, h, 3, 0};
    ND2Plane dst = {ND2_DD_FIRST + size, pitch, w + 4, h, 1, 0};
    ND2Rect q = {ND2_RECT_KEYED, sizeof q, ND2_RECT_COPY, bits, w, h, key | 0xca000000u, dst, src};
    assert(dst.base + size <= ND2_DD_END);
    uint8_t *source = (uint8_t *)d->pixels + src.base, *target = source + size;
    uint8_t *expected = malloc(size);
    assert(expected);
    memcpy(packet, &q, sizeof q);
memset(target, 0x6d, size);
    memcpy(expected, target, size);
    unsigned seed = 13;
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        seed = seed * 1664525u + 1013904223u;
        bool skip = (seed >> 16) % 100 < percent;
        unsigned pixel = key ^ (skip ? 0 : 1u | (seed & 0x00ffffffu));
        pixel |= seed & 0xff000000u;
        unsigned offset = y * pitch + x * step;
        memcpy(source + offset + 3 * step, &pixel, step);
        if (!skip) memcpy(expected + offset + step, &pixel, step);
    }
    blit_key(d);
    assert(!memcmp(expected, target, size));
    unsigned loops = 1 + 16000000 / (w * h);
    clock_t start = clock();
    for (unsigned i = 0; i < loops; ++i) blit_key(d);
    clock_t elapsed = clock() - start;
    assert(!memcmp(expected, target, size));
    free(expected);
    printf("Key %u %ux%u %u%% %.3f us/copy\n", bits, w, h, percent,
           (double)elapsed * 1e6 / CLOCKS_PER_SEC / loops);
}

int main(void)
{
    ND2 d;
    assert(nd2_create(&d, page, NULL));
    d.gpu = calloc(1, ND2_GPU_BYTES);
    assert(d.gpu);
    for (unsigned bits = 16; bits <= 32; bits += 16) {
        unsigned width = bits == 16 ? 640 : 1024;
        nd2_write(&d, ND2_CONTROL + 8, 4, width);
        nd2_write(&d, ND2_CONTROL + 12, 4, bits == 16 ? 480 : 768);
        nd2_write(&d, ND2_CONTROL + 16, 4, bits);
        nd2_write(&d, ND2_CONTROL + 20, 4, width * (bits / 8));
        nd2_write(&d, ND2_CONTROL + 24, 4, bits == 16 ? ND2_RGB565 : 1);
        measure(&d, bits, 7, 7, 50);
        measure(&d, bits, 37, 38, 50);
        measure(&d, bits, 256, 152, 0);
        measure(&d, bits, 256, 152, 100);
        measure(&d, bits, 640, 480, 20);
    }
    nd2_destroy(&d);
}
