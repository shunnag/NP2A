/* Included by the host-side mouse test only.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <time.h>
extern unsigned rs_test_shape(void);

typedef unsigned char Capture[256][480][3];

/* Exclude the clock and tray, whose contents and startup order can vary.
 * Ignore the unused fourth byte of BGRX even for an unchanged desktop. */
static void capture(Capture pixels)
{
    np2a_framebuffer fb;
    CHECK(api->get_framebuffer(&fb) == NP2A_OK && fb.width == 1024 && fb.height == 768);
    CHECK(fb.format == NP2A_PIXEL_FORMAT_BGRX8888 && fb.pixels && fb.bytes_per_row >= 4096);
    for (int y = 0; y < 256; y++) {
        const unsigned char *row = (const unsigned char *)fb.pixels + (y + 160) * fb.bytes_per_row;
        for (int x = 0; x < 480; x++) {
            const unsigned char *bgr = row + 4 * (x + 224);
            for (int c = 0; c < 3; c++) pixels[y][x][c] = bgr[2 - c];
        }
    }
}

static void check_pointer(int enabled)
{
    static Capture baseline, current, previous;
    np2a_rs_status s = {0};
    run(18000);
    CHECK(api->rs_get_status(&s) == NP2A_OK && s.processors == 2 && s.online_mask == 3);
    api->mouse_position(true, 28928, 25600);
    run(120);
    CHECK(api->mouse_position_used() && !!rs_test_shape() == enabled);
    capture(baseline);
    CHECK(api->state_save("cursor.s0") == NP2A_OK);
    FILE *out = fopen("samples.rgb", "wb");
    CHECK(out);
    for (unsigned pass = 0; pass < 3; pass++) {
        unsigned changes = 0;
        uint64_t start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
        for (unsigned i = 0; i < 192; i++) {
            unsigned pos = (i + pass * 64) % 192;
            api->mouse_position(true, 16448 + pos * 128, 16448 + pos * 64);
            for (int f = 0; f < 4; f++) {
                run(1);
                np2a_framebuffer fb;
                CHECK(api->get_framebuffer(&fb) == NP2A_OK && api->mouse_position_used());
                changes += fb.dirty;
            }
        }
        uint64_t elapsed = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - start;
        printf("Pointer enabled=%d format=%04x pass=%u frames=768 dirty=%u process_ns=%llu\n",
               enabled, rs_test_shape(), pass + 1, changes, (unsigned long long)elapsed);
        CHECK(changes >= 192 && !!rs_test_shape() == enabled);
        run(80);
        capture(current);
        CHECK(memcmp(current, baseline, sizeof current) != 0);
        CHECK(!pass || memcmp(current, previous, sizeof current));
        CHECK(fwrite(current, 1, sizeof current, out) == sizeof current);
        memcpy(previous, current, sizeof current);
    }
    CHECK(!fclose(out));
    CHECK(api->state_load("cursor.s0") == NP2A_OK);
    capture(current);
    CHECK(!memcmp(current, baseline, sizeof current) && !!rs_test_shape() == enabled);
    puts("Pointer moved and pre-sweep image restored");
}
