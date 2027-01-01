// NP2A-RS | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
// Time a complete single-rectangle DIB request, including page walks,
// clipping and publication. Build this same file against both revisions.
#include "nd2.c"
#include <assert.h>
#include <time.h>

enum { IMAGE = 0x400000, BYTES = 16 * 1024 * 1024 };
static uint8_t packet[ND2_PAGE], image[BYTES];
static unsigned walks, permute;

static uint8_t *page(void *context, uint32_t a, bool write)
{
    (void)context;
    assert(!write && !(a % ND2_PAGE));
    if (a == ND2_PAGE) return packet;
    assert(a >= IMAGE && a - IMAGE < BYTES);
    ++walks;
    return image + ((a - IMAGE) ^ permute);
}

static void upload(ND2 *d)
{
    nd2_write(d, ND2_CONTROL + 0x34, 4, ND2_PAGE);
    nd2_write(d, ND2_CONTROL + 0x38, 4, BLIT);
    assert(nd2_read(d, ND2_CONTROL + 0x3c, 4) == ND2_OK);
}

static void measure(ND2 *d, unsigned mode, unsigned w, unsigned h, unsigned pad, bool reverse, unsigned loops)
{
    select_mode(d, mode, 1);
    unsigned width, height;
    assert(nd2_geometry(d, &width, &height) && width >= w && height >= h);
    // Place successive virtual pages out of order for both split
    // layouts. Only the bottom-up bitmap has padding between rows.
    permute = pad ? 7 * ND2_PAGE : 0;
    uint32_t base = IMAGE + pad, pitch = 4 * w + (reverse ? 12 : 0);
    Bitmap b = {.width = (int)w, .height = (int)h, .bytes = h * pitch, .bits = base,
                .scan0 = base + (reverse ? (h - 1) * pitch : 0),
                .stride = reverse ? -(int)pitch : (int)pitch, .format = 6};
    Blit q = {.version = COMMAND_VERSION, .command = BLIT, .size = sizeof(Blit),
              .flags = DST_SCREEN | TRIVIAL_XLATE, .dst = 1, .rop = 0xcccc,
              .src = ND2_PAGE + 128, .rect = ND2_PAGE + 256, .point = ND2_PAGE + 288};
    Rect r = {(int)(width - w), (int)(height - h), (int)width, (int)height};
    memcpy(packet, &q, sizeof q);
    memcpy(packet + 128, &b, sizeof b);
    memcpy(packet + 256, &r, sizeof r);
    for (unsigned i = 0; i < 10; ++i) upload(d);
    walks = 0;
    clock_t start = clock();
    for (unsigned i = 0; i < loops; ++i) upload(d);
    clock_t elapsed = clock() - start;
    unsigned calls = walks;
    assert(calls && calls % loops == 0 && d->dirty);
    const uint8_t *out = (const uint8_t *)(d->pixels + r.top * width + r.left);
    for (unsigned y = 0; y < h; ++y) {
        unsigned row = base - IMAGE + (reverse ? h - 1 - y : y) * pitch;
        for (unsigned x = 0; x < w * 4; ++x)
            assert(out[4 * y * width + x] == image[(row + x) ^ permute]);
    }
    printf("DIB %ux%u %s %u page lookups %.3f us/copy\n", w, h, reverse ? "split" : pad ? "packed" : "aligned",
           calls / loops, (double)elapsed * 1e6 / CLOCKS_PER_SEC / loops);
}

int main(void)
{
    ND2 d;
    assert(nd2_create(&d, page, NULL));
    for (unsigned i = 0; i < BYTES; ++i) image[i] = (uint8_t)(i * 79 + (i >> 11) * 17 + (i >> 8));
    measure(&d, 2, 32, 32, 1, true, 20000);
    measure(&d, 1, 640, 480, 61, true, 1200);
    measure(&d, 2, 1024, 375, 0, false, 1200);
    measure(&d, 2, 1024, 375, 64, false, 1200);
    measure(&d, 0, 640, 480, 4095, false, 1200);
    measure(&d, 2, 1024, 375, 5, true, 1200);
    measure(&d, 9, 1920, 1080, 3, true, 200);
    measure(&d, 16, 2437, 1280, 4095, true, 150);
    nd2_destroy(&d);
    return 0;
}
