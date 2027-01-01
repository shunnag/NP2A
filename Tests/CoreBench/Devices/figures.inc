/* Appended after gdc.inc to the private device test build.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */

/* A new FIGS may specify fewer parameters, even without a FIGD. */
static int check_figure_defaults(void)
{
    gdc_oa2(0xa2, 0x4c);
    gdc_oa0(0xa0, 0x0a);
    for (int i = 1; i <= 10; i++) gdc_oa0(0xa0, i);
    gdc_oa2(0xa2, 0x4c);
    gdc_oa0(0xa0, 0x02);
    gdc_oa2(0xa2, 0x23);
    const UINT8 *v = gdc.s.para + GDC_VECTW;
    GDC_TEST(v[0] == 2 && LOADINTELWORD(v + 1) == 0);
    GDC_TEST(LOADINTELWORD(v + 3) == 8 && LOADINTELWORD(v + 5) == 8);
    GDC_TEST((LOADINTELWORD(v + 7) & 0x3fff) == 0x3fff);
    GDC_TEST((LOADINTELWORD(v + 9) & 0x3fff) == 0x3fff);
    return 1;
}

static void figure_word(unsigned word)
{
    gdc_oa0(0xa0, word & 255);
    gdc_oa0(0xa0, (word >> 8) & 255);
}

static void figure(unsigned type, unsigned mode, unsigned pattern, unsigned dc,
                   int d, int d2, int d1, int dm)
{
    gdc_oa2(0xa2, 0x20 | mode);
    gdc_oa2(0xa2, 0x78);
    figure_word(pattern);
    gdc_oa2(0xa2, 0x4c);
    gdc_oa0(0xa0, type);
    figure_word(dc);
    figure_word(d);
    figure_word(d2);
    figure_word(d1);
    figure_word(dm);
    gdc_oa2(0xa2, 0x6c);
}

static void figure_pitch(unsigned pitch)
{
    gdc_oa2(0xa2, 0x47);
    gdc_oa0(0xa0, pitch);
}

/* Derive each expected coordinate from the slope of the entire
   segment, even when the command only draws its middle portion. */
static int line_cases(unsigned page, unsigned plane, unsigned advanced)
{
    const unsigned bases[] = { VRAM_E, VRAM_B, VRAM_R, VRAM_G };
    const int v[][4] = {
        /* major, minor, skip, count */
        {18, 0, 0, 19}, {18, 18, 0, 19}, {18, 9, 0, 19},
        {37, 7, 9, 16}, {23, 17, 3, 16}, {25, 11, 5, 1}
    };
    UINT8 *ptr = mem + bases[plane] + page * VRAM_STEP + 0x1000;
    UINT8 expected[4096];
    const int pitch = page ? 43 : 40;
    const unsigned pattern = 0xa169;
    const unsigned gate = advanced ? 0xed7b : 0xffff;
    gdc_oa6(0xa6, page);
    figure_pitch(pitch);
    write_gate(0xed7b, 0);
    for (int dir = 0; dir < 8; ++dir)
    for (int op = 0; op < 4; ++op)
    for (size_t n = 0; n < sizeof(v)/sizeof(*v); ++n) {
        int m = v[n][0], b = v[n][1], first = v[n][2], count = v[n][3];
        int skip = (2*first*b + m) / (2*m);
        int bias = 2*(first*b - m*skip);
        int bit = (n + op) & 1 ? 15 : 0;
        const unsigned begin = plane*0x4000 + 0x0c00;
        memset(ptr, 0x5a, sizeof(expected));
        memset(expected, 0x5a, sizeof(expected));
        memset(vramupdate + 0x1000, 0, sizeof(expected));
        cursor_at(begin, bit << 4);
        figure(8 | dir, op, pattern, 0xc000 | (count - 1),
               2*b - m + bias, 2*(b-m), 2*b, -1);
        for (int i = 0; i <= count; i++) {
            int secondary = (2*(first + i)*b + m) / (2*m) - skip;
            int horizontal = dir == 1 || dir == 2 || dir == 5 || dir == 6;
            int x = horizontal ? i : secondary;
            int y = horizontal ? secondary : i;
            if (dir >= 4) x = -x;
            if (dir >= 2 && dir <= 5) y = -y;
            int col = bit + x + 32;
            int word = y * pitch + col / 16 - 2;
            int pos = 2048 + word * 2 + (col & 15) / 8;
            unsigned mask = 0x80 >> (col & 7);
            if (i == count) {
                GDC_TEST(read_cursor(begin + word, 1u << (col & 15)));
                break;
            }
            if (!(gate & (1u << (col & 15)))) continue;
            int on = (pattern >> (i & 15)) & 1;
            if (!op || (on && op == 2)) expected[pos] &= ~mask;
            if (on && op == 1) expected[pos] ^= mask;
            if (on && (op == 0 || op == 3)) expected[pos] |= mask;
        }
        GDC_TEST(!memcmp(ptr, expected, sizeof(expected)));
        for (size_t i = 0; i < sizeof(expected); i++)
            if (expected[i] != 0x5a) GDC_TEST(vramupdate[0x1000 + i] == 1u << page);
    }
    return 1;
}

static int check_lines(void)
{
    const UINT8 old_chip = np2cfg.uPD72020;
    const UINT8 pitch = gdc.s.para[GDC_PITCH];
    for (unsigned chip = 0; chip <= 1; ++chip) {
        np2cfg.uPD72020 = chip;
        for (unsigned page = 0; page < 2; page++)
        for (unsigned plane = 0; plane < 4; plane++)
            GDC_TEST(line_cases(page, plane, chip));
        write_gate(0xffff, 0);
    }
    np2cfg.uPD72020 = old_chip;
    figure_pitch(pitch);
    gdc_work(GDCWORK_SLAVE);
    gdc_oa6(0xa6, 0);
    return 1;
}

static int check_figure_bits(void)
{
    const UINT8 chip = np2cfg.uPD72020;
    const UINT8 pitch = gdc.s.para[GDC_PITCH];
    gdc_oa6(0xa6, 0);
    np2cfg.uPD72020 = 1;
    write_gate(0xffff, 0x80);
    figure_pitch(40);
    /* Three dots straddle a plane boundary, followed by a fourth
       without a second CURS, then a masked-off fifth. */
    mem[VRAM_B + 0x7fff] = 0x80;
    mem[VRAM_R] = 1;
    cursor_at(0xd7fff, 0xe0);
    gdc_oa0(0xa0, 0);
    figure(10, 3, 7, 2, -2, -4, 0, -1);
    GDC_TEST(read_cursor(0xd8000, 2));
    GDC_TEST(mem[VRAM_B + 0x7fff] == 0x83 && mem[VRAM_R] == 0x81);
    figure(2, 1, 1, 0, 8, 8, -1, -1);
    GDC_TEST(read_cursor(0xd8000, 4));
    GDC_TEST(mem[VRAM_R] == 0xc1);
    write_gate(0xfffb, 0x80);
    figure(2, 3, 1, 0, 8, 8, -1, -1);
    GDC_TEST(read_cursor(0xd8000, 8) && mem[VRAM_R] == 0xc1);

    /* The display is not a clipping rectangle. Carry the address
       at a scanline boundary and across both ends of the 20-bit EAD. */
    write_gate(0xffff, 0x80);
    cursor_at(0xfffff, 0xf0);
    gdc_oa0(0xa0, 0);
    mem[VRAM_G + 0x7fff] = 0;
    mem[VRAM_E] = 0;
    figure(10, 3, 3, 1, -1, -2, 0, -1);
    GDC_TEST(mem[VRAM_G + 0x7fff] == 1 && mem[VRAM_E] == 0x80);
    GDC_TEST(read_cursor(0, 2));
    figure(14, 1, 6, 2, -2, -4, 0, -1);
    GDC_TEST(mem[VRAM_G + 0x7fff] == 0 && mem[VRAM_E] == 0);
    GDC_TEST(read_cursor(0xfffff, 0x4000));

    /* A single pattern bit applies to all enabled bits. The mask,
       including its carry, steps even on a zero pattern bit. */
    UINT8 *p = mem + VRAM_B + 0x4e;
    memset(p, 0, 10);
    write_gate(0xffff, 0);
    cursor_at(0x4027, 0);
    load_mask(0xffff);
    figure(10, 3, 5, 2, -2, -4, 0, -1);
    GDC_TEST(read_cursor(0x402a, 0xffff));
    GDC_TEST(LOADINTELWORD(p) == 0xffff && LOADINTELWORD(p + 2) == 0);
    GDC_TEST(LOADINTELWORD(p + 4) == 0xffff && LOADINTELWORD(p + 6) == 0);
    cursor_at(0x4027, 0);
    load_mask(0x9001);
    figure(10, 1, 3, 1, -1, -2, 0, -1);
    GDC_TEST(read_cursor(0x4028, 0x4006));
    GDC_TEST(LOADINTELWORD(p) == (0xffff ^ 0x0980));
    GDC_TEST(LOADINTELWORD(p + 2) == 0x04c0);
    np2cfg.uPD72020 = chip;
    figure_pitch(pitch);
    gdc_work(GDCWORK_SLAVE);
    return 1;
}

/* At DC = 3fffh the counter still has to emit the first pixel.
   Starting at bit 0 of word 0 yields 1024 complete words. */
static int check_long_line(void)
{
    UINT8 *p = mem + VRAM_E;
    memset(p, 0, 2049);
    nevent_reset(NEVENT_GDCSLAVE);
    cursor_at(0, 0);
    figure(10, 0, 0x2143, 0x3fff, -1, -2, 0, -1);
    GDC_TEST(read_cursor(1024, 1));
    for (unsigned i = 0; i < 2048; i += 2) {
        GDC_TEST(p[i] == 0xc2 && p[i+1] == 0x84);
    }
    GDC_TEST(!p[2048] && gdc.s_drawing == 8);
    UINT64 rate = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
    GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) ==
             (int)(rate * pccore.multiple * 16384 / 15625 + 30 * pccore.multiple));

    /* Step from +8191 to -8192. Only bit 13 decides the next move. */
    const unsigned pitch = gdc.s.para[GDC_PITCH];
    cursor_at(0, 0);
    figure(9, 3, 0xffff, 2, 8191, 1, -1, -1);
    GDC_TEST(read_cursor(2*pitch, 8));
    return 1;
}

/* Program the charger through the normal ports. In compatible RMW
   mode, writing a one selects the tile at that bit. A set plane
   inhibit bit must leave both bytes of that plane unchanged. */
static int check_charger(void)
{
    const unsigned base[] = { VRAM_B, VRAM_R, VRAM_G, VRAM_E };
    const unsigned tile[] = { 0x5a, 0xb1, 0x03, 0xf0 };
    iocore_out8(0x7c, 0);
    gdc_o6a(0x6a, 4);
    for (unsigned page = 0; page <= 1; ++page)
    for (unsigned rmw = 0; rmw <= 1; ++rmw)
    for (unsigned inhibit = 0; inhibit <= 15; ++inhibit)
    for (unsigned op = 0; op < 4; ++op)
    for (unsigned via_data = 0; via_data <= 1; ++via_data) {
        gdc_oa6(0xa6, page);
        iocore_out8(0x7c, 0x80 | (rmw << 6) | inhibit);
        GDC_TEST(grcg.modereg == (0x80 | (rmw << 6) | inhibit));
        for (int i = 0; i < 4; ++i) {
            iocore_out8(0x7e, tile[i]);
            STOREINTELWORD(mem + base[i] + page*VRAM_STEP + 0x400, 0xc35a);
        }
        cursor_at(0x4200, 0);
        load_mask(0xa103);
        if (via_data) {
            transfer(2, 0, 0x20 | op);
            figure_word(0xffff);
        } else {
            figure(2, op, 1, 0, 8, 8, -1, -1);
        }
        for (int i = 0; i < 4; ++i) {
            const UINT8 *ptr = mem + base[i] + page*VRAM_STEP + 0x400;
            unsigned select = rmw ? (op == 2 ? 0 : 0x85c0) : 0xffff;
            if (inhibit & (1 << i)) select = 0;
            unsigned want = (0xc35a & ~select) | ((tile[i] * 257) & select);
            GDC_TEST(LOADINTELWORD(ptr) == want);
        }
        GDC_TEST(read_cursor(0x4201, 0x4207));
    }
    iocore_out8(0x7c, 0);
    gdc_oa6(0xa6, 0);
    /* A basic charger does not see writes from the GDC. */
    grcg.chip = 1;
    iocore_out8(0x7c, 0xcf);
    mem[VRAM_B + 0x400] = 0;
    cursor_at(0x4200, 0);
    figure(2, 3, 1, 0, 8, 8, -1, -1);
    GDC_TEST(mem[VRAM_B + 0x400] == 0x80);
    iocore_out8(0x7c, 0);
    grcg.chip = 3;
    return 1;
}

static int check_egc_bus(void)
{
    const unsigned base[] = { VRAM_B, VRAM_R, VRAM_G, VRAM_E };
    gdc_o6a(0x6a, 5);
    GDC_TEST(vramop.operate & (1 << VOPBIT_EGC));
    for (unsigned page = 0; page < 2; ++page)
    for (unsigned active = 0; active < 2; ++active)
    for (unsigned inhibit = 0; inhibit <= 15; ++inhibit)
    for (unsigned via_data = 0; via_data < 2; ++via_data)
    for (unsigned op = 0; op < 4; ++op) {
        gdc_oa6(0xa6, page);
        iocore_out8(0x7c, active ? 0x80 : 0);
        iocore_out16(0x4a0, 0xfff0 | inhibit);
        iocore_out16(0x4a2, 0xff);
        iocore_out16(0x4a4, 0x0400);
        iocore_out16(0x4a8, 0x3ff3);
        iocore_out16(0x4ac, 0);
        iocore_out16(0x4ae, 31);
        GDC_TEST(egc.remain == 32 && egc.mask.w == 0x3ff3);
        for (int i = 0; i < 4; ++i) {
            STOREINTELWORD(mem + base[i] + page*VRAM_STEP + 0x380, 0x5a39);
        }
        cursor_at(0x41c0, 0);
        load_mask(0x9005);
        if (via_data) {
            transfer(2, 0, 0x20 | op);
            figure_word(0xffff);
        } else {
            figure(2, op, 1, 0, 8, 8, -1, -1);
        }
        /* Multiple enabled bits must clock the EGC once, not once per bit. */
        GDC_TEST(egc.remain == (active ? 16 : 32));
        for (int i = 0; i < 4; ++i) {
            const UINT8 *ptr = mem + base[i] + page*VRAM_STEP + 0x380;
            unsigned want = 0x5a39;
            if (active) {
                if (!(inhibit & (1 << i))) {
                    unsigned data = op == 2 ? 0 : 0x09a0;
                    want = (want & ~0x3ff3) | (data & 0x3ff3);
                }
            } else if (!i) {
                if (op == 1) want ^= 0x09a0;
                else if (op == 2) want &= ~0x09a0;
                else want |= 0x09a0;
            }
            GDC_TEST(LOADINTELWORD(ptr) == want);
        }
    }
    egc_reset(NULL);
    iocore_out8(0x7c, 0);
    gdc_oa6(0xa6, 0);
    return 1;
}

static int check_charger_bios(void)
{
    const unsigned base[] = { VRAM_B, VRAM_R, VRAM_G, VRAM_E };
    gdc_o6a(0x6a, 4);
    for (unsigned page = 0; page < 2; ++page)
    for (unsigned inhibit = 0; inhibit <= 15; ++inhibit) {
        GDCVECT line = {0};
        gdc_oa6(0xa6, page);
        iocore_out8(0x7c, 0xc0 | inhibit);
        for (int i = 0; i < 4; ++i) {
            iocore_out8(0x7e, i & 1 ? 0xff : 0);
            STOREINTELWORD(mem + base[i] + page*VRAM_STEP + 0x404, 0x00ff);
        }
        /* The BIOS helper supplies an independent cursor and a
           line across the low/high byte boundary. */
        gdcsub_setvectl(&line, 7, 0, 9, 0);
        gdcsub_vectl(0x704202, &line, 5, 3);
        for (int i = 0; i < 4; ++i) {
            unsigned want = inhibit & (1 << i) ? 0x00ff : i & 1 ? 0x40ff : 0x00fe;
            GDC_TEST(LOADINTELWORD(mem + base[i] + page*VRAM_STEP + 0x404) == want);
        }
    }
    iocore_out8(0x7c, 0);
    gdc_oa6(0xa6, 0);
    return 1;
}

static int check_charger_modes(void)
{
    const UINT8 chip = grcg.chip;
    const UINT8 saved = gdc.mode2;
    grcg.chip = 3;
    gdc_o6a(0x6a, 7);
    GDC_TEST(check_charger());
    GDC_TEST(check_charger_bios());
    GDC_TEST(check_egc_bus());
    gdc_o6a(0x6a, 4 | ((saved >> 2) & 1));
    gdc_o6a(0x6a, 6 | ((saved >> 3) & 1));
    grcg.chip = chip;
    return 1;
}

static int check_mode_gate(void)
{
    const UINT8 chip = grcg.chip;
    const UINT8 saved = gdc.mode2;
    const UINT8 initial = vramop.operate;
    const UINT8 selector = gdc.ff2;
    grcg.chip = 3;
    for (int original = 0; original < 2; ++original) {
        int next = original ^ 1;
        gdc_o6a(0x6a, 7);
        gdc_o6a(0x6a, 4 | original);
        gdc_o6a(0x6a, 6);
        gdc_o6a(0x6a, 4 | next);
        GDC_TEST(((gdc.mode2 >> 2) & 1) == original);
        GDC_TEST(((vramop.operate >> VOPBIT_EGC) & 1) == original);
#if defined(SUPPORT_PC9821)
        gdc_o9a0(0x9a0, 7);
        GDC_TEST((gdc_i9a0(0x9a0) & 1) == original);
#endif
        gdc_o6a(0x6a, 7);
        gdc_o6a(0x6a, 4 | next);
        GDC_TEST(((gdc.mode2 >> 2) & 1) == next);
        GDC_TEST(((vramop.operate >> VOPBIT_EGC) & 1) == next);
#if defined(SUPPORT_PC9821)
        GDC_TEST((gdc_i9a0(0x9a0) & 1) == next);
#endif
        /* Old states could already have the new readback value,
           despite using the old memory dispatch. */
        gdc.mode2 ^= 4;
#if defined(SUPPORT_PC9821)
        GDC_TEST((gdc_i9a0(0x9a0) & 1) == next);
#endif
        gdc_o6a(0x6a, 4 | original);
        GDC_TEST(((vramop.operate >> VOPBIT_EGC) & 1) == original);
    }
    gdc_o6a(0x6a, 4 | ((saved >> 2) & 1));
    gdc_o6a(0x6a, 6 | ((saved >> 3) & 1));
    GDC_TEST((vramop.operate & ~(1 << VOPBIT_EGC)) == (initial & ~(1 << VOPBIT_EGC)));
    gdc.ff2 = selector;
    grcg.chip = chip;
    return 1;
}

static int check_figures(void)
{
    GDC_TEST(check_figure_defaults());
    GDC_TEST(check_lines());
    GDC_TEST(check_figure_bits());
    GDC_TEST(check_long_line());
    GDC_TEST(check_mode_gate());
    GDC_TEST(check_charger_modes());
    return 1;
}
