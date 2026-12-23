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
extern void v2_wdm_reference(const uint16_t *);
extern void v2_save_desktop(const uint16_t *);

static unsigned installing, synced, captured, due, guest_crc;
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
    case 20: case 21:
        CHECK(drawing && stage && key == 20 + captured && !due);
        printf("RSPCI returned CRC32=%08x, pass %u\n", value, key-19);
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
    CHECK(f.width == 800 && f.height == 600 && synced == 1);
    for (int y = 0; y < 600; ++y) {
        const uint8_t *p = f.pixels + y * f.bytes_per_row;
        for (int x = 0; x < 800; ++x, p += 4)
            display[800*y+x] = ((p[2] & 248) << 8) | ((p[1] & 252) << 3) | (p[0] >> 3);
    }
    CHECK(guest_crc == crc32(0, (const Bytef *)scan, sizeof scan));
    if (!captured) {
        v2_wdm_reference(scan);
        unsigned wrong = 0;
        for (int i = 0; i < 800*600; ++i) wrong += display[i] != scan[i];
        printf("WDM: %u / 480000 pixels differ on the Windows desktop\n", wrong);
        CHECK(!wrong);
    } else {
        /* The guest only adds a diagnostic header to its second frame.
         * Never export a screenshot of an unrelated window or desktop. */
        CHECK(!memcmp(display + 72*800, scan + 72*800, (600-72)*800*2));
        CHECK(memcmp(display, scan, 72*800*2));
        v2_save_desktop(display);
    }
    captured++;
    due = 0;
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
