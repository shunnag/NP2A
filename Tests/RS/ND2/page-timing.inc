/* NP2A-RS | Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 * Appended after map.inc in the disposable core. Time the same MMIO
 * upload with and without range translation, using real page tables. */
#include <time.h>

static int compare_clocks(const void *a, const void *b)
{
    clock_t x = *(const clock_t *)a, y = *(const clock_t *)b;
    return (x > y) - (x < y);
}

static int time_dib(ND2 *d, unsigned w, unsigned h, unsigned offset,
                    bool bottom, bool split, unsigned loops)
{
    enum { PAIRS = 30, WIDTH = 1024, HEIGHT = 768 };
    const uint32_t cmd = 0x80400000, image = 0x80800000 + offset;
    const uint32_t pitch = w * 4 + (bottom ? 12 : 0);
    // Request 16 (SRCCOPY), source SURFOBJ, destination RECT and
    // source POINT (0,0) all fit in one separate, zeroed page.
    const uint32_t q[25] = {0x10000, sizeof(q), 16, 9, 1, cmd + 128, 0, 0, 0,
                            cmd + 256, cmd + 288, 0, 0, 0, 0xcccc};
    const uint32_t b[13] = {0, 0, 0, 0, w, h, pitch * h, image,
                            image + (bottom ? (h - 1) * pitch : 0),
                            bottom ? 0u - pitch : pitch, 0, 6, 0};
    const uint32_t r[4] = {WIDTH - w, HEIGHT - h, WIDTH, HEIGHT};
    memcpy(mem + 0x62000, q, sizeof(q));
    memcpy(mem + 0x62080, b, sizeof(b));
    memcpy(mem + 0x62100, r, sizeof(r));

    unsigned count = (offset + pitch * h + ND2_PAGE - 1) / ND2_PAGE;
    VERIFY(count <= 1024);
    for (unsigned j = 0; j < count; ++j) {
        memp_write32(0x63000 + 4 * j, 0x200003 + (split ? (j ^ 7) : j) * ND2_PAGE);
        uint8_t *p = guest_page(NULL, 0x80800000 + j * ND2_PAGE, false);
        VERIFY(p);
        for (unsigned k = 0; k < ND2_PAGE; ++k)
            p[k] = (uint8_t)(j * 53 + k * 7 + (k >> 8));
    }
    clock_t times[2][PAIRS];
    for (unsigned t = 0; t < 2 * PAIRS; ++t) {
        unsigned range = (t ^ (t >> 1)) & 1;  // AB, BA
        d->read_pages = range ? guest_read_pages : NULL;
        memset(d->pixels, 0xb7, WIDTH * HEIGHT * 4);
        clock_t start = 0;
        for (unsigned j = 0; j < loops + 8; ++j) {
            if (j == 8) start = clock();
            nd2_write(d, ND2_CONTROL + 0x34, 4, cmd);
            nd2_write(d, ND2_CONTROL + 0x38, 4, 16);
            VERIFY(nd2_read(d, ND2_CONTROL + 0x3c, 4) == ND2_OK);
        }
        times[range][t / 2] = clock() - start;
        // Check the whole destination, including untouched rows and margins.
        for (unsigned y = 0; y < HEIGHT; ++y) {
            unsigned top = HEIGHT - h, left = (WIDTH - w) * 4;
            const uint8_t *row = (const uint8_t *)(d->pixels + y * WIDTH);
            for (unsigned x = 0; x < (y < top ? WIDTH * 4 : left); ++x)
                VERIFY(row[x] == 0xb7);
            if (y < top) continue;
            unsigned a = offset + (bottom ? HEIGHT - 1 - y : y - top) * pitch;
            for (unsigned x = 0; x < w * 4; ++x) {
                unsigned j = (a + x) / ND2_PAGE, k = (a + x) % ND2_PAGE;
                VERIFY(row[left + x] == (uint8_t)(j * 53 + k * 7 + (k >> 8)));
            }
        }
    }
    double us[2];
    for (unsigned i = 0; i < 2; ++i) {
        qsort(times[i], PAIRS, sizeof(clock_t), compare_clocks);
        us[i] = ((double)times[i][PAIRS / 2 - 1] + times[i][PAIRS / 2]) *
                0.5e6 / CLOCKS_PER_SEC / loops;
    }
    printf("DIB %ux%u %s %s offset=%u pages=%u pairs=%u scalar=%.3f range=%.3f us/copy\n",
           w, h, bottom ? "bottom" : "top", split ? "split" : "linear",
           offset, count, PAIRS, us[0], us[1]);
    return 1;
}

__attribute__((visibility("default"))) int nd2_page_timing(void)
{
    __typeof__(CPU_STATSAVE) saved = CPU_STATSAVE;
    uint32_t mask = CPU_ADRSMASK;
    uint8_t copy[4 * ND2_PAGE];
    memcpy(copy, mem + 0x60000, sizeof(copy));
    memset(mem + 0x60000, 0, sizeof(copy));
    CPU_CR3 = 0x60018;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    CPU_STAT_PAGING = 1;
    CPU_ADRSMASK = UINT32_MAX;
    memp_write32(0x60000 + 4 * (0x80400000u >> 22), 0x61003);
    memp_write32(0x61000, 0x62003);
    memp_write32(0x60000 + 4 * (0x80800000u >> 22), 0x63003);
    static ND2 d;
    VERIFY(nd2_create(&d, guest_page, NULL));
    d.accelerate = true;
    const uint32_t mode[] = {1024, 768, 32, 4096, 1};
    for (unsigned i = 0; i < 5; ++i) nd2_write(&d, ND2_CONTROL + 8 + 4 * i, 4, mode[i]);
    unsigned w, h;
    VERIFY(nd2_geometry(&d, &w, &h) && w == 1024 && h == 768);
    VERIFY(time_dib(&d, 32, 32, 1, true, true, 32000));
    VERIFY(time_dib(&d, 160, 120, 12, false, true, 5500));
    VERIFY(time_dib(&d, 640, 480, 60, false, true, 360));
    VERIFY(time_dib(&d, 640, 480, 1, true, true, 360));
    VERIFY(time_dib(&d, 1024, 375, 64, false, true, 320));
    VERIFY(time_dib(&d, 1024, 768, 64, false, true, 160));
    VERIFY(time_dib(&d, 1024, 768, 0, false, false, 160));
    nd2_destroy(&d);
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    memcpy(mem + 0x60000, copy, sizeof(copy));
    return 1;
}
