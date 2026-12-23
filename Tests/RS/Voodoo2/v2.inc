/* Run only against the throw-away RS lab core and VM.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <zlib.h>
#include <time.h>
#include "motion.h"

extern void v2_select(unsigned);
extern void v2_inventory(void);
extern void v2_probe(void);
extern void v2_check(const char *);
extern void v2_arm(unsigned packets);
extern void v2_disarm(void);
extern int v2_windows_sync(uint16_t *, unsigned);
extern void v2_wdm_reference(const uint16_t *, int);
extern void v2_save_desktop(const uint16_t *, int);
extern void v2_verify_monitor(const uint8_t *, unsigned);
extern void v2_verify_motion(const uint16_t *);

static unsigned installing, synced, captured, due, guest_crc;
static unsigned wide_frames, restored;
static unsigned orbit_start, orbit_elapsed, orbit_count;
static unsigned row_pass;
static uint64_t wall_start, process_start;
static uint16_t *motion;
static const unsigned v2_pass[] = {23, 24, 26, 25, 27};
static const unsigned v2_swap[] = {1, 2, 2, 3, 3};
static uint16_t scan[800*600], display[800*600];

static void begin_interval(void)
{
    CHECK(!wall_start);
    wall_start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    process_start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
}

static void end_interval(const char *name, unsigned guest_ms)
{
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - process_start;
    uint64_t wall = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - wall_start;
    CHECK(wall_start);
    printf("%s: guest_ms=%u process_ns=%llu wall_ns=%llu\n", name, guest_ms,
           (unsigned long long)cpu, (unsigned long long)wall);
    wall_start = 0;
}

static void board_report(unsigned key, unsigned value)
{
    switch (key) {
    case 33:
        CHECK(drawing && value == row_pass && value < 3);
        begin_interval();
        break;
    case 34:
        CHECK(drawing && row_pass < 3);
        end_interval("SLI rows", value);
        ++row_pass;
        break;
    case 30: {
        unsigned slot = value >> 16, voodoo = (value >> 8) & 255, banshee = value & 255;
        printf("PCI 00:%02x.0 SetupAPI compatible: Voodoo2.inf=%u, GAVDBW2K.INF=%u\n", slot, voodoo, banshee);
        CHECK(matching && slot >= 12 && slot <= 13 && voodoo == 1 && !banshee);
        unsigned bit = 1u << (slot - 12);
        CHECK(!(matched & bit));
        matched |= bit;
        break;
    }
    case 31: printf("RSPCI failed at match.h:%u\n", value); break;
    case 16:
        CHECK(drawing && !installing && !errors && ids == 2 && slots == 3);
        installing = 1;
        v2_arm(glide == 2 ? TRI_LIST_COUNT : ORBIT_PACKETS);
        break;
    case 32:
        printf("Glide %u %s: header %08x, %u packets x %u frames expected\n",
               glide, glide == 2 ? "grDrawTriangle" : "grDrawVertexArrayContiguous",
               value, glide == 2 ? TRI_LIST_COUNT : ORBIT_PACKETS, ORBIT_FRAMES);
        CHECK(glide && !packet_header && motion && !orbit_count &&
              value == (glide == 2 ? 0x120014c3u : 0x120017cbu));
        packet_header = value;
        break;
    case 17: printf("RSPCI failed at draw.h:%u\n", value); break;
    case 18:
        installing = 0;
        printf("RSV2.SYS restart requested: %u\n", value);
        break;
    case 28:
        CHECK(value == ORBIT_FRAMES && wide_frames >= 60 && synced == 4 && !motion);
        motion = calloc((size_t)ORBIT_FRAMES * 1024 * 768, sizeof(*motion));
        CHECK(motion);
        orbit_start = frames;
        CHECK(row_pass == 3);
        begin_interval();
        break;
    case 29:
        CHECK(value && !orbit_elapsed && orbit_count == ORBIT_FRAMES);
        orbit_elapsed = value;
        end_interval(glide == 3 ? "Glide strips" : glide ? "Glide triangles" : "WDM strips", value);
        printf("RSV2.SYS: %u updates in %u guest ms, %u emulated frames\n",
               orbit_count, value, frames - orbit_start);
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
        CHECK(synced >= 4 && !restored && f.bytes_per_row >= 4096);
        if (!wide_frames) {
            CHECK(synced == 4 && f.size_changed && f.dirty);
            v2_verify_monitor(f.pixels, f.bytes_per_row);
        } else if (synced > 4 + orbit_count) {
            CHECK(motion && orbit_count < ORBIT_FRAMES && synced == 5 + orbit_count);
            CHECK(!f.size_changed && f.dirty);
            uint16_t *dst = motion + orbit_count * 1024 * 768;
            for (unsigned y = 0; y < 768; ++y) {
                const uint8_t *p = f.pixels + y * f.bytes_per_row;
                for (unsigned x = 0; x < 1024; ++x, p += 4)
                    *dst++ = ((p[2] & 248) << 8) | ((p[1] & 252) << 3) | (p[0] >> 3);
            }
            ++orbit_count;
        } else CHECK(!f.size_changed && !f.dirty);
        ++wide_frames;
        return;
    }
    CHECK(f.width == 800 && f.height == 600);
    if (wide_frames && !restored) {
        CHECK(orbit_elapsed && orbit_count == ORBIT_FRAMES && f.size_changed && f.dirty);
        for (unsigned y = 0; y < 600; ++y) {
            const uint8_t *src = f.pixels + y*f.bytes_per_row;
            for (unsigned x = 0; x < 800; ++x, src += 4) {
                uint16_t pixel = ((src[2] & 248) << 8) | ((src[1] & 252) << 3) | (src[0] >> 3);
                CHECK(display[y*800+x] == pixel);
            }
        }
        v2_verify_motion(motion);
        free(motion);
        motion = NULL;
        restored = 1;
        printf("WDM: %u direct SLI frames; Xe10 800x600 restored, 480000 pixels match\n", wide_frames);
    }
}

#include "dialog.h"

/* Only the Japanese driver prompt naming the test board RSV2. */
static int test_driver_prompt(void)
{
    return driver_prompt(0x859b6ee9);
}
