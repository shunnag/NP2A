/* Full emulator lifecycle, separate from the standalone raster tests.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
extern void v2_pattern(unsigned count, unsigned action);
extern void v2_gdc_swaps(unsigned, int, int, int, const char *);
extern void v2_textured_frames(unsigned);
extern void v2_depth_frames(unsigned);
extern void v2_publish(unsigned, int);
extern void v2_check_queued(int);
extern void v2_saved_palette(unsigned, int);
extern void v2_saved_bases(unsigned, int);
extern void v2_verify_batches(unsigned, unsigned);

static void v2_check_image(unsigned cards, int after)
{
    np2a_rgb565 f;
    np2a_framebuffer s;
    CHECK(api->get_rgb565(&f) && f.primary && !!f.odd == (cards == 2) &&
          f.width == 640 && f.height == 480 && f.pitch == 640 && f.dirty && f.size_changed);
    CHECK(f.primary[0] == (after ? 0xf800 : 0) &&
          (f.odd ? f.odd : f.primary + f.pitch)[0] == (after ? 0x07e0 : 0));
    CHECK(api->get_framebuffer(&s) == NP2A_OK && s.width == f.width &&
          s.height == f.height && s.format == NP2A_PIXEL_FORMAT_BGRX8888 && s.dirty);
    const unsigned char *p = (const unsigned char *)s.pixels;
    CHECK(p[2] == (after ? 255 : 0) && p[s.bytes_per_row + 1] == (after ? 255 : 0));
    CHECK(api->get_rgb565(&f) && !f.dirty && !f.size_changed);
    CHECK(api->get_framebuffer(&s) == NP2A_OK && !s.dirty);
}

static void v2_lifecycle(const char *base)
{
    char state[1024];
    np2a_rgb565 f;
    CHECK(snprintf(state, sizeof state, "%s/video.state", base) < (int)sizeof state);
    CHECK(api->setting_set("USE98PCI", "false") == NP2A_OK);
    api->reset();
    v2_pattern(0, 0);
    CHECK(api->setting_set("USE98PCI", "true") == NP2A_OK);
    for (unsigned n = 1; n <= 2; ++n) {
        CHECK(api->setting_set("rs_v2", n == 1 ? "1" : "2") == NP2A_OK);
        api->reset();
        CHECK(!api->get_rgb565(&f) && !f.primary && !f.odd);
        if (getenv("NP2A_RS_VERIFY_V2_METAL")) {
            // Reading the current front may overlap GPU work. Saving must
            // commit the hidden pages but leave the swap pending for retrace.
            v2_publish(n, 1);
            CHECK(api->get_rgb565(&f) && f.width == 797 && f.height == 601 &&
                  f.primary[796] == 0x8181 && (n == 1 || f.odd[796] == 0x8181));
            CHECK(api->state_save(state) == NP2A_OK);
            v2_check_queued(0);
            api->reset();
            CHECK(api->state_load(state) == NP2A_OK);
            v2_check_queued(1);
            CHECK(api->get_rgb565(&f) && f.primary[796] != 0x8181 &&
                  (n == 1 || f.odd[796] == f.primary[796]));
            api->reset();
            v2_publish(n, 1);
            api->reset();  // destruction also waits for work in flight
            v2_depth_frames(n);
            api->reset();
            v2_textured_frames(n);
            api->reset();
            v2_publish(n, 0);
            api->reset();
        }
        for (int end = 0; end < 2; ++end) {
            CHECK(api->setting_set("VSIRQEND", end ? "true" : "false") == NP2A_OK);
            for (int newer = 0; newer < 2; ++newer)
                for (int zero = 0; zero < 2; ++zero) {
                    v2_gdc_swaps(n, newer, zero, end, state);
                    api->reset();
                }
        }
        CHECK(api->setting_set("VSIRQEND", "false") == NP2A_OK);
        // A pending direct PCI swap, masked stores and a second swap
        // must retire on the same two retraces across a save/restore.
        v2_pattern(n, 1);
        v2_pattern(n, 4);
        CHECK(api->state_save(state) == NP2A_OK);
        v2_pattern(n, 5);
        api->reset();
        CHECK(api->state_load(state) == NP2A_OK);
        v2_pattern(n, 5);
        api->reset();
        v2_pattern(n, 1);
        v2_check_image(n, 0);
        v2_saved_palette(n, 1);
        CHECK(api->state_save(state) == NP2A_OK);
        v2_pattern(n, 2);
        api->reset();
        CHECK(!api->get_rgb565(&f));
        CHECK(api->state_load(state) == NP2A_OK);
        v2_saved_palette(n, 0);
        v2_saved_bases(n, 1);
        CHECK(api->state_save(state) == NP2A_OK);
        api->reset();
        CHECK(api->state_load(state) == NP2A_OK);
        v2_saved_bases(n, 0);
        v2_saved_palette(n, 0);
        v2_pattern(n, 2);
        v2_check_image(n, 1);
        v2_pattern(n, 3);
        CHECK(!api->get_rgb565(&f));

        // Reject an incompatible board count, then corrupt just the CRC
        // of our private record. Neither failure should change live video.
        CHECK(api->setting_set("rs_v2", n == 1 ? "2" : "1") == NP2A_OK);
        api->reset();
        CHECK(api->state_load(state) != NP2A_OK && !api->get_rgb565(&f));
        CHECK(api->setting_set("rs_v2", n == 1 ? "1" : "2") == NP2A_OK);
        api->reset();
        FILE *fp = fopen(state, "r+b");
        CHECK(fp && !fseek(fp, 0, SEEK_END));
        long size = ftell(fp);
        unsigned char *data = size > 16 ? malloc((size_t)size) : NULL;
        CHECK(data && !fseek(fp, 0, SEEK_SET) && fread(data, (size_t)size, 1, fp) == 1);
        long i = size - 16;
        while (i > 0 && memcmp(data + i, "RS-V2PCI\0", 10)) --i;
        unsigned len = 0;
        memcpy(&len, data + i + 12, 4);
        CHECK(i > 0 && len > 4 && len <= size - i - 16);
        long last = i + 16 + len - 1;
        CHECK(!fseek(fp, last, SEEK_SET) && fputc(data[last] ^ 1, fp) >= 0 && !fclose(fp));
        free(data);
        CHECK(api->state_load(state) != NP2A_OK && !api->get_rgb565(&f));
        CHECK(!remove(state));
    }
    CHECK(api->setting_set("rs_v2", "0") == NP2A_OK);
    api->reset();
    v2_pattern(0, 0);
    CHECK(api->setting_set("rs_v2", "2") == NP2A_OK);
    api->reset();
    v2_verify_batches(6 + 2*(192 + 11), 2);
    puts("Voodoo2: 7220 and 72020, zero and nonzero front porch, IRQ 2 off/start/end, pulse load, 1/2 boards OK");
    puts("Voodoo2: PCI off, 0/1/2, byte lanes, queued swap, planes, state, CRC and rebind OK");
}
