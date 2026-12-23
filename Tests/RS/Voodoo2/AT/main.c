// Input and PCI-output check for a local, licensed DOS Glide installation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const np2a_core_api *api;
static unsigned frame, keys;
extern int at_display(np2a_framebuffer *fb);
extern uint64_t at_progress(unsigned frame, unsigned *keys);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "frame %u: %s\n", frame, #x); exit(1); } } while (0)

static void run(unsigned n)
{
    static int16_t data[8192];
    while (n--) {
        api->run_frame();
        ++frame;
        for (size_t count; (count = api->audio_available());) {
            if (count > 4096) count = 4096;
            CHECK(api->audio_pull(data, count) == count);
        }
    }
}

static uint64_t capture(const char *name)
{
    uint64_t triangles = at_progress(frame, &keys);
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK && f.width && f.height);
    int vga = at_display(&f);
    int copy = !strcmp(name, "copy.ppm");
    if (!copy) {
        int menu = !strcmp(name, "intro.ppm");
        CHECK(vga == menu);
        CHECK(f.width == 640 && f.height == (menu ? 400 : 480));
        printf("Display %u %s %dx%d\n", frame, vga ? "VBE" : "Voodoo2", f.width, f.height);
    }
    int colored = 0;
    FILE *file = fopen(name, "wb");
    CHECK(file);
    fprintf(file, "P6\n%d %d\n255\n", f.width, f.height);
    for (int y = 0; y < f.height; ++y) for (int x = 0; x < f.width; ++x) {
        const unsigned char *p = f.pixels + y * f.bytes_per_row + 4 * x;
        colored |= p[0] != p[1] || p[1] != p[2];
        fputc(p[2], file);
        fputc(p[1], file);
        fputc(p[0], file);
    }
    CHECK(!ferror(file) && !fclose(file));
    CHECK(copy || colored);
    return triangles;
}

int main(int argc, char **argv)
{
    if (argc != 6) return 2;
    setbuf(stdout, NULL);
    api = np2a_core_ia32();
    np2a_config c;
    api->config_init(&c);
    c.base_dir = argv[1];
    c.cpu_multiplier = 32;
    c.sample_rate = 44100;
    c.deterministic = true;
    CHECK(api->initialize(&c) == NP2A_OK);
    api->set_save_on_terminate(false);
    CHECK(api->rs_processors(1) == NP2A_OK);
    size_t preset = 0;
    while (preset < api->cpu_preset_count() && strcmp(api->cpu_preset_name(preset), "RS (IA-32)")) ++preset;
    CHECK(preset < api->cpu_preset_count() && api->cpu_preset_apply(preset) == NP2A_OK);
    CHECK(api->hdd_set(NP2A_HDD_IDE0, argv[3]) == NP2A_OK);
    CHECK(api->fdd_insert(0, argv[2], true) == NP2A_OK);
    CHECK(api->setting_set("rs_v2", argv[5]) == NP2A_OK);
    CHECK(api->cd_insert(argv[4]) == NP2A_OK);
    api->reset();
    if (getenv("RS_COPY")) {
        run(4200);
        capture("copy.ppm");
        api->terminate();
        return 0;
    }
    run(1200);
    if (!strcmp(argv[5], "1")) capture("spin.ppm");
    run(1200);
    capture("title.ppm");
    run(1720);
    uint64_t intro = capture("intro.ppm");
    unsigned initial_keys = keys;
    api->key_down(0x1c);
    run(16);
    api->key_up(0x1c);
    run(850);
    uint64_t start = capture("start.ppm");
    api->key_down(0x14);
    run(370 + 375 + 405 + 420);
    uint64_t moving = capture("drive.ppm");
    api->key_down(0x29);
    run(155);
    api->key_up(0x29);
    run(160);
    capture("left.ppm");
    api->key_down(0x2a);
    run(330);
    api->key_up(0x2a);
    run(340);
    api->key_up(0x14);
    run(30);
    uint64_t end = capture("right.ppm");
    api->terminate();
    CHECK(intro && intro < start && start < moving && moving < end);
    CHECK(keys >= initial_keys + 8);
    return 0;
}
