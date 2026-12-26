/* Boot a private copy of the test disk and exercise a real edit control.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const np2a_core_api *api;
static unsigned frames, status[17], seen[17];
static int npdisp, pointer, scrolling;
static int total_detents;
static void require(int ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "frame %u, line %d: %s\n", frames, line, what);
        exit(1);
    }
}
#define CHECK(x) require(!!(x), #x, __LINE__)

/* Reports originate in the temporary CPL3 test programs only. */
void wheel_trial_report(unsigned id, unsigned value)
{
    static const char *names[] = {
        "trial", "selector", "restart error", "SM_MOUSEWHEELPRESENT",
        "WM_MOUSEWHEEL", "top", "caret", "move", "key", "left", "screen", "right",
        "display step", "display error line", "display error code", "display success", "edit origin"
    };
    CHECK(id < sizeof(names) / sizeof(*names));
    if (scrolling && id == 4) {
        CHECK((int)value != 0 && (int)value >= -31*120 && (int)value <= 31*120);
        CHECK((int)value % 120 == 0);
        total_detents += (int)value / 120;
    }
    if (!scrolling && id && (id != 7 || !seen[id] || value != status[id]))
        printf("%6u %-22s %d\n", frames, names[id], (int)value);
    status[id] = value;
    seen[id]++;
    if (id == 14) CHECK(!seen[13]);
}

static void run(unsigned count)
{
    static int16_t samples[8192];
    while (count--) {
        api->run_frame();
        frames++;
        for (size_t n; (n = api->audio_available());) {
            if (n > 4096) n = 4096;
            CHECK(api->audio_pull(samples, n) == n);
        }
        if (!pointer && !(frames % 5000)) {
            np2a_rs_status s = {0};
            np2a_framebuffer fb;
            CHECK(api->rs_get_status(&s) == NP2A_OK && api->get_framebuffer(&fb) == NP2A_OK);
            printf("%6u online=%x display=%dx%d\n", frames, s.online_mask, fb.width, fb.height);
        }
    }
}

#include "pointer.h"
#include "scroll.h"
#include "dialog.h"

static void key(unsigned code)
{
    api->key_down(code);
    run(3);
    api->key_up(code);
    run(5);
}

static void launch(const char *tool, unsigned marker)
{
    static const char map[] = "@1234567890-^\\@@qwertyuiop@[@asdfghjkl;:]zxcvbnm,./@ ";
    unsigned count = seen[marker];
    printf("%6u launching %s\n", frames, tool);
    api->key_down(0x74);
    key(0);
    api->key_up(0x74);
    run(240);
    key(0x13);
    run(240);
    for (; *tool; ++tool) {
        const char *p = strchr(map, *tool);
        CHECK(p);
        key((unsigned)(p - map));
    }
    key(0x1c);
    for (unsigned f = 0; f < 4000 && seen[marker] == count; ++f) run(1);
    CHECK(seen[marker] == count + 1);
}

static void desktop(const char *disk, unsigned wait)
{
    run(wait);
    np2a_framebuffer fb;
    np2a_rs_status s = {0};
    CHECK(api->rs_get_status(&s) == NP2A_OK);
    CHECK(s.processors == 2 && s.apic_present && s.online_mask == 3);
    CHECK(api->get_framebuffer(&fb) == NP2A_OK);
    CHECK(fb.width == (npdisp ? 1024 : 800) && fb.height == (npdisp ? 768 : 600));
#ifdef RS2D_LAB
    if (npdisp) CHECK(rs_test_shape() == 0); /* Test DLL leaves pointers to GDI. */
#else
    if (npdisp) CHECK(rs_test_shape() != 0);
#endif
    CHECK(api->fdd_insert(0, disk, true) == NP2A_OK);
    run(180);
}

static void enter(void)
{
    launch("a:\\rswcheck.exe", 3);
    run(240);
    api->mouse_position(true, npdisp ? 19200 : 24576, npdisp ? 17067 : 21845);
    run(120);
    CHECK(api->mouse_position_used());
}

static void change(int restore)
{
    launch(restore ? "a:\\rswoff.exe" : "a:\\rswon.exe", 1);
    CHECK(status[1] == 10u + restore);
    run(240);
    CHECK(!seen[2]);
    CHECK(api->fdd_eject(0) == NP2A_OK);
}

static void wait_for_restart(void)
{
    /* Windows closed the volumes before the requested restart. Stop at
       the PC-98 firmware display, before booting the test copy again. */
    for (unsigned f = 0; f < 9000; ++f) {
        np2a_rs_status s = {0};
        run(1);
        CHECK(!seen[2] && api->rs_get_status(&s) == NP2A_OK);
        if (s.online_mask == 1) {
            np2a_framebuffer fb;
            CHECK(api->get_framebuffer(&fb) == NP2A_OK);
            if (fb.width == 640 && fb.height == 400) {
                printf("Windows restarted after %u frames\n", frames);
                return;
            }
        }
    }
    CHECK(0);
}

/* The display preparer shares the same isolated PC-98 test harness.
   The second boot may still have a second monitor and an unknown size. */
static void setup_display(const char *floppy, unsigned step)
{
    if (step != 2) desktop(floppy, 18000);
    else {
        run(21000);
        np2a_rs_status s = {0};
        CHECK(api->rs_get_status(&s) == NP2A_OK && s.online_mask == 3);
        CHECK(api->fdd_insert(0, floppy, true) == NP2A_OK);
        run(180);
    }
    const char *program[] = {"", "a:\\ndset.exe i", "a:\\ndset.exe m", "a:\\ndset.exe v"};
    launch(program[step], 12);
    CHECK(status[12] == step);
#if defined(RS_XPDM_LAB)
    const unsigned device = 0x178c3bee;
    const char *message = "Windows 2000: confirming NP2A-RS NPDISP + Direct3D 7 on the copy";
#elif defined(RS2D_LAB)
    const unsigned device = 0x64047559;
    const char *message = "Windows 2000: confirming NP2A-RS 2D Display Lab on the copy";
#else
    const unsigned device = 0xe1288661;
    const char *message = "Windows 2000: confirming Neko Project 21/W Display Adapter on the copy";
#endif
    int confirmed = 0;
    for (unsigned f = 0; f < 9000 && !seen[15]; ++f) {
        run(1);
        if (step == 1 && !confirmed && !(f % 40) && driver_prompt(device)) {
            puts(message);
            confirmed = 1;
            key(0x1c);
        }
    }
    CHECK(seen[15] == 1 && status[15] == step);
    run(120);
    CHECK(api->fdd_eject(0) == NP2A_OK);
    if (step < 3) wait_for_restart();
}

int main(int argc, char **argv)
{
    int legacy = argc == 5 && !strcmp(argv[4], "--legacy");
    int prepare = argc == 5 && !strcmp(argv[4], "--prepare");
    int installed = argc == 5 && !strcmp(argv[4], "--installed");
    scrolling = argc == 5 && !strcmp(argv[4], "--scroll");
    pointer = argc == 5 && !strcmp(argv[4], "--pointer");
    unsigned display = argc != 5 ? 0 : !strcmp(argv[4], "--install-display") ? 1 :
                       !strcmp(argv[4], "--select-display") ? 2 : !strcmp(argv[4], "--verify-display") ? 3 : 0;
    if (argc != 4 && !legacy && !prepare && !installed && !pointer && !display && !scrolling) return 2;
    npdisp = getenv("NP2A_TEST_ND2") != NULL;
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
    CHECK(api->rs_processors(2) == NP2A_OK);
    size_t preset = 0;
    while (preset < api->cpu_preset_count() && strcmp(api->cpu_preset_name(preset), "RS-CPU (IA-32)")) preset++;
    CHECK(preset < api->cpu_preset_count() && api->cpu_preset_apply(preset) == NP2A_OK);
    CHECK(api->hdd_set(NP2A_HDD_IDE0, argv[3]) == NP2A_OK);
    api->reset();
    if (display) {
        CHECK(npdisp == (display != 1));
        setup_display(argv[2], display);
        api->terminate();
        return 0;
    }
    if (pointer) {
        check_pointer(atoi(argv[2]));
        api->terminate();
        return 0;
    }
    desktop(argv[2], npdisp ? 18000 : 17000);
    if (!installed && !scrolling) {
        change(0);
        if (prepare) {
            wait_for_restart();
            api->terminate();
            return 0;
        }
        desktop(argv[2], 24000);
    }
    enter();
    CHECK(!!status[3] == !legacy && !seen[4] && seen[5] == 1 && !status[5] && !status[6]);
    if (scrolling) {
        check_scroll();
        api->terminate();
        return 0;
    }
    unsigned first = 0;
    for (int i = 0; i < 4; i++) {
        static const int steps[] = {-1, -2, 2, 1};
        unsigned before = seen[7];
        api->mouse_wheel(steps[i]);
        run(120);
        if (legacy) {
            CHECK(seen[7] == before && !seen[4] && !seen[8] && seen[5] == 1 && !status[5] && !status[6]);
            continue;
        }
        CHECK(seen[4] == (unsigned)i + 1 && (int)status[4] == 120 * steps[i]);
        CHECK(abs((int)(status[10] & 65535) - 300) <= 1 && abs((int)(status[10] >> 16) - 200) <= 1);
        CHECK(!status[6] && !seen[8]);
        CHECK(seen[5] == (unsigned)i + 2 && seen[6] == seen[5]);
        if (i == 0) first = status[5];
        CHECK(first > 0 && status[5] == (i == 3 ? 0 : i == 1 ? first * 3 : first));
    }
    for (int right = 0; right <= 1; ++right) {
        unsigned button = right ? 11 : 9;
        api->mouse_buttons(!right, right);
        run(30);
        CHECK(seen[button] == 1 && status[button] == 1);
        api->mouse_buttons(false, false);
        run(60);
        CHECK(seen[button] == 2 && !status[button]);
    }
    CHECK(seen[9] == 2 && seen[11] == 2);
    api->mouse_position(false, 0, 0);
    api->mouse_move(8, -6);
    api->mouse_wheel(-3);
    run(120);
    CHECK(seen[4] == (legacy ? 0 : 4) && !api->mouse_position_used());
    change(1);
    desktop(argv[2], 24000);
    enter();
    CHECK(seen[3] == 2 && !status[3]);
    unsigned moves = seen[7];
    api->mouse_wheel(-1);
    run(120);
    CHECK(seen[4] == (legacy ? 0 : 4) && seen[7] == moves);
    api->terminate();
    puts(legacy ? "Mouse: legacy absolute input, no wheel, buttons, capture and NPMOUSE rollback OK"
                : "Mouse: native wheel, stationary pointer, edit control, buttons, capture and NPMOUSE rollback OK");
    return 0;
}
