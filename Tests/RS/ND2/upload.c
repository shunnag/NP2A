// NP2A-RS | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
// Time a complete single-rectangle DIB request, including page walks,
// clipping and publication. Build this same file against both revisions.
#if defined(RS_TEST_UPLOAD_JOBS) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "nd2.c"
#include <assert.h>
#include <time.h>
#ifdef RS_TEST_UPLOAD_JOBS
#include "workers.h"
static uint64_t wall_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) abort();
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

static unsigned groups;
static bool dispatch_upload(unsigned count, void *ctx, void (*run)(void *, size_t))
{
    if (!rs_workers(count, ctx, run)) return false;
    ++groups;
    return true;
}
#endif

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
#ifdef RS_TEST_UPLOAD_JOBS
    groups = 0;
    uint64_t start = wall_ns();
#else
    clock_t start = clock();
#endif
    for (unsigned i = 0; i < loops; ++i) upload(d);
#ifdef RS_TEST_UPLOAD_JOBS
    uint64_t elapsed = wall_ns() - start;
#else
    clock_t elapsed = clock() - start;
#endif
    unsigned calls = walks;
    assert(calls && calls % loops == 0 && d->dirty);
    const uint8_t *out = (const uint8_t *)(d->pixels + r.top * width + r.left);
    for (unsigned y = 0; y < h; ++y) {
        unsigned row = base - IMAGE + (reverse ? h - 1 - y : y) * pitch;
        for (unsigned x = 0; x < w * 4; ++x)
            assert(out[4 * y * width + x] == image[(row + x) ^ permute]);
    }
#ifdef RS_TEST_UPLOAD_JOBS
#if defined(__APPLE__) && defined(__aarch64__)
    assert(groups == (d->upload_jobs && !reverse && 4*w*h >= 1024*1024 ? loops : 0));
#endif
    printf("DIB %ux%u offset %u, %u lookups, %u/%u groups, %.3f us/copy wall\n",
           w, h, pad, calls / loops, groups, loops, (double)elapsed / 1000 / loops);
#else
    printf("DIB %ux%u %s %u page lookups %.3f us/copy\n", w, h, reverse ? "split" : pad ? "packed" : "aligned",
           calls / loops, (double)elapsed * 1e6 / CLOCKS_PER_SEC / loops);
#endif
}

int main(void)
{
    ND2 d;
    assert(nd2_create(&d, page, NULL));
    for (unsigned i = 0; i < BYTES; ++i) image[i] = (uint8_t)(i * 79 + (i >> 11) * 17 + (i >> 8));
#ifdef RS_TEST_UPLOAD_JOBS
    // Compare serial and worker runs on the same pages and clock.
    for (unsigned i = 0; i < 6; ++i) {
        d.upload_jobs = (i ^ (i >> 1)) & 1 ? dispatch_upload : NULL;
        puts(d.upload_jobs ? "Workers enabled" : "Serial only");
        measure(&d, 2, 1024, 255, 8, false, 800);
        measure(&d, 2, 1024, 256, 8, false, 800);
        measure(&d, 2, 1024, 375, 0, false, 800);
        measure(&d, 2, 1024, 375, 8, false, 800);
        measure(&d, 2, 1024, 768, 4095, false, 400);
        measure(&d, 2, 1024, 375, 5, true, 800);
    }
    rs_workers_stop();
#else
    measure(&d, 2, 32, 32, 1, true, 20000);
    measure(&d, 1, 640, 480, 61, true, 1200);
    measure(&d, 2, 1024, 375, 0, false, 1200);
    measure(&d, 2, 1024, 375, 64, false, 1200);
    measure(&d, 0, 640, 480, 4095, false, 1200);
    measure(&d, 2, 1024, 375, 5, true, 1200);
    measure(&d, 9, 1920, 1080, 3, true, 200);
    measure(&d, 16, 2437, 1280, 4095, true, 150);
#endif
    nd2_destroy(&d);
    return 0;
}
