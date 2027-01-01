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

static int check_figures(void)
{
    GDC_TEST(check_figure_defaults());
    GDC_TEST(check_lines());
    GDC_TEST(check_figure_bits());
    GDC_TEST(check_long_line());
    return 1;
}
