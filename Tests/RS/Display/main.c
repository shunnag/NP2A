/*
 * Non-interactive PC-9821 probe. Invoked only on a temporary copy.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

int display_start(int, int, int, int, int);
void display_begin(int);
void display_sample(void);
int display_finish(void);

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "display check failed at line %d: %s\n", __LINE__, #expr); \
    return 1; \
} } while (0)

int main(int argc, char **argv)
{
    if (argc != 11 && argc != 12) return 2;
    FILE *timing = argc == 12 ? fopen(argv[11], "w") : NULL;
    REQUIRE(argc != 12 || timing);
    const np2a_core_api *api = np2a_core_ia32();
    int frames = atoi(argv[3]), mult = atoi(argv[4]), wait = atoi(argv[5]);
    int rate = atoi(argv[6]), processors = atoi(argv[7]);
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.cpu_multiplier = mult;
    config.sample_rate = rate;
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    if (processors) {
        REQUIRE(api->rs_processors(processors) == NP2A_OK);
        size_t i = 0;
        while (i < api->cpu_preset_count() && strcmp(api->cpu_preset_name(i), "RS-CPU (IA-32)")) i++;
        REQUIRE(i < api->cpu_preset_count() && api->cpu_preset_apply(i) == NP2A_OK);
        api->reset();
    }
    if (strstr(argv[2], "/hdd.hdi")) {
        REQUIRE(api->hdd_set(NP2A_HDD_IDE0, argv[2]) == NP2A_OK);
        api->reset();
    } else {
        REQUIRE(api->fdd_insert(0, argv[2], true) == NP2A_OK);
    }
    REQUIRE(api->audio_sample_rate() == rate);
    REQUIRE(display_start(atoi(argv[8]), atoi(argv[9]), atoi(argv[10]), mult, wait));
    puts("frame,ns,screen,audio,lit,cs,ip,display,access,b0,r0,g0,e0,b1,r1,g1,e1,tram");
    for (int i = 0; i < frames; i++) {
        display_begin(i);
        uint64_t begin = timing ? clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) : 0;
        api->run_frame();
        if (timing) {
            uint64_t ns = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - begin;
            REQUIRE(fprintf(timing, "%llu\n", (unsigned long long)ns) > 0);
        }
        np2a_framebuffer fb;
        REQUIRE(api->get_framebuffer(&fb) == NP2A_OK);
        uLong screen = 0, audio = 0;
        unsigned lit = 0;
        for (int y = 0; y < fb.height; y++) {
            const uint8_t *row = fb.pixels + (size_t)y * fb.bytes_per_row;
            screen = crc32(screen, row, 4 * fb.width);
            if (y % 4 == 0) for (int x = 0; x < fb.width; x += 4)
                lit += !!(row[4*x] | row[4*x+1] | row[4*x+2]);
        }
        static int16_t pcm[8192 * 2];
        for (size_t n; (n = api->audio_available()) != 0;) {
            if (n > 8192) n = 8192;
            REQUIRE(api->audio_pull(pcm, n) == n);
            audio = crc32(audio, (const Bytef *)pcm, (uInt)n * 4);
        }
        printf("%d,%llu,%08lx,%08lx,%u", i, (unsigned long long)api->emulated_time_ns(),
               screen, audio, lit);
        display_sample();
    }
    if (timing) REQUIRE(fclose(timing) == 0);
    if (strstr(argv[2], "/real-int.hdm")) {
        // Equal checksums during BIOS boot do not exercise the test.
        uint32_t progress = 0;
        REQUIRE(api->debug_read_memory(0x26000, &progress, sizeof(progress)) == NP2A_OK);
        if (!progress) {
            fprintf(stderr, "No INT loop progress. Allow more boot frames.\n");
            return 1;
        }
    }
    REQUIRE(display_finish());
    api->terminate();
    REQUIRE(!ferror(stdout) && fflush(stdout) == 0);
    return 0;
}
