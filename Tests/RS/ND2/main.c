/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); return 1; } } while (0)
extern int nd2_board(void);
extern int rs_pixel_check(void);
extern int rs_wheel_check(void);
extern int rs_mov_check(void);
extern int rs_x87_loop_check(void);
extern int nd2_map_test(void);
extern int nd2_page_timing(void);
extern int nd2_mix_test(int stage);
extern int nd2_span_test(int heap);
extern int nd2_shape_test(int clear);
extern int nd2_draw_test(int phase);
extern int nd2_output_test(int enabled, int restored);
extern int nd2_vram_test(unsigned step);
extern int nd2_lfb_test(int resume, int paired, int raw);
extern int nd2_planes_test(unsigned count, int layout, int packed_ms, int resume);
extern int nd2_banks_test(int present, int resume);
extern int storage_test(int phase);
extern int rs_file_clock_check(void);
extern int joy_status(void);
extern int nt_active(void);
extern int nt_read_sample(void);
extern int nt_open_file(void);
extern void nt_cleanup(void);
extern int nt_cached(void);
extern void nt_begin_request(void);
extern int joy_report(unsigned x, unsigned y);
extern int clip_version(int enabled);
extern int clip_connect(uint32_t session);
extern int clip_copy(const uint8_t *text, unsigned n);

int main(int argc, char **argv)
{
    REQUIRE(argc >= 4);
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = !strstr(argv[2], "-gpu4");
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    api->run_frame();
    if (!strcmp(argv[2], "file-timing")) {
        REQUIRE(rs_file_clock_check());
    } else if (!strcmp(argv[2], "page-timing")) {
        REQUIRE(nd2_page_timing());
    } else if (!strcmp(argv[2], "wheel")) {
        REQUIRE(rs_wheel_check());
    } else if (!strcmp(argv[2], "pixels")) {
        REQUIRE(rs_pixel_check());
    } else if (!strcmp(argv[2], "movsd") || !strcmp(argv[2], "movsd-heap")) {
        REQUIRE(nd2_span_test(!strcmp(argv[2], "movsd-heap")));
    } else if (!strcmp(argv[2], "mov")) {
        REQUIRE(rs_mov_check());
    } else if (!strcmp(argv[2], "x87")) {
        REQUIRE(rs_x87_loop_check());
    } else if (!strcmp(argv[2], "nt")) {
        REQUIRE(argc == 6 && !nt_active());
        REQUIRE(api->setting_set("hdrvroot", argv[4]) == NP2A_OK);
        REQUIRE(api->setting_set("use_hdrv", "true") == NP2A_OK);
        REQUIRE(api->setting_set("hdrv_acc", "1") == NP2A_OK);
        REQUIRE(api->setting_set("usehdrvn", "true") == NP2A_OK);
        api->reset();
        REQUIRE(!nt_active() && !nt_read_sample());
        REQUIRE(api->rs_share_folder(argv[5]) && !nt_active());
        REQUIRE(api->rs_share_folder(argv[4]) && nt_active() && nt_read_sample());
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        nt_begin_request();
        REQUIRE(api->state_save(argv[3]) == NP2A_ERROR_SHARED_FOLDER_BUSY);
        api->reset();
        REQUIRE(nt_active() && nt_open_file());
        REQUIRE(api->rs_share_folder(argv[4]));
        REQUIRE(api->state_save(argv[3]) == NP2A_ERROR_SHARED_FOLDER_BUSY);
        nt_cleanup();
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        api->reset();
        REQUIRE(nt_active() && !nt_cached());
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nt_active() && nt_cached());
        REQUIRE(nt_read_sample());
        REQUIRE(api->rs_share_folder(NULL) && !nt_active() && !nt_read_sample());
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && !nt_active());
        REQUIRE(nt_cached() && !nt_read_sample());
        REQUIRE(api->rs_share_folder(argv[4]) && nt_active());
        REQUIRE(api->setting_set("hdrv_acc", "3") == NP2A_OK);
        REQUIRE(!nt_active() && !nt_read_sample());
        REQUIRE(api->setting_set("hdrv_acc", "1") == NP2A_OK);
        REQUIRE(nt_active() && !api->rs_share_folder("") && !nt_active());
        REQUIRE(api->setting_set("usehdrvn", "false") == NP2A_OK);
        api->reset();
        REQUIRE(api->rs_share_folder(argv[4]) && !nt_active());
    } else if (!strcmp(argv[2], "ntbad")) {
        REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED);
        REQUIRE(api->setting_set("usehdrvn", "true") == NP2A_OK);
        api->reset();
        for (int i = 4; i < argc; ++i) {
            REQUIRE(api->state_load(argv[i]) == NP2A_ERROR_FAILED);
            REQUIRE(!nt_cached() && !nt_active());
        }
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nt_cached() && !nt_active());
    } else if (!strcmp(argv[2], "joy")) {
        int detached = joy_status();
        REQUIRE(api->setting_set("rs_joy", "true") == NP2A_OK);
        REQUIRE(joy_status() == detached);
        api->reset();
        REQUIRE(joy_status() == 0xa0 && joy_report(32768, 32768));
        api->joystick_sample(true, NP2A_JOY_BUTTON2, 0x1234, 0xabcd, 0xf5);
        REQUIRE(joy_status() == 0xb5);
        api->joystick_set(false, 0xff);
        REQUIRE(joy_report(0x1234, 0xabcd));
        REQUIRE(joy_status() == 0xa0 && joy_report(32768, 32768));
        api->joystick_set(true, NP2A_JOY_LEFT | NP2A_JOY_DOWN | NP2A_JOY_RAPID2);
        REQUIRE(joy_status() == 0xb8 && joy_report(0, 65535));
        api->joystick_sample(true, 0, 65535, 0, 10);
        REQUIRE(joy_status() == 0xba && joy_status() == 0xba && joy_report(65535, 0));
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        api->joystick_set(false, 0);
        REQUIRE(api->state_load(argv[3]) == NP2A_OK);
        REQUIRE(joy_status() == 0xa0 && joy_report(32768, 32768));
        REQUIRE(api->setting_set("rs_joy", "false") == NP2A_OK);
        api->reset();
        REQUIRE(joy_status() == detached);
    } else if (!strcmp(argv[2], "clip")) {
        static const uint8_t text[] = {0xe5, 0x65, 0x2c, 0x67, 0x9e, 0x8a, 13, 0, 10, 0};
        uint8_t out[sizeof(text)];
        np2a_rs_status s;
        REQUIRE(api->rs_get_status(&s) == NP2A_OK && !s.text_session);
        REQUIRE(clip_version(0));
        REQUIRE(api->setting_set("rs_clip", "true") == NP2A_OK);
        REQUIRE(clip_version(0));
        api->reset();
        REQUIRE(clip_version(1));
        REQUIRE(api->rs_get_status(&s) == NP2A_OK && s.text_session && !s.text_limit);
        REQUIRE(clip_connect(s.text_session));
        REQUIRE(api->rs_get_status(&s) == NP2A_OK && s.text_limit == 1024);
        uint32_t original = s.text_session;
        REQUIRE(api->rs_text_send(original, text, sizeof(text)));
        REQUIRE(clip_copy(text, sizeof(text)));
        REQUIRE(api->rs_get_status(&s) == NP2A_OK && s.text_received && s.text_bytes == sizeof(text));
        REQUIRE(api->rs_text_receive(original, s.text_received, out, sizeof(out)));
        REQUIRE(!memcmp(out, text, sizeof(text)));
        REQUIRE(!api->rs_text_receive(original, s.text_received, out, sizeof(out)));
        REQUIRE(api->rs_text_send(original, text, sizeof(text)));
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        REQUIRE(api->state_load(argv[3]) == NP2A_OK);
        REQUIRE(api->rs_get_status(&s) == NP2A_OK && s.text_session != original && s.text_session);
        REQUIRE(!s.text_limit && !s.text_pending && !s.text_received && !s.text_bytes);
        REQUIRE(!api->rs_text_send(original, text, sizeof(text)));
        REQUIRE(clip_version(1) && clip_connect(s.text_session));
        REQUIRE(api->setting_set("rs_clip", "false") == NP2A_OK);
        api->reset();
        REQUIRE(clip_version(0));
    } else if (!strncmp(argv[2], "storage", 7)) {
        REQUIRE(argc >= 5);
        REQUIRE(storage_test(-1));
        REQUIRE(api->setting_set("USENP2ST", "true") == NP2A_OK);
        api->reset();
        REQUIRE(storage_test(-1));
        REQUIRE(api->hdd_set(NP2A_HDD_SCSI0, argv[4]) == NP2A_OK);
        api->reset();
        if (!strcmp(argv[2], "storage")) {
            REQUIRE(storage_test(0));
            REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        } else {
            for (int i = 5; i < argc; ++i)
                REQUIRE(api->state_load(argv[i]) == NP2A_ERROR_FAILED);
            REQUIRE(api->setting_set("USENP2ST", "false") == NP2A_OK);
            REQUIRE(api->state_load(argv[3]) == NP2A_OK);
            REQUIRE(storage_test(1));
            api->reset();
            REQUIRE(storage_test(-1));
            REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED);
        }
    } else if (!strncmp(argv[2], "vram-", 5)) {
        REQUIRE(nd2_board() && nd2_draw_test(0));
        if (!strcmp(argv[2], "vram-save")) {
            REQUIRE(nd2_vram_test(1) && nd2_shape_test(0));
            REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        } else if (!strcmp(argv[2], "vram-small")) {
            REQUIRE(nd2_vram_test(0));
            REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED);
        } else {
            REQUIRE(argc >= 5 && nd2_vram_test(2));
            for (int i = 4; i < argc; ++i) {
                REQUIRE(api->state_load(argv[i]) == NP2A_ERROR_FAILED);
                REQUIRE(nd2_vram_test(3));
            }
            REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_vram_test(4));
            REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_vram_test(4));
            np2a_framebuffer fb;
            REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && !memcmp(fb.pixels, "\xef\xcd\xab\x12", 4));
        }
    } else if (!strcmp(argv[2], "output-save")) {
        REQUIRE(nd2_board() && nd2_draw_test(0) && nd2_output_test(1, 0));
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        api->reset();
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_output_test(1, 1));
    } else if (!strcmp(argv[2], "output-off")) {
        REQUIRE(nd2_board() && nd2_draw_test(0) && nd2_output_test(0, 0));
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_output_test(0, 1));
    } else if (!strcmp(argv[2], "submit-other")) {
        REQUIRE(nd2_board() && nd2_mix_test(1));
        REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED && nd2_mix_test(1));
    } else if (!strcmp(argv[2], "submit-save") || !strcmp(argv[2], "mix-save")) {
        if (!strcmp(argv[2], "submit-save")) {
            REQUIRE(nd2_board() && nd2_mix_test(1));
            REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED && nd2_mix_test(1));
        }
        REQUIRE(nd2_board() && nd2_draw_test(0) && nd2_mix_test(0));
        REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        api->reset();
        REQUIRE(nd2_mix_test(1));
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_mix_test(2));
    } else if (!strcmp(argv[2], "mix-restore")) {
        REQUIRE(argc >= 6 && nd2_board() && nd2_mix_test(1));
        for (int i = 5; i < argc; ++i) {
            REQUIRE(api->state_load(argv[i]) == NP2A_ERROR_FAILED);
            REQUIRE(nd2_mix_test(1));
        }
        REQUIRE(api->state_load(argv[3]) == NP2A_OK && nd2_mix_test(2));
        REQUIRE(api->state_load(argv[3]) == NP2A_OK);
        REQUIRE(api->state_load(argv[4]) == NP2A_OK && nd2_mix_test(1));
    } else if (!strcmp(argv[2], "other")) {
        REQUIRE(!nd2_board());
        REQUIRE(api->state_load(argv[3]) == NP2A_ERROR_FAILED);
    } else {
        REQUIRE(nd2_board());
        REQUIRE(nd2_map_test());
        REQUIRE(nd2_draw_test(0));
        int pointer = strstr(argv[2], "-pointer") != NULL;
        if (pointer) REQUIRE(nd2_shape_test(0));
        np2a_framebuffer fb;
        REQUIRE(api->get_framebuffer(&fb) == NP2A_OK);
        REQUIRE(fb.width == 1024 && fb.height == 768 && fb.bytes_per_row == 4096);
        REQUIRE(fb.dirty && fb.size_changed);
        if (pointer) REQUIRE(!memcmp(fb.pixels, "\xef\xcd\xab\x12", 4));
        REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && !fb.dirty && !fb.size_changed);
        int paged = strstr(argv[2], "-565") || strstr(argv[2], "-xrgb");
        int ramp = strstr(argv[2], "-ramp") != NULL;
        int smooth = strstr(argv[2], "-smooth") != NULL;
        int argb1555 = strstr(argv[2], "-1555") != NULL;
        int history = strstr(argv[2], "-history") != NULL;
        int stats = strstr(argv[2], "-stats") != NULL;
        int stipple = strstr(argv[2], "-stipple") != NULL;
        int linear = strstr(argv[2], "-lfb") != NULL;
        int paired = strstr(argv[2], "-read") != NULL;
        int raw = strstr(argv[2], "-rawz") ? 2 : strstr(argv[2], "-raw") != NULL;
        int packed_ms = strstr(argv[2], "-packedms") != NULL;
        int layout = strstr(argv[2], "-large") ? 2 : strstr(argv[2], "-tall") != NULL;
        int banks = strstr(argv[2], "-eight") ? 8 :
                    strstr(argv[2], "-quad") ? 4 :
                    strstr(argv[2], "-primary32") ? 3 :
                    strstr(argv[2], "-primary") ? 2 : strstr(argv[2], "-banks") != NULL;
        unsigned planes = strstr(argv[2], "-gpu9") ? 9 : strstr(argv[2], "-gpu8") ? 8 :
                          strstr(argv[2], "-gpu4") ? 4 :
                          strstr(argv[2], "-gpu2") ? 2 :
                          strstr(argv[2], "-gpu1") ? 1 : 0;
        const char *color = ramp ? "\x33\x55\x42" : "\x00\xff\x00";
        if (smooth) color = ramp ? "\x37\x55\x42" : "\x04\xff\x00";
        const char *primary = color;
        int video = strstr(argv[2], "-video") != NULL;
        if (video) color = ramp ? "\x33\x00\xbd" : "\x00\x00\xff";
        int overlay = strstr(argv[2], "-overlay") != NULL;
        const char *visible = overlay ? "\xef\xcd\xab" : color;
        if (paged && !strncmp(argv[2], "save-", 5)) {
            REQUIRE(nd2_draw_test(strstr(argv[2], "-565") ? 3 : 4));
            if (ramp) REQUIRE(nd2_draw_test(5));
            if (smooth) REQUIRE(nd2_draw_test(6));
            if (argb1555) REQUIRE(nd2_draw_test(13));
            if (history) REQUIRE(nd2_draw_test(7));
            if (stats) REQUIRE(nd2_draw_test(9));
            if (stipple) REQUIRE(nd2_draw_test(11));
            if (linear) REQUIRE(nd2_lfb_test(0, paired, raw));
            if (planes) REQUIRE(nd2_planes_test(planes, layout, packed_ms, 0));
            if (banks) REQUIRE(nd2_banks_test(banks, 0));
            if (video) REQUIRE(nd2_draw_test(15));
            if (overlay) REQUIRE(nd2_shape_test(2));
            REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.width == 640 && fb.height == 480);
            REQUIRE(!memcmp(fb.pixels, visible, 3));
            REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        } else if (!strcmp(argv[2], "save") || !strcmp(argv[2], "save-pointer")) {
            REQUIRE(api->state_save(argv[3]) == NP2A_OK);
        } else {
            for (int i = 4; i < argc; ++i) {
                REQUIRE(api->state_load(argv[i]) == NP2A_ERROR_FAILED);
                REQUIRE(nd2_draw_test(2));
                REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && !fb.dirty && !fb.size_changed);
            }
            if (pointer) {
                REQUIRE(nd2_shape_test(1));
                REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && !memcmp(fb.pixels, "\x78\x56\x34\x12", 4));
            }
            REQUIRE(nd2_draw_test(1));
            REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.width != 1024 && fb.size_changed);
            // A pending preference must not replace the active display on load.
            REQUIRE(api->setting_set("rs_nd2", "false") == NP2A_OK);
            if (planes) {
                REQUIRE(nd2_planes_test(9, 0, 0, 0));
                if (banks < 4 || planes == (unsigned)banks) REQUIRE(nd2_banks_test(0, 0));
                REQUIRE(nd2_planes_test(1, !layout, 0, 0));
            }
            REQUIRE(api->state_load(argv[3]) == NP2A_OK);
            if (paged) {
                REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.width == 640 && fb.height == 480);
                REQUIRE(fb.dirty && fb.size_changed && !memcmp(fb.pixels, visible, 3));
                if (overlay) {
                    REQUIRE(nd2_shape_test(3));
                    REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.dirty);
                    REQUIRE(!memcmp(fb.pixels, color, 3));
                }
                if (video) {
                    REQUIRE(nd2_draw_test(16));
                    REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.dirty);
                    REQUIRE(!memcmp(fb.pixels, primary, 3));
                }
                if (argb1555) REQUIRE(nd2_draw_test(14));
                if (history) REQUIRE(nd2_draw_test(8));
                if (stipple) REQUIRE(nd2_draw_test(12));
                if (stats) REQUIRE(nd2_draw_test(10));
                if (linear) REQUIRE(nd2_lfb_test(1, paired, raw));
                if (planes) REQUIRE(nd2_planes_test(planes, layout, packed_ms, 1));
                if (planes) REQUIRE(nd2_banks_test(banks, 1));
            } else {
                REQUIRE(nd2_draw_test(2));
                REQUIRE(api->get_framebuffer(&fb) == NP2A_OK && fb.width == 1024 && fb.dirty && fb.size_changed);
                if (pointer) REQUIRE(!memcmp(fb.pixels, "\xef\xcd\xab\x12", 4));
            }
            api->reset();
            REQUIRE(!nd2_board());
        }
    }
    api->terminate();
    api = np2a_core_i286();
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    char value[16];
    REQUIRE(api->setting_get("rs_nd2", value, sizeof(value)) != NP2A_OK);
    REQUIRE(api->setting_get("USENP2ST", value, sizeof(value)) != NP2A_OK);
    REQUIRE(api->setting_get("rs_clip", value, sizeof(value)) != NP2A_OK);
    REQUIRE(api->setting_get("rs_joy", value, sizeof(value)) != NP2A_OK);
    REQUIRE(api->setting_get("usehdrvn", value, sizeof(value)) != NP2A_OK);
    REQUIRE(!api->rs_share_folder(NULL));
    api->terminate();
    return 0;
}
