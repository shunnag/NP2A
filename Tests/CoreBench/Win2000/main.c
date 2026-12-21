/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Smoke test for Windows 2000 Professional (NEC PC-9800, Japanese).
 * No input at the licence prompt or on unfamiliar setup screens. */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define CHECK(call) do { if ((call) != NP2A_OK) { fprintf(stderr, "%s failed\n", #call); exit(1); } } while (0)
extern void sample_setup_cpu(void);
static const np2a_core_api *api;

static void run(unsigned frames)
{
    static int16_t pcm[4096 * 2];
    for (unsigned i = 0; i < frames; i++) {
        api->run_frame();
        uLong audio = 0;
        size_t samples = 0;
        for (size_t n; (n = api->audio_available()) != 0;) {
            if (n > 4096) n = 4096;
            if (api->audio_pull(pcm, n) != n) exit(1);
            audio = crc32(audio, (const Bytef *)pcm, (uInt)n * 4);
            samples += n;
        }
        printf("%llu %llu %zu %08lx ", (unsigned long long)api->frame_count(),
               (unsigned long long)api->emulated_time_ns(), samples, audio);
        sample_setup_cpu();
    }
}

static void screen(const char *label, int height, uLong expected)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f));
    if (f.format != NP2A_PIXEL_FORMAT_BGRX8888 || f.width != 640 || f.height != height) {
        fprintf(stderr, "%s unexpected dimensions or pixel format\n", label);
        exit(1);
    }
    /* CRC of unfiltered RGB scanlines with a zero filter byte on each.
       Omit the unused fourth byte and any host row padding. */
    uint8_t row[1 + 640 * 3] = {0};
    uLong sum = 0;
    for (int y = 0; y < height; y++) {
        const uint8_t *pixel = f.pixels + y * f.bytes_per_row;
        for (int x = 0; x < 640; x++, pixel += 4) {
            row[3 * x + 1] = pixel[2];
            row[3 * x + 2] = pixel[1];
            row[3 * x + 3] = pixel[0];
        }
        sum = crc32(sum, row, sizeof(row));
    }
    if (sum != expected) {
        fprintf(stderr, "Unexpected %s screen (%08lx, expected %08lx). Stopping.\n", label, sum, expected);
        exit(1);
    }
}

static void tap(unsigned key, unsigned frames)
{
    api->key_down(key);
    run(3);
    api->key_up(key);
    run(4 + frames);
}

int main(int argc, char **argv)
{
    /* Private directory, read-only CD, four floppies, HDI or NHD and HAL. */
    if (argc != 9) return 2;
    bool nhd = !strcmp(argv[7], "nhd");
    if ((!nhd && strcmp(argv[7], "hdi")) || strlen(argv[8]) != 1 ||
        argv[8][0] < '0' || argv[8][0] > '2') return 2;
    unsigned choice = argv[8][0] - '0';
    api = np2a_core_ia32();
    np2a_config c;
    api->config_init(&c);
    c.base_dir = argv[1];
    c.cpu_multiplier = 16;
    c.sample_rate = 44100;
    c.deterministic = true;
    CHECK(api->initialize(&c));
    api->set_save_on_terminate(false);
    size_t i = 0;
    while (i < api->cpu_preset_count() && strcmp(api->cpu_preset_name(i), "Intel Pentium III")) i++;
    if (i == api->cpu_preset_count()) return 1;
    CHECK(api->cpu_preset_apply(i));
    api->reset();
    if (api->cpu_preset_current() != (int)i) return 1;
    char hdd[4096];
    int length = snprintf(hdd, sizeof(hdd), "%s/system.%s", argv[1], argv[7]);
    if (length < 0 || (size_t)length >= sizeof(hdd)) return 1;
    CHECK(api->create_hard_disk(hdd, nhd ? NP2A_HDD_NHD_EMPTY : NP2A_HDD_HDI_EMPTY, 1024));
    CHECK(api->hdd_set(NP2A_HDD_IDE0, hdd));
    CHECK(api->cd_insert(argv[2]));
    CHECK(api->fdd_insert(0, argv[3], true));
    api->reset();
    if (choice) {
        /* The menu starts on Other. Verify the highlighted entry before
           confirming and refuse to send keys to a different installer. */
        const uLong choices[] = {0xebabf8d6, 0x61a6294a, 0x591ee7da};
        run(780);
        screen("F6 prompt", 400, 0x84e89f2e);
        tap(0x66, 1300);  /* F5 */
        screen("F5 menu", 400, choices[0]);
        for (unsigned i = 1; i <= choice; ++i) {
            tap(0x3a, 60);
            screen("HAL choice", 400, choices[i]);
        }
        tap(0x1c, 1300);
    } else {
        run(2700);
    }
    const uLong prompts[3] = {0x2726d837, 0xd06ff2c7, 0xfc08886c};
    const unsigned waits[3] = {2550, 2200, 3500};
    for (unsigned slot = 0; slot < 3; slot++) {
        screen("floppy change", 400, prompts[slot]);
        CHECK(api->fdd_insert(0, argv[4 + slot], true));
        run(100);
        tap(0x1c, waits[slot]);
    }
    screen("welcome", 480, 0x8a89e4fe);
    tap(0x1c, 1000);
    screen("CD-ROM request", 480, 0x275c07a4);
    tap(0x1c, 950);
    screen("licence agreement", 480, 0xcf4d0cfa);

    /* Keep the I/O hole out of the final RAM check. */
    uint8_t buf[65536];
    uLong ram = 0;
    for (uint32_t address = 0; address < 64 * 1024 * 1024; address += sizeof(buf)) {
        if (address >= 0xa0000 && address < 0x100000) continue;
        CHECK(api->debug_read_memory(address, buf, sizeof(buf)));
        ram = crc32(ram, buf, sizeof(buf));
    }
    printf("RAM=%08lx\n", ram);
    api->terminate();
    return 0;
}
