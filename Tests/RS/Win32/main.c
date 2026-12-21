/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Boot a disposable HDI copy to a logged-in Explorer desktop. Use the
 * guest Start menu and Run dialog. No keyboard input outside that VM. */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(call) do { if ((call) != NP2A_OK) { fprintf(stderr, "%s failed\n", #call); exit(1); } } while (0)
extern int rs_test_win32_done(void);
extern void rs_test_win32_idle(unsigned);
extern int rs_test_win32_report(unsigned, unsigned);
static const np2a_core_api *api;

static void run(unsigned n)
{
    static int16_t pcm[4096 * 2];
    while (n--) {
        api->run_frame();
        for (size_t size; (size = api->audio_available()) != 0;) {
            if (size > 4096) size = 4096;
            if (api->audio_pull(pcm, size) != size) exit(1);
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

enum { X87, SMP, CONTEXT };

static void launch(unsigned probe)
{
    api->key_down(0x74);
    key(0x00);  /* Ctrl+Esc */
    api->key_up(0x74);
    run(240);
    key(0x13);  /* R */
    run(240);
    /* A:\RSX87.EXE, A:\RSSMP.EXE or A:\RSCTX.EXE on a Japanese PC-98 keyboard. */
    static const uint8_t path[][12] = {
        {0x1d, 0x27, 0x0d, 0x13, 0x1e, 0x2a, 8, 7, 0x31, 0x12, 0x2a, 0x12},
        {0x1d, 0x27, 0x0d, 0x13, 0x1e, 0x1e, 0x2f, 0x19, 0x31, 0x12, 0x2a, 0x12},
        {0x1d, 0x27, 0x0d, 0x13, 0x1e, 0x2b, 0x14, 0x2a, 0x31, 0x12, 0x2a, 0x12}
    };
    for (size_t i = 0; i < sizeof(path[0]); ++i) key(path[probe][i]);
    key(0x1c);
}

int main(int argc, char **argv)
{
    if (argc != 9) return 2;
    unsigned cpus = (unsigned)atoi(argv[3]);
    unsigned boot = (unsigned)atoi(argv[4]);
    bool lab = !strcmp(argv[5], "lab");
    unsigned repeat = (unsigned)atoi(argv[5]);
    unsigned expected = (unsigned)atoi(argv[6]);
    bool board = atoi(argv[7]) != 0;
    unsigned idle = (unsigned)atoi(argv[8]);
    if (idle > boot || (lab && !idle)) return 2;
    if (!cpus || cpus > 8 || (cpus & (cpus - 1)) || !boot || (!lab && !repeat) ||
        !expected || expected > cpus || (expected & (expected - 1))) return 2;
    setbuf(stdout, NULL);
    api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.cpu_multiplier = 16;
    config.sample_rate = 44100;
    config.deterministic = true;
    CHECK(api->initialize(&config));
    api->set_save_on_terminate(false);
    CHECK(api->rs_processors(cpus));
    size_t i = 0;
    while (i < api->cpu_preset_count() && strcmp(api->cpu_preset_name(i), "RS (IA-32)")) i++;
    if (i == api->cpu_preset_count()) return 1;
    CHECK(api->cpu_preset_apply(i));
    if (lab) {
        CHECK(api->fdd_insert(0, argv[2], true));
    } else {
        char hdd[4096];
        if (snprintf(hdd, sizeof(hdd), "%s/system.hdi", argv[1]) >= (int)sizeof(hdd)) return 1;
        CHECK(api->hdd_set(NP2A_HDD_IDE0, hdd));
    }
    api->reset();
    run(boot - idle);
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
    api->terminate();
    return 0;
}
