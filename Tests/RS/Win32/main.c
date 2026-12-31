/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Boot a disposable HDI copy to a logged-in Explorer desktop. Use the
 * guest Start menu and Run dialog. No keyboard input outside that VM. */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(call) do { if ((call) != NP2A_OK) { fprintf(stderr, "%s failed\n", #call); exit(1); } } while (0)
extern int rs_test_win32_done(void);
extern void rs_test_win32_idle(unsigned);
extern int rs_test_win32_report(unsigned, unsigned);
extern int rs_test_win32_display(unsigned, unsigned, unsigned, unsigned);
extern void rs_test_win32_disk(unsigned);
static const np2a_core_api *api;
static bool listen;
static unsigned peak;

static void run(unsigned n)
{
    static int16_t pcm[4096 * 2];
    while (n--) {
        api->run_frame();
        for (size_t size; (size = api->audio_available()) != 0;) {
            if (size > 4096) size = 4096;
            if (api->audio_pull(pcm, size) != size) exit(1);
            if (listen) for (size_t i = 0; i < size * 2; ++i) {
                unsigned value = (unsigned)abs(pcm[i]);
                if (value > peak) peak = value;
            }
        }
    }
}

static void key(unsigned k)
{
    api->key_down(k);
    run(3);
    api->key_up(k);
    run(4);
}

enum { X87, SMP, CONTEXT, INFO, DESKTOP, FIR, INTEGER, RAM, BRANCH, PIXELS, TEXT_OUT, EFFECTS, SCALE, REGIONS };
static const char *data_bus;

static void launch(unsigned probe)
{
    api->key_down(0x74);
    key(0x00);  /* Ctrl+Esc */
    api->key_up(0x74);
    run(240);
    key(0x13);  /* R */
    run(240);
    /* Key positions on a Japanese PC-98 keyboard. */
    static const char map[] = "@1234567890-^\\@@" "qwertyuiop@[@asdfghjkl;:]zxcvbnm,./@ ";
    static const char *paths[] = {
        "a:\\rsx87.exe", "a:\\rssmp.exe", "a:\\rsctx.exe", "a:\\rsinfo.exe", "a:\\rsdesk.exe",
        "a:\\rspcm.exe", "a:\\rsint.exe", "a:\\rsram.exe", "a:\\rsjump.exe", "a:\\rsgdi.exe",
        "a:\\rstext.exe", "a:\\rsfx.exe", "a:\\rsscale.exe", "a:\\rscopy.exe"
    };
    const char *tool = data_bus && probe == DESKTOP ? "a:\\rsdata.bat" : paths[probe];
    for (const char *p = tool; *p; ++p) {
        const char *scan = strchr(map, *p);
        if (!scan) exit(2);
        key((unsigned)(scan - map));
    }
    key(0x1c);
}

int main(int argc, char **argv)
{
    if (argc != 11) return 2;
    unsigned cpus = (unsigned)atoi(argv[3]);
    unsigned boot = (unsigned)atoi(argv[4]);
    bool lab = !strcmp(argv[5], "lab");
    unsigned repeat = (unsigned)atoi(argv[5]);
    unsigned expected = (unsigned)atoi(argv[6]);
    bool board = atoi(argv[7]) != 0;
    unsigned idle = (unsigned)atoi(argv[8]);
    unsigned multiplier = (unsigned)atoi(argv[9]);
    bool desktop = atoi(argv[10]) != 0;
    if (!multiplier || multiplier > 64) return 2;
    if (idle > boot || (lab && !idle)) return 2;
    if (!cpus || cpus > 8 || (cpus & (cpus - 1)) || !boot || (!lab && !repeat) ||
        !expected || expected > cpus || (expected & (expected - 1))) return 2;
    setbuf(stdout, NULL);
    api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.cpu_multiplier = multiplier;
    config.sample_rate = 44100;
    config.deterministic = true;
    CHECK(api->initialize(&config));
    api->set_save_on_terminate(false);
    CHECK(api->rs_processors(cpus));
    size_t i = 0;
    while (i < api->cpu_preset_count() && strcmp(api->cpu_preset_name(i), "RS-CPU (IA-32)")) i++;
    if (i == api->cpu_preset_count()) return 1;
    CHECK(api->cpu_preset_apply(i));
    if (lab) {
        CHECK(api->fdd_insert(0, argv[2], true));
    } else {
        char hdd[4096];
        if (snprintf(hdd, sizeof(hdd), "%s/system.hdi", argv[1]) >= (int)sizeof(hdd)) return 1;
        CHECK(api->hdd_set(NP2A_HDD_IDE0, hdd));
        data_bus = getenv("NP2A_TEST_DATA");
        if (data_bus) {
            if (!desktop || (strcmp(data_bus, "ide") && strcmp(data_bus, "npstor"))) return 2;
            if (snprintf(hdd, sizeof(hdd), "%s/data.hdi", argv[1]) >= (int)sizeof(hdd)) return 1;
            np2a_hdd_slot slot = !strcmp(data_bus, "ide") ? NP2A_HDD_IDE2 : NP2A_HDD_SCSI0;
            CHECK(api->hdd_set(slot, hdd));
            rs_test_win32_disk(slot);
        }
    }
    api->reset();
    /* Fixed frame count, not a heuristic for the Explorer ready time.
     * Keep initialization, cloning and idle work outside this interval. */
    uint64_t startCPU = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    uint64_t startWall = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    run(boot - idle);
    uint64_t stopWall = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    uint64_t stopCPU = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    if (!lab && boot > idle)
        printf("Startup frames=%u host_ns=%llu process_ns=%llu\n", boot - idle,
               (unsigned long long)(stopWall - startWall), (unsigned long long)(stopCPU - startCPU));
    if (idle) {
        rs_test_win32_idle(0);
        run(idle);
        rs_test_win32_idle(idle);
    }
    np2a_rs_status s = {0};
    CHECK(api->rs_get_status(&s));
    printf("Booted %u frames, fitted=%u APIC=%d online=%x starts=%llu JIT=%d\n",
           boot, s.processors, s.apic_present, s.online_mask, (unsigned long long)s.starts, s.jit && s.runs != 0);
    const char *mode = getenv("NP2A_RS_ENGINE");
    bool portable = mode && !strcmp(mode, "portable");
    if (s.apic_present != board || s.online_mask != (1u << expected) - 1 || s.processors != cpus ||
        s.requested != (portable ? NP2A_RS_PORTABLE : NP2A_RS_AUTOMATIC) ||
        (portable ? s.jit || s.runs : !s.jit || !s.runs)) return 1;
    if (lab) {
        api->terminate();
        return 0;
    }
    CHECK(api->fdd_insert(0, argv[2], true));
    run(180);
    /* The preemption test runs once, outside both measured workloads. */
    for (unsigned pass = 0; pass <= repeat * 2; ++pass) {
        unsigned probe = pass == repeat * 2 ? CONTEXT : (pass & 1) ? X87 : SMP;
        launch(probe);
        for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
        if (rs_test_win32_report(expected, probe)) return 1;
        run(550);
    }
    if (desktop) {
        for (unsigned pass = 0; pass <= repeat; ++pass) {
            unsigned probe = pass ? DESKTOP : INFO;
            launch(probe);
            listen = probe == INFO;
            for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
            listen = false;
            if (probe == INFO) {
                np2a_framebuffer fb;
                CHECK(api->get_framebuffer(&fb));
                if (rs_test_win32_display(expected, fb.width, fb.height, peak)) return 1;
            } else if (rs_test_win32_report(expected, probe)) return 1;
            run(550);
        }
    }
    if (getenv("NP2A_TEST_PCM")) {
        for (unsigned pass = 0; pass < repeat; ++pass) {
            launch(FIR);
            for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
            if (rs_test_win32_report(expected, FIR)) return 1;
            run(550);
        }
    }
    if (getenv("NP2A_TEST_LOOPS")) {
        for (unsigned pass = 0; pass < repeat; ++pass) {
            for (unsigned probe = INTEGER; probe <= BRANCH; ++probe) {
                launch(probe);
                for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
                if (rs_test_win32_report(expected, probe)) return 1;
                run(550);
            }
        }
    }
    if (getenv("NP2A_TEST_PIXELS")) {
        launch(PIXELS);
        for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
        if (rs_test_win32_report(expected, PIXELS)) return 1;
        run(550);
    }
    static const char *graphics[] = {"NP2A_TEST_TEXT", "NP2A_TEST_EFFECTS", "NP2A_TEST_SCALE", "NP2A_TEST_REGIONS"};
    for (unsigned probe = TEXT_OUT; probe <= REGIONS; ++probe) {
        if (!getenv(graphics[probe - TEXT_OUT])) continue;
        for (unsigned pass = 0; pass < repeat; ++pass) {
            launch(probe);
            for (unsigned n = 0; n < 8000 && !rs_test_win32_done(); ++n) run(1);
            if (rs_test_win32_report(expected, probe)) return 1;
            run(550);
        }
    }
    api->terminate();
    return 0;
}
