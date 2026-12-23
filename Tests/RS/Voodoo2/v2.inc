/* Run only against the throw-away RS lab core and VM.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <zlib.h>

extern void v2_select(unsigned);
extern void v2_inventory(void);
extern void v2_probe(void);
extern void v2_check(const char *);
extern void v2_arm(void);
extern void v2_disarm(void);
extern int v2_windows_sync(uint16_t *, unsigned);
extern void v2_wdm_reference(const uint16_t *, int);
extern void v2_save_desktop(const uint16_t *, int);
extern void v2_verify_monitor(const uint8_t *, unsigned);

static unsigned installing, synced, captured, due, guest_crc;
static unsigned wide_frames, restored;
static const unsigned v2_pass[] = {23, 24, 26, 25, 27};
static const unsigned v2_swap[] = {1, 2, 2, 3, 3};
static uint16_t scan[800*600], display[800*600];

static void board_report(unsigned key, unsigned value)
{
    switch (key) {
    case 16:
        CHECK(drawing && !installing && !errors && ids == 2 && slots == 3);
        installing = 1;
        v2_arm();
        break;
    case 17: printf("RSPCI failed at draw.h:%u\n", value); break;
    case 18:
        installing = 0;
        printf("RSV2.SYS restart requested: %u\n", value);
        break;
    case 23: case 24: case 25: case 26: case 27:
        CHECK(drawing && stage && captured < 5 && key == v2_pass[captured] && !due);
        printf("RSPCI returned CRC32=%08x, swap %u, %s\n", value, synced, key < 26 ? "raw" : "header");
        guest_crc = value;
        due = frames + 60;
        break;
    default: CHECK(0);
    }
}

static void desktop(void)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK && f.format == NP2A_PIXEL_FORMAT_BGRX8888);
    CHECK(f.width == 800 && f.height == 600 && synced == v2_swap[captured]);
    for (int y = 0; y < 600; ++y) {
        const uint8_t *p = f.pixels + y * f.bytes_per_row;
        for (int x = 0; x < 800; ++x, p += 4)
            display[800*y+x] = ((p[2] & 248) << 8) | ((p[1] & 252) << 3) | (p[0] >> 3);
    }
    CHECK(guest_crc == crc32(0, (const Bytef *)scan, sizeof scan));
    if (v2_pass[captured] < 26) {
        v2_wdm_reference(scan, synced == 2);
        unsigned wrong = 0;
        for (int i = 0; i < 800*600; ++i) wrong += display[i] != scan[i];
        printf("WDM: %u / 480000 pixels differ on the Windows desktop\n", wrong);
        CHECK(!wrong);
    } else {
        /* Only export after comparing the entire raw frame and
         * verifying the guest changed just the diagnostic header. */
        CHECK(!memcmp(display + 72*800, scan + 72*800, (600-72)*800*2));
        CHECK(memcmp(display, scan, 72*800*2));
        v2_save_desktop(display, synced == 2);
    }
    captured++;
    due = 0;
}

static void observe_output(void)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK && f.format == NP2A_PIXEL_FORMAT_BGRX8888);
    if (f.width == 1024 && f.height == 768) {
        CHECK(synced == 4 && !restored);
        if (!wide_frames) {
            CHECK(f.size_changed && f.dirty);
            v2_verify_monitor(f.pixels, f.bytes_per_row);
        } else CHECK(!f.size_changed && !f.dirty);
        ++wide_frames;
        return;
    }
    CHECK(f.width == 800 && f.height == 600);
    if (wide_frames && !restored) {
        CHECK(wide_frames >= 60 && f.size_changed && f.dirty);
        for (unsigned y = 0; y < 600; ++y) {
            const uint8_t *src = f.pixels + y*f.bytes_per_row;
            for (unsigned x = 0; x < 800; ++x, src += 4) {
                uint16_t pixel = ((src[2] & 248) << 8) | ((src[1] & 252) << 3) | (src[0] >> 3);
                CHECK(display[y*800+x] == pixel);
            }
        }
        restored = 1;
        printf("WDM: %u direct SLI frames; Xe10 800x600 restored, 480000 pixels match\n", wide_frames);
    }
}

static unsigned area(const np2a_framebuffer *f, int x, int y, int w, int h)
{
    uint8_t line[800*3];
    unsigned sum = 0;
    for (int j = 0; j < h; ++j) {
        const uint8_t *p = f->pixels + (j + y) * f->bytes_per_row + 4*x;
        for (int i = 0; i < w; ++i, p += 4) {
            line[i*3] = p[2]; line[i*3+1] = p[1]; line[i*3+2] = p[0];
        }
        sum = (unsigned)crc32(sum, line, (unsigned)w * 3);
    }
    return sum;
}

/* Only in the --draw VM. Match the Japanese dialog, the exact RSV2
 * test board name and the prompt with Yes focused. Never answer an
 * unknown dialog or modify the Windows driver-signing policy. */
static int test_driver_prompt(void)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK);
    return f.width == 800 && f.height == 600 && f.format == NP2A_PIXEL_FORMAT_BGRX8888 &&
           area(&f, 319, 262, 301, 31) == 0x859b6ee9 &&
           area(&f, 146, 139, 508, 18) == 0xc55c05cd &&
           area(&f, 319, 363, 322, 62) == 0x98769ea6;
}
