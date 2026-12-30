/* Run only against the throw-away RS lab core and VM.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <zlib.h>
#include <time.h>
#include "motion.h"
#include "lifecycle.inc"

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

static unsigned dx_adapters, dx_done, dx_fills, dx_pass, dx_hardware, dx_hw;

static void dx_report(unsigned key, unsigned value)
{
    switch (key) {
    case 50: printf("DirectDrawEnumerateExA %08x\n", value); CHECK(!value); break;
    case 51: ++dx_adapters; printf("DDraw adapter %u flags=%x\n", dx_adapters, value); break;
    case 52: printf("DDraw PCI %04x:%04x\n", value >> 16, value & 65535); break;
    case 53: printf("DDCAPS %08x\n", value); break;
    case 54: printf("D3D7 device GUID Data1=%08x", value); break;
    case 55:
        dx_hw = !!(value & 0x80000); /* D3DDEVCAPS_HWRASTERIZATION */
        printf(" caps=%08x, %s\n", value, dx_hw ? "hardware" : "software");
        break;
    case 56: printf("D3D7 result=%08x\n", value); break;
    case 57: printf("DDraw result=%08x\n", value); ++dx_done; break;
    case 58: CHECK(dx_adapters == value); break;
    case 60: dx_fills += value; CHECK(value == 1); break;
    case 61: printf("D3D7 centre=%08x", value); break;
    case 62: printf(" corner=%08x\n", value); break;
    case 63: CHECK(value == 1); ++dx_pass; dx_hardware += dx_hw; break;
    case 64: printf("D3D7 failed at step %u\n", value); break;
    default: CHECK(0);
    }
}

extern void v2_rs3d_image(const uint16_t *, unsigned, unsigned, int);
static unsigned demo_running, demo_frames, demo_done, demo_rows;
static uint32_t demo_crc[420];
static const struct { const char *name; unsigned count, shot; } demos[] = {
    {"RSDEMO", 420, 139}, {"RSDX7", 240, 32}, {"RSTEX", 240, 25}
};
enum { DEMOS = sizeof demos / sizeof demos[0] };
extern void v2_median(const char *, unsigned, unsigned);

static void observe_rs3d(void)
{
    np2a_rgb565 f;
    if (!api->get_rgb565(&f) || !f.dirty) return;
    CHECK(f.primary && (!!f.odd == (rs3d == 2)) && f.pitch >= f.width);
    CHECK(f.width == (rs3d == 2 ? 1024 : 800) && f.height == (rs3d == 2 ? 768 : 600));
    uint32_t crc = 0;
    unsigned coverage[2] = {0};
    unsigned capture = demos[demo_done].shot;
    uint16_t *shot = demo_frames == capture ? malloc((size_t)f.width*f.height*2) : NULL;
    if (demo_frames == capture) CHECK(shot);
    for (int y = 0; y < f.height; ++y) {
        const uint16_t *row = (f.odd && (y & 1)) ? f.odd : f.primary;
        row += (f.odd ? y / 2 : y) * f.pitch;
        if (shot) memcpy(shot + y*f.width, row, f.width*2);
        crc = crc32(crc, (const Bytef *)row, f.width*2);
        if (shot) for (int x = 0; x < f.width; ++x) {
            // RSTEX has a gradient floor. Count the bright tiles, not the background.
            coverage[y&1] += demo_done == 2 ? (row[x] >> 11) >= 17 || (row[x] & 0x7e0) >= 0x380
                                            : row[x] != row[0];
        }
    }
    if (!demo_frames || crc != demo_crc[demo_frames-1]) {
        CHECK(demo_frames < sizeof demo_crc / sizeof(*demo_crc));
        for (unsigned i = 0; i < demo_frames; ++i) {
            if (demo_crc[i] == crc) fprintf(stderr, "Duplicate pose %u at %u\n", i+1, demo_frames+1);
            CHECK(demo_crc[i] != crc);
        }
        demo_crc[demo_frames++] = crc;
        if (shot) {
            CHECK(coverage[0] > 16000 && coverage[1] > 16000);
            v2_rs3d_image(shot, f.width, f.height, demo_done);
            printf("RS3D: demo frame %u, %dx%d CRC32=%08x, changed pixels even=%u odd=%u\n",
                   demo_frames, f.width, f.height, crc, coverage[0], coverage[1]);
        }
    }
    free(shot);
}

static void rs3d_report(unsigned key, unsigned value)
{
    switch (key) {
    case 70: CHECK(!reopening && !installing && ids == rs3d && value == rs3d); installing = 1; break;
    case 71: CHECK(installing && !value); installing = 0; break;
    case 72: case 73:
        CHECK(key == 72 + demo_rows && value == 0xf800001f);
        ++demo_rows;
        break;
    case 74:
        CHECK(value == (rs3d | (demo_done << 8)) && demo_rows == 2 && !demo_running && demo_done < DEMOS);
        demo_frames = 0;
        demo_running = 1;
        begin_interval();
        break;
    case 75:
        printf("RS3D exit %08x after %u visible frames\n", value, demo_frames);
        CHECK(!value && demo_running && !wall_start && demo_frames == demos[demo_done].count);
        printf("%s: %u distinct RGB565 frames verified\n", demos[demo_done].name, demo_frames);
        demo_running = 0;
        ++demo_done;
        break;
    case 76:
        CHECK(demo_running && value);
        end_interval(demos[demo_done].name, value);
        break;
    case 77:
        CHECK(reopening && !reopened && !stage && ids == rs3d && value == rs3d);
        reopened = 1;
        break;
    case 79: printf("RSPCI failed at rs3d-guest.h:%u\n", value); break;
    default: CHECK(0);
    }
}

static void board_report(unsigned key, unsigned value)
{
    if (rs3d && key >= 70 && key < 80) { rs3d_report(key, value); return; }
    if (directx) { dx_report(key, value); return; }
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

/* Only the Japanese unsigned-driver prompt with the expected board name. */
static int test_driver_prompt(void)
{
    return driver_prompt(rs3d ? 0x0d86c3b6 : 0x859b6ee9);
}
