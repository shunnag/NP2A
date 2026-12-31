/* Reproduce a Windows 2000 time slice on a temporary HDI. Nothing here
 * is compiled into the app. Copyright (c) 2026 shunnag. MIT licence. */
#include <NP2ACoreAPI.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <zlib.h>

#define OK(call) do { if ((call) != NP2A_OK) { \
    fprintf(stderr, "line %d: %s failed\n", __LINE__, #call); return 1; } } while (0)

int main(int argc, char **argv)
{
    if (argc != 6) return 2;
    struct stat hd, local;
    if (lstat("system.hdi", &local) || !S_ISREG(local.st_mode) || local.st_nlink != 1 ||
        lstat(argv[2], &hd) || hd.st_dev != local.st_dev || hd.st_ino != local.st_ino) return 2;
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config cfg;
    api->config_init(&cfg);
    cfg.base_dir = argv[1];
    cfg.cpu_multiplier = 32;
    cfg.sample_rate = 44100;
    cfg.deterministic = true;
    OK(api->initialize(&cfg));
    api->set_save_on_terminate(false);
    OK(api->rs_processors(2));
    size_t i = 0;
    while (i < api->cpu_preset_count() && strcmp(api->cpu_preset_name(i), "RS-CPU (IA-32)")) ++i;
    if (i >= api->cpu_preset_count()) return 1;
    OK(api->cpu_preset_apply(i));
    OK(api->hdd_set(NP2A_HDD_IDE0, argv[2]));
    api->reset();
    int playback = strcmp(argv[3], "-");
    if (playback) OK(api->state_load(argv[3]));
    /* A state can reopen an absolute path independently of hdd_set.
     * Check the actual media, including any unexpected additional drives,
     * before the first guest instruction. hdd_get reports configuration. */
    char expected[PATH_MAX + 16], mounted[sizeof(expected)];
    int length = snprintf(expected, sizeof(expected), "ide0\thdd\t%s\n", argv[2]);
    if (length < 0 || (size_t)length >= sizeof(expected) ||
        api->images_in_use(mounted, sizeof(mounted)) != NP2A_OK || strcmp(mounted, expected) ||
        lstat(argv[2], &hd) || !S_ISREG(hd.st_mode) || hd.st_nlink != 1 ||
        hd.st_dev != local.st_dev || hd.st_ino != local.st_ino) {
        fprintf(stderr, "Expected only the current temporary system.hdi in IDE0\n");
        api->terminate();
        return 3;
    }
    unsigned frames = (unsigned)atoi(argv[4]);
    uLong sound = 0;
    int16_t pcm[8192];
    uint64_t cpu0 = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    uint64_t wall0 = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    for (unsigned f = 0; f < frames; ++f) {
        api->run_frame();
        for (size_t n; (n = api->audio_available());) {
            if (n > 4096) n = 4096;
            if (api->audio_pull(pcm, n) != n) return 1;
            sound = crc32(sound, (const Bytef *)pcm, (unsigned)n * 4);
        }
    }
    uint64_t wall = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - wall0;
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu0;
    np2a_rs_status status = {0};
    np2a_framebuffer video;
    OK(api->rs_get_status(&status));
    OK(api->get_framebuffer(&video));
    if (status.processors != 2 || !status.apic_present ||
        video.format != NP2A_PIXEL_FORMAT_BGRX8888 || !video.pixels) return 1;
    uLong pixels = 0;
    for (int y = 0; y < video.height; ++y)
        pixels = crc32(pixels, video.pixels + y * video.bytes_per_row, video.width * 4);
    /* statsave records the host HDI mtime. The launcher creates a fresh
     * disposable system.hdi in the working directory for every run. */
    const struct timeval epoch[2] = {{946771200, 0}, {946771200, 0}};
    /* Empty stdio before changing the timestamp. sxsi_allflash() in
     * state_save closes the stream and would otherwise write it again. */
    if (fflush(NULL) || utimes("system.hdi", epoch)) return 1;
    OK(api->state_save(argv[5]));
    api->terminate();
    printf("frames=%u online=%x starts=%llu ipis=%llu screen=%dx%d-%08lx pcm=%08lx "
           "decoded=%llu compiled=%llu runs=%llu wall_ns=%llu cpu_ns=%llu\n",
           frames, status.online_mask, (unsigned long long)status.starts, (unsigned long long)status.ipis,
           video.width, video.height, pixels, sound,
           (unsigned long long)status.decoded, (unsigned long long)status.compiled,
           (unsigned long long)status.runs, (unsigned long long)wall, (unsigned long long)cpu);
    return 0;
}
