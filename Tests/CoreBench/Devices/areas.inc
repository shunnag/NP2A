/* Appended after figures.inc to the private device test build.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */

/* Compare an 8 KiB window, centred on the initial EAD. The test
   builds absolute dot coordinates rather than calling the GDC stepper. */
static const int across[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int down[8] = {1, 1, 0, -1, -1, -1, 0, 1};

static void expected_dot(UINT8 *dst, int pitch, int x, int y,
                         unsigned gate, unsigned mode, unsigned on)
{
    unsigned bit = 4096 * 8 + 16 * (y * pitch) + x;
    unsigned mask = 0x80 >> (bit & 7);
    if (!(gate & (1u << (bit & 15)))) return;
    if (!mode || (on && mode == 2)) dst[bit / 8] &= ~mask;
    if (on && mode == 1) dst[bit / 8] ^= mask;
    if (on && (!mode || mode == 3)) dst[bit / 8] |= mask;
}

static int check_rectangles(void)
{
    const unsigned bases[] = {VRAM_E, VRAM_B, VRAM_R, VRAM_G};
    const UINT8 chip = np2cfg.uPD72020, old_pitch = gdc.s.para[GDC_PITCH];
    const int width[] = {8, 13, 1};
    const int height[] = {26, 6, 1};
    const UINT64 rate = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
    UINT8 ref[8192];
    for (int advanced = 0; advanced < 2; advanced++) {
        np2cfg.uPD72020 = advanced;
        unsigned gate = advanced ? 0xeda7 : 0xffff;
        write_gate(0xeda7, 0);
        for (int page = 0; page < 2; page++) {
            int pitch = page ? 43 : 40;
            figure_pitch(pitch);
            gdc_oa6(0xa6, page);
            for (unsigned plane = 0; plane < 4; plane++)
            for (int dir = 0; dir < 8; dir++)
            for (int mode = 0; mode < 4; mode++)
            for (int shape = 0; shape < 3; ++shape) {
                int w = width[shape], h = height[shape];
                unsigned pat = shape ? 0x5ac1 : 0xffff;
                unsigned begin = plane * 0x4000 + 0xc00;
                int dot = shape ? 15 : 0;
                UINT8 *p = mem + bases[plane] + page * VRAM_STEP + 0x800;
                memset(ref, 0x69, sizeof(ref));
                memset(p, 0x69, sizeof(ref));
                nevent_reset(NEVENT_GDCSLAVE);
                cursor_at(begin, dot << 4);
                figure(dir | 0x40, mode, pat, 3, w, h, -1, w);
                GDC_TEST(read_cursor(begin, 1u << dot));
                for (int i = 0; i < 2 * (w + h); ++i) {
                    /* Map distance around the outline onto two local axes. */
                    int a = i < w ? i : i < w+h ? w : i < 2*w+h ? 2*w+h-i : 0;
                    int b = i < w ? 0 : i < w+h ? i-w : i < 2*w+h ? h : 2*(w+h)-i;
                    int x = dot + a * across[dir] + b * down[dir];
                    int y = a * down[dir] - b * across[dir];
                    expected_dot(ref, pitch, x, y, gate, mode, (pat >> (i & 15)) & 1);
                }
                GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) ==
                         (int)(rate * pccore.multiple * (2*w+2*h) / 15625 + 30 * pccore.multiple));
                GDC_TEST(!memcmp(ref, p, sizeof(ref)));
            }
        }
        write_gate(0xffff, 0);
    }

    /* With every bit enabled, horizontal movement is by words.
       A 3 by 2 rectangle crosses the B/R plane boundary and back. */
    gdc_oa6(0xa6, 0);
    figure_pitch(16);
    memset(mem + VRAM_B + 0x7ffe, 0, 2);
    memset(mem + VRAM_R, 0, 36);
    cursor_at(0x7fff, 0x90);
    load_mask(0xffff);
    figure(0x40, 1, 0xffff, 3, 1, 2, -1, 1);
    GDC_TEST(read_cursor(0x7fff, 0xffff));
    GDC_TEST(LOADINTELWORD(mem + VRAM_B + 0x7ffe) == 0xffff);
    for (unsigned i = 0; i < 36; ++i)
        GDC_TEST(mem[VRAM_R + i] == (i < 4 || i >= 30 ? 0xff : 0));
    np2cfg.uPD72020 = chip;
    figure_pitch(old_pitch);
    gdc_work(GDCWORK_SLAVE);
    return 1;
}

static int check_arcs(void)
{
    /* Stay inside a single octant. Include a completely masked command,
       DC that the old table cut short, both axes and pattern wrap. */
    const int sample[][3] = {
        /* radius, DC, DM */
        {4, 2, 0}, {5, 3, 4}, {8, 6, 1}, {18, 12, 5},
        {21, 14, 0}, {37, 26, 0}, {37, 26, 11}, {1024, 31, 7}
    };
    const UINT8 chip = np2cfg.uPD72020, old_pitch = gdc.s.para[GDC_PITCH];
    const UINT64 rate = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
    UINT8 ref[8192];
    for (int advanced = 0; advanced < 2; ++advanced) {
        np2cfg.uPD72020 = advanced;
        unsigned gate = advanced ? 0xb5fd : 0xffff;
        write_gate(0xb5fd, 0);
        for (int page = 0; page < 2; ++page) {
            int pitch = page ? 41 : 40;
            UINT8 *p = mem + VRAM_B + page * VRAM_STEP + 0x800;
            figure_pitch(pitch);
            gdc_oa6(0xa6, page);
            for (int dir = 0; dir < 8; ++dir)
            for (int mode = 0; mode < 4; ++mode)
            for (size_t n = 0; n < sizeof(sample)/sizeof(*sample); ++n) {
                int r = sample[n][0], dc = sample[n][1], skip = sample[n][2];
                int dot = (dir & 4) ? 0 : 15;
                unsigned pat = n >= 5 ? 0xa371 : 0xffff;
                int x = 0, y = 0;
                memset(p, 0x35, sizeof(ref));
                memset(ref, 0x35, sizeof(ref));
                nevent_reset(NEVENT_GDCSLAVE);
                cursor_at(0x4c00, dot << 4);
                figure(0x20 | dir, mode, pat, dc, r-1, 2*(r-1), -1, skip);
                for (int i = 0; i <= dc + 1; ++i) {
                    /* Nearest integer to sqrt(r^2 - i^2), using squares
                       at half-pixel boundaries, with no accumulated error. */
                    int b = r;
                    while (b && 4*(r*r-i*i) < (2*b-1)*(2*b-1)) b--;
                    int along_x = dir == 1 || dir == 2 || dir == 5 || dir == 6;
                    x = dot + (dir >= 4 ? -1 : 1) * (along_x ? i : r-b);
                    y = (dir >= 2 && dir <= 5 ? -1 : 1) * (along_x ? r-b : i);
                    if (i >= skip && i <= dc)
                        expected_dot(ref, pitch, x, y, gate, mode, (pat >> ((i-skip)&15)) & 1);
                }
                int col = x + 64;
                GDC_TEST(read_cursor(0x4c00 + y*pitch + col/16 - 4, 1u << (col & 15)));
                GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) ==
                         (int)(rate * pccore.multiple * (dc+1) / 15625 + 30 * pccore.multiple));
                GDC_TEST(!memcmp(p, ref, sizeof(ref)));
                figure(2, 1, 1, 0, 8, 8, -1, -1);
                expected_dot(ref, pitch, x, y, gate, 1, 1);
                GDC_TEST(read_cursor(0x4c00 + y*pitch + (col+1)/16 - 4, 1u << ((col+1) & 15)));
                GDC_TEST(!memcmp(p, ref, sizeof(ref)));
            }
        }
        write_gate(0xffff, 0);
    }
    np2cfg.uPD72020 = chip;
    figure_pitch(old_pitch);
    gdc_work(GDCWORK_SLAVE);
    gdc_oa6(0xa6, 0);
    return 1;
}

static void glyph(unsigned type, unsigned mode, const UINT8 *rows,
                  unsigned width, unsigned height, unsigned zoom)
{
    gdc_oa2(0xa2, 0x46);
    gdc_oa0(0xa0, zoom - 1);
    gdc_oa2(0xa2, 0x20 | mode);
    gdc_oa2(0xa2, 0x78);
    for (int i = 7; i >= 0; --i) gdc_oa0(0xa0, rows[i]);
    gdc_oa2(0xa2, 0x4c);
    gdc_oa0(0xa0, type);
    figure_word(height - 1);
    figure_word(width);
    figure_word(width);
    gdc_oa2(0xa2, 0x68);
}

static int check_characters(void)
{
    const UINT8 rows[] = {0x12, 0x84, 0x3a, 0x11, 0x68, 0xa4, 0x01, 0xdd};
    const unsigned sizes[][3] = {{5,7,1}, {12,10,2}, {8,7,3}, {1,1,16}, {3,5,5}};
    const UINT8 chip = np2cfg.uPD72020;
    const UINT8 old_pitch = gdc.s.para[GDC_PITCH], old_zoom = gdc.s.para[GDC_ZOOM];
    const UINT64 rate = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
    UINT8 ref[8192];
    for (int advanced = 0; advanced < 2; ++advanced) {
        np2cfg.uPD72020 = advanced;
        unsigned gate = advanced ? 0xe53b : 0xffff;
        write_gate(0xe53b, 0);
        for (int page = 0; page < 2; ++page) {
            UINT8 *p = mem + VRAM_G + page * VRAM_STEP + 0x800;
            int pitch = page ? 33 : 40;
            figure_pitch(pitch);
            gdc_oa6(0xa6, page);
            for (int dir = 0; dir < 8; dir++)
            for (int slant = 0; slant <= 1; ++slant)
            for (int mode = 0; mode < 4; mode++)
            for (size_t n = 0; n < sizeof(sizes)/sizeof(*sizes); ++n) {
                int zoom = sizes[n][2], w = sizes[n][0]*zoom, h = sizes[n][1]*zoom;
                int perp = (dir + (slant ? 1 : 2)) % 8;
                int dot = (n & 1) ? 0 : 15;
                memset(p, 0xf5, sizeof(ref));
                memset(ref, 0xf5, sizeof(ref));
                nevent_reset(NEVENT_GDCSLAVE);
                cursor_at(0xcc00, dot << 4);
                glyph(0x10 | dir | (slant << 7), mode, rows, w/zoom, h/zoom, zoom);
                /* Sample a tiled bitmap in absolute screen order, independent
                   of the order in which the controller walks the rows. */
                for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    int col = dot + x * across[dir] + y * across[perp];
                    int row = x * down[dir] + y * down[perp];
                    int bit = (rows[(y/zoom) % 8] >> ((x/zoom) % 8)) & 1;
                    expected_dot(ref, pitch, col, row, gate, mode, bit);
                }
                int tail = h % 2 ? w-1 : 0;
                int col = 64 + dot + tail * across[dir] + h * across[perp];
                int row = tail * down[dir] + h * down[perp];
                GDC_TEST(!memcmp(p, ref, sizeof(ref)));
                GDC_TEST(read_cursor(0xcc00 + row*pitch + col/16 - 4, 1u << (col & 15)));
                GDC_TEST(gdc.s_drawing == 8);
                GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) ==
                         (int)(rate * pccore.multiple * w * h / 15625 + 30 * pccore.multiple));
            }
        }
        write_gate(0xffff, 0);
    }
    np2cfg.uPD72020 = chip;
    figure_pitch(old_pitch);
    gdc_oa2(0xa2, 0x46);
    gdc_oa0(0xa0, old_zoom);
    gdc_work(GDCWORK_SLAVE);
    gdc_oa6(0xa6, 0);
    return 1;
}

static int check_tile_edges(void)
{
    /* Join two physical 4096-byte slices around the B/R boundary.
       Any touched bit outside the left or right mask becomes visible. */
    const UINT8 rows[] = {0x8d, 0xc2, 0x40, 0xa3, 0x18, 0x99, 0x01, 0x4e};
    const int widths[] = {1, 4, 5, 8, 11, 16, 31, 39};
    const UINT8 chip = np2cfg.uPD72020;
    const UINT8 old_pitch = gdc.s.para[GDC_PITCH], old_zoom = gdc.s.para[GDC_ZOOM];
    const UINT64 rate = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
    UINT8 ref[8192];
    const int pitch = 47;
    figure_pitch(pitch);
    for (int page = 0; page <= 1; page++) {
        UINT8 *b = mem + VRAM_B + page * VRAM_STEP + 0x7000;
        UINT8 *r = mem + VRAM_R + page * VRAM_STEP;
        np2cfg.uPD72020 = page;
        unsigned gate = page ? 0xc796 : 0xffff;
        write_gate(0xc796, 0);
        gdc_oa6(0xa6, page);
        for (int dir = 2; dir <= 6; dir += 4)
        for (int slant = 0; slant < 2; ++slant)
        for (int dot = 0; dot < 16; ++dot)
        for (int z = 1; z <= 16; ++z) {
            int width = widths[(dot+z) % 8], w = width*z, h = (1 + (dot&1))*z;
            int sign = dir == 2 ? 1 : -1;
            int mode = (dot + z + page) & 3;
            int x0 = dot - (dir == 2 ? 16 : 0);
            memset(ref, 0xaa, sizeof(ref));
            memset(b, 0xaa, 4096);
            memset(r, 0xaa, 4096);
            nevent_reset(NEVENT_GDCSLAVE);
            cursor_at(dir == 2 ? 0x7fff : 0x8000, dot << 4);
            glyph(0x10 | dir | (slant << 7), mode, rows, width, h/z, z);
            for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int on = (rows[y/z] >> ((x/z) & 7)) & 1;
                expected_dot(ref, pitch, x0 + sign * (x + slant*y), -sign*y, gate, mode, on);
            }
            int col = 1024 + x0 + sign * ((h&1 ? w-1 : 0) + slant*h);
            GDC_TEST(read_cursor(0x8000 - sign*h*pitch + col/16 - 64, 1u << (col & 15)));
            GDC_TEST(!memcmp(ref, b, 4096) && !memcmp(ref+4096, r, 4096));
            GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) ==
                     (int)(rate * pccore.multiple * w * h / 15625 + 30 * pccore.multiple));
        }
        write_gate(0xffff, 0);
    }
    np2cfg.uPD72020 = chip;
    figure_pitch(old_pitch);
    gdc_oa2(0xa2, 0x46);
    gdc_oa0(0xa0, old_zoom);
    gdc_work(GDCWORK_SLAVE);
    gdc_oa6(0xa6, 0);
    return 1;
}

static int check_tile_bus(void)
{
    const UINT8 chip = grcg.chip, saved = gdc.mode2;
    const UINT8 old_pitch = gdc.s.para[GDC_PITCH], old_zoom = gdc.s.para[GDC_ZOOM];
    const UINT8 rows[] = {0x81, 0, 0, 0, 0, 0, 0, 0};
    const unsigned base[] = {VRAM_B, VRAM_R, VRAM_G, VRAM_E};
    grcg.chip = 3;
    gdc_o6a(0x6a, 7);
    gdc_o6a(0x6a, 4);
    gdc_oa6(0xa6, 0);
    figure_pitch(40);
    /* A full mask steps by a word. REPLACE must also clear the six
       intervening words. The next row starts above the last one. */
    UINT8 *p = mem + VRAM_B + 0x400;
    memset(p, 0x33, 18);
    cursor_at(0x4200, 0);
    load_mask(0xffff);
    glyph(0x12, 0, rows, 8, 1, 1);
    GDC_TEST(read_cursor(0x4207 - 40, 0xffff));
    for (int i = 0; i < 9; ++i)
        GDC_TEST(LOADINTELWORD(p+2*i) == (i == 8 ? 0x3333 : i == 0 || i == 7 ? 0xffff : 0));
    /* Plain one-dot MASK with charger enabled must stay on the ordered
       path. The red plane is protected. Only first and last bits select
       the RMW tile even when the GDC operation is REPLACE. */
    for (unsigned mode = 0; mode < 4; ++mode) {
        iocore_out8(0x7c, 0xc2);
        for (int i = 0; i < 4; ++i) {
            iocore_out8(0x7e, i & 1 ? 0 : 0xff);
            STOREINTELWORD(mem + base[i] + 0x400, 0xc301);
        }
        cursor_at(0x4200, 0);
        glyph(0x12, mode, rows, 8, 1, 1);
        GDC_TEST(read_cursor(0x4200 - 40, 0x80));
        for (int i = 0; i < 4; ++i) {
            unsigned value = mode == 2 || i == 1 ? 0xc301 : i & 1 ? 0xc300 : 0xc381;
            GDC_TEST(LOADINTELWORD(mem + base[i] + 0x400) == value);
        }
    }
    iocore_out8(0x7c, 0);
    gdc_o6a(0x6a, 4 | ((saved >> 2) & 1));
    gdc_o6a(0x6a, 6 | ((saved >> 3) & 1));
    grcg.chip = chip;
    figure_pitch(old_pitch);
    gdc_oa2(0xa2, 0x46);
    gdc_oa0(0xa0, old_zoom);
    gdc_work(GDCWORK_SLAVE);
    return 1;
}

static int check_areas(void)
{
    GDC_TEST(check_rectangles());
    GDC_TEST(check_arcs());
    GDC_TEST(check_characters());
    GDC_TEST(check_tile_edges());
    GDC_TEST(check_tile_bus());
    return 1;
}
