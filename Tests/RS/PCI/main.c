/* Shared Windows PCI trials. Every boot runs on a private copy.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const np2a_core_api *api;
static unsigned frames, errors, total, boards, ids, slots, done, bridge, cpus;
static int preparing;
static unsigned stage;
#ifdef RS_V2_LAB
static unsigned installing_copy, reopening, reopened;
static unsigned drawing, matching, matched, glide, packet_header, directx, rs3d;
#endif
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "frame %u, line %d: %s\n", frames, __LINE__, #x); exit(1); \
} } while (0)

#ifdef RS_V2_LAB
#include "v2.inc"
#endif

void pci_guest_report(unsigned key, unsigned value)
{
    switch (key) {
    case 0: break;
    case 1: printf("SetupAPI error %u\n", value); ++errors; break;
    case 2: printf("PnP PCI 121a:%04x", value); ids += value == 2; break;
    case 3: CHECK(!value); printf(" bus=%u", value); break;
    case 4:
        printf(" address=%08x", value);
        if (value == (12u << 16)) slots |= 1;
        if (value == (13u << 16)) slots |= 2;
        break;
    case 5: printf(" status=%08x", value); break;
    case 6: printf(" problem=%u\n", value); break;
    case 7: total = value; break;
    case 8: boards = value; done++; break;
    case 9: printf("PCI start before setup: %08x\n", value); break;
    case 10: printf("PCI critical device match: %08x\n", value); break;
    case 11: printf("PCI start after setup: %08x\n", value); break;
    case 12: CHECK(preparing); break;
    case 13: printf("NEC C-bus bridge match: %08x\n", value); break;
    case 14: printf("IDE critical device match: %08x\n", value); break;
    case 15: stage = value; ids = slots = bridge = 0; break;
    case 19:
        printf("NEC PCI-to-C98 bridge 1033:0001: started=%u isapnp=%u\n",
               value & 1, (value >> 1) & 1);
        bridge = value;
        break;
    case 22: cpus = value; printf("Windows logical CPUs: %u\n", cpus); break;
#ifdef RS_V2_LAB
    default: board_report(key, value);
#else
    default: CHECK(0);
#endif
    }
}

static void run(unsigned n)
{
    int16_t sound[8192];
    while (n--) {
        api->run_frame();
#ifdef RS_V2_LAB
        if (rs3d && demo_running) observe_rs3d();
        if (drawing) {
            synced += v2_windows_sync(scan, 800*600);
            if (due && frames >= due) desktop();
            if (captured == 5 && !restored) observe_output();
        }
#endif
        for (size_t left; (left = api->audio_available()); ) {
            if (left > 4096) left = 4096;
            CHECK(api->audio_pull(sound, left) == left);
        }
        if (++frames % 5000 == 0) {
            np2a_framebuffer f;
            np2a_rs_status s = {0};
            CHECK(api->get_framebuffer(&f) == NP2A_OK && api->rs_get_status(&s) == NP2A_OK);
            printf("frame=%u online=%x display=%dx%d\n", frames, s.online_mask, f.width, f.height);
        }
    }
}

static void tap(unsigned k)
{
    api->key_down(k);
    run(3);
    api->key_up(k);
    run(5);
}

static void probe_windows(const char *fd, unsigned count)
{
    static const char map[] = "@1234567890-^\\@@qwertyuiop@[@asdfghjkl;:]zxcvbnm,./@ ";
    run(18000);
#ifdef RS_V2_LAB
    v2_inventory();
#endif
    np2a_rs_status s = {0};
    CHECK(api->rs_get_status(&s) == NP2A_OK);
    CHECK(s.processors == 2 && s.online_mask == 3 && s.apic_present);
    CHECK(api->fdd_insert(0, fd, true) == NP2A_OK);
    run(180);
    /* Start > Run. Do not interact with a vendor's installer. */
    api->key_down(0x74);
    tap(0);
    api->key_up(0x74);
    run(240);
    tap(0x13);
    run(240);
    for (const char *name = "a:\\rspci.exe"; *name; ++name) {
        const char *pos = strchr(map, *name);
        CHECK(pos);
        tap((unsigned)(pos - map));
    }
    tap(0x1c);
    unsigned timeout = 4000;
#ifdef RS_V2_LAB
    unsigned prompts = 0;
    if (drawing || matching || rs3d) timeout = 16000;
#endif
    for (unsigned i = 0; i < timeout && !done; ++i) {
        run(1);
#ifdef RS_V2_LAB
        if (installing && prompts < count && !(i % 40) && test_driver_prompt()) {
            printf("Windows 2000: confirming %s test install %u\n", rs3d ? "RS3D.SYS" : "RSV2.SYS", ++prompts);
            tap(0x1c);
            run(90);
        }
#endif
    }
    if (!done || errors) {
        /* A local diagnostic can opt in to seeing a failed test screen.
         * No file is ever copied out of the test folder by default. */
        if (getenv("NP2A_PCI_DEBUG_FRAME")) {
            np2a_framebuffer f;
            CHECK(api->get_framebuffer(&f) == NP2A_OK && f.format == NP2A_PIXEL_FORMAT_BGRX8888);
            FILE *out = fopen("failure.ppm", "wbx");
            CHECK(out);
            fprintf(out, "P6\n%d %d\n255\n", f.width, f.height);
            for (int y = 0; y < f.height; ++y) {
                const uint8_t *pixel = f.pixels + y * f.bytes_per_row;
                for (int x = 0; x < f.width; ++x, pixel += 4) {
                    fputc(pixel[2], out); fputc(pixel[1], out); fputc(pixel[0], out);
                }
            }
            fclose(out);
        }
        CHECK(done == 1);
    }
    CHECK(!errors);
    int restarting = preparing;
#ifdef RS_V2_LAB
    if (installing_copy) {
        CHECK(rs3d && done == 1 && prompts == count && stage == 1 && !installing);
        CHECK(cpus == 2 && bridge == 3 && total >= count + 3);
        CHECK(boards == count && ids == count && slots == (1u << count) - 1);
        restarting = 1;
    }
#endif
    if (restarting) {
        CHECK(api->fdd_eject(0) == NP2A_OK);
        for (unsigned i = 0; i < 9000; ++i) {
            run(1);
            CHECK(!errors && api->rs_get_status(&s) == NP2A_OK);
            if (s.online_mask == 1) {
                np2a_framebuffer f;
                CHECK(api->get_framebuffer(&f) == NP2A_OK);
                if (f.width == 640 && f.height == 400) {
                    /* A warm reboot can preserve the AP start counter.
                     * Stop at the firmware screen before the next boot. */
                    printf("Windows restarted after %u frames, AP starts=%llu\n",
                           frames, (unsigned long long)s.starts);
                    return;
                }
            }
        }
        CHECK(0);
    }
    printf("Windows 2000 SetupAPI: %u PCI devices, %u 3dfx, slots=%x\n", total, boards, slots);
    CHECK(cpus == 2 && bridge == 3 && total >= count + 3);
    CHECK(boards == count && ids == count && slots == (1u << count) - 1);
#ifdef RS_V2_LAB
    if (rs3d) {
        np2a_rgb565 planes;
        np2a_framebuffer f;
        CHECK(reopening ? (reopened && !prompts && !stage) : (prompts == count && stage == 1));
        CHECK(done == 1 && demo_done == DEMOS && !demo_running);
        CHECK(!api->get_rgb565(&planes));
        CHECK(api->get_framebuffer(&f) == NP2A_OK && f.width == 800 && f.height == 600);
        unsigned batches = 0;
        for (unsigned i = 0; i < DEMOS; ++i) batches += demos[i].count;
        v2_verify_batches(batches, 0);
        for (unsigned i = 0, at = 0; i < DEMOS; ++i) {
            v2_median(demos[i].name, at, demos[i].count);
            at += demos[i].count;
        }
        puts("RS3D: Xe10 restored, depth and both row parities verified");
    }
    if (matching) CHECK(matched == slots && count);
    if (directx) {
        CHECK(dx_adapters && dx_done == dx_adapters && dx_fills && dx_pass);
        printf("DirectX 7: %u adapter(s), %u DirectDraw fills, %u software and %u hardware triangles verified\n",
               dx_done, dx_fills, dx_pass - dx_hardware, dx_hardware);
    }
    if (drawing) {
        CHECK(captured == 5 && synced == 4 + ORBIT_FRAMES && restored && stage == 1);
        CHECK(!glide || packet_header);
        v2_disarm();
    }
#endif
}

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 5) return 2;
    setbuf(stdout, NULL);
    preparing = argc == 5 && !strcmp(argv[2], "prepare");
#ifdef RS_V2_LAB
    if (argc == 5 && !strcmp(argv[2], "glide2")) glide = 2;
    if (argc == 5 && !strcmp(argv[2], "glide3")) glide = 3;
    drawing = argc == 5 && (!strcmp(argv[2], "draw") || glide);
    matching = argc == 5 && (!strcmp(argv[2], "match1") || !strcmp(argv[2], "match2"));
    installing_copy = argc == 5 && (!strcmp(argv[2], "ri1") || !strcmp(argv[2], "ri2"));
    reopening = argc == 5 && (!strcmp(argv[2], "rv1") || !strcmp(argv[2], "rv2"));
    if (installing_copy || reopening || (argc == 5 && (!strcmp(argv[2], "rs1") || !strcmp(argv[2], "rs2"))))
        rs3d = (unsigned)atoi(argv[2]+2);
    directx = argc == 5 && (rs3d || !strcmp(argv[2], "dx0") || !strcmp(argv[2], "dx1") || !strcmp(argv[2], "dx2"));
    const unsigned count = preparing ? 0 : drawing ? 2 : (unsigned)atoi(argv[2] + (matching ? 5 : directx ? 2 : 0));
#else
    if (argc != 5 || (!preparing && strcmp(argv[2], "0"))) return 2;
    const unsigned count = 0;
#endif
    api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.cpu_multiplier = 32;
    config.sample_rate = 44100;
    config.deterministic = true;
    CHECK(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
#ifdef RS_V2_LAB
    CHECK(count <= 2);
    CHECK(api->setting_set("rs_v2", count == 2 ? "2" : count == 1 ? "1" : "0") == NP2A_OK);
#endif
    CHECK(api->rs_processors(2) == NP2A_OK);
    size_t preset = 0;
    while (preset < api->cpu_preset_count() && strcmp(api->cpu_preset_name(preset), "RS-CPU (IA-32)")) preset++;
    CHECK(preset < api->cpu_preset_count() && api->cpu_preset_apply(preset) == NP2A_OK);
    if (argc == 5) CHECK(api->hdd_set(NP2A_HDD_IDE0, argv[4]) == NP2A_OK);
    api->reset();
    if (argc == 5) {
        probe_windows(argv[3], count);
    }
#ifdef RS_V2_LAB
    else {
        v2_lifecycle(argv[1]);
        run(1);
        v2_inventory();
        v2_probe();
        v2_check(argc == 4 ? argv[3] : NULL);
    }
#endif
    api->terminate();
    return 0;
}
