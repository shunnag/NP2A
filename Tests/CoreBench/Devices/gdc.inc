/* Appended to the private build of io/gdc.c by test-core-devices.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "../../port/np2a_port.h"
#include <stdio.h>

#if defined(CPUCORE_IA32)
#define check_gdc check_gdc_ia32
#else
#define check_gdc check_gdc_i286
#endif

#define GDC_TEST(e) do { if (!(e)) { \
    fprintf(stderr, "GDC line %d: %s failed\n", __LINE__, #e); return 0; \
} } while (0)

static void cursor_at(unsigned address, unsigned flags)
{
    gdc_oa2(0xa2, 0x49);
    gdc_oa0(0xa0, address & 255);
    gdc_oa0(0xa0, (address >> 8) & 255);
    gdc_oa0(0xa0, (address >> 16) | flags);
}

static void load_mask(unsigned mask)
{
    gdc_oa2(0xa2, 0x4a);
    gdc_oa0(0xa0, mask & 255);
    gdc_oa0(0xa0, mask >> 8);
}

static void transfer(unsigned direction, unsigned count, unsigned command)
{
    gdc_oa2(0xa2, 0x4c);
    gdc_oa0(0xa0, direction);
    gdc_oa0(0xa0, count & 255);
    gdc_oa0(0xa0, count >> 8);
    gdc_oa2(0xa2, command);
}

static int read_cursor(unsigned address, unsigned mask)
{
    unsigned expected[] = { address & 255, (address >> 8) & 255, address >> 16,
                            mask & 255, mask >> 8 };
    gdc_oa2(0xa2, 0xe0);
    for (int i = 0; i < 5; i++) {
        GDC_TEST((gdc_ia0(0xa0) & 7) == 1);
        GDC_TEST(gdc_ia2(0xa2) == expected[i]);
    }
    GDC_TEST((gdc_ia0(0xa0) & 7) == 4);
    return 1;
}

static int cursor_tests(void)
{
    for (unsigned bit = 0; bit < 16; bit++) {
        cursor_at(0x321ab, bit << 4);
        GDC_TEST(read_cursor(0x321ab, 1u << bit));
        load_mask(0x69c3);
        GDC_TEST(read_cursor(0x321ab, 0x69c3));
    }
    /* A two-parameter text CURS does not load the dot address. */
    gdc_o62(0x62, 0x4a);
    gdc_o60(0x60, 0x62);
    gdc_o60(0x60, 0xb1);
    gdc_o62(0x62, 0x49);
    gdc_o60(0x60, 0xf1);
    gdc_o60(0x60, 5);
    gdc_o62(0x62, 0xe0);
    for (int i = 0; i < 5; ++i) {
        GDC_TEST((gdc_i60(0x60) & 7) == 1);
        unsigned b = gdc_i62(0x62);
        if (i < 2) GDC_TEST(b == (i ? 5 : 0xf1));
    }
    GDC_TEST((gdc_i60(0x60) & 7) == 4);
    GDC_TEST(LOADINTELWORD(gdc.m.para + GDC_MASK) == 0xb162);
    return 1;
}

/* Independent pixel-by-pixel oracle. dAD=0 is the leftmost pixel
   in the low byte. No use of the table from the implementation. */
static unsigned pixel(unsigned i)
{
    return 1u << (i ^ 7);
}

static int check_logic(unsigned page, unsigned plane)
{
    const unsigned bases[] = { VRAM_E, VRAM_B, VRAM_R, VRAM_G };
    UINT8 *ptr = mem + bases[plane] + page * VRAM_STEP + 0x300;
    const unsigned types[] = { 0, 0x10, 0x18 };
    gdc_oa6(0xa6, page);
    for (unsigned mode = 0; mode < 4; mode++)
    for (unsigned lane = 0; lane < 3; lane++)
    for (unsigned wg = 0; wg < 2; wg++)
    for (unsigned bit = 0; bit < 16; bit++) {
        unsigned data = bit & 1 ? 0x7352 : 0x826d;
        unsigned word = 0xa55a;
        unsigned mask = (1u << bit) | (1u << (15 - bit));
        STOREINTELWORD(ptr, word);
        vramupdate[0x300] = vramupdate[0x301] = 0;
        cursor_at((plane << 14) + 0x180, wg << 3);
        load_mask(mask);
        transfer(2, 0, 0x20 + types[lane] + mode);
        if (lane != 2) gdc_oa0(0xa0, data & 255);
        if (lane != 1) gdc_oa0(0xa0, data >> 8);
        for (unsigned d = 0; d < 16; d++) {
            if (!(mask & (1u << d)) || (lane == 1 && d >= 8) || (lane == 2 && d < 8)) continue;
            unsigned one = data & (1u << (wg ? d : lane == 2 ? 8 : 0));
            if (!mode) word = one ? word | pixel(d) : word & ~pixel(d);
            if (mode == 1 && one) word ^= pixel(d);
            if (mode == 2 && one) word &= ~pixel(d);
            if (mode == 3 && one) word |= pixel(d);
        }
        GDC_TEST(LOADINTELWORD(ptr) == word);
        GDC_TEST(vramupdate[0x300] == (1u << page));
        GDC_TEST(vramupdate[0x301] == (1u << page));
    }
    return 1;
}

static int check_directions(void)
{
    const int deltas[] = { 43, 44, 1, -42, -43, -44, -1, 42 };
    gdc_oa6(0xa6, 0);
    gdc_oa2(0xa2, 0x47);
    gdc_oa0(0xa0, 43);
    for (unsigned dir = 0; dir < 8; dir++) {
        UINT8 *ptr = mem + VRAM_B + 0x400;
        int step = deltas[dir] * 2;
        for (int j = 0; j < 4; j++) {
            STOREINTELWORD(ptr + j*step, 0x1234);
        }
        cursor_at(0x4200, 0);
        load_mask(0xffff);
        transfer(dir, 0x4001, 0x20); /* GD does not extend DC */
        gdc_oa0(0xa0, 1);
        GDC_TEST(LOADINTELWORD(ptr) == 0x1234);
        gdc_oa0(0xa0, 1);
        gdc_oa0(0xa0, 0);
        gdc_oa0(0xa0, 0);
        GDC_TEST(LOADINTELWORD(ptr) == 0xffff);
        GDC_TEST(LOADINTELWORD(ptr + step) == 0xffff);
        GDC_TEST(LOADINTELWORD(ptr + 2*step) == 0);
        GDC_TEST(LOADINTELWORD(ptr + 3*step) == 0x1234);
        GDC_TEST(read_cursor(0x4200 + 3*deltas[dir], 0xffff));
    }
    cursor_at(0x7fff, 0xf0);
    transfer(2, 1, 0x23);
    gdc_oa0(0xa0, 1);
    gdc_oa0(0xa0, 1);
    GDC_TEST(read_cursor(0x8000, 2));
    GDC_TEST((mem[VRAM_B+0x7fff] & 1) && (mem[VRAM_R] & 0x80));
    cursor_at(0, 0);
    transfer(6, 0, 0x20);
    gdc_oa0(0xa0, 0);
    gdc_oa0(0xa0, 0);
    GDC_TEST(read_cursor(0x3ffff, 0x8000));
    return 1;
}

static unsigned bus_byte(unsigned value)
{
    unsigned out = 0;
    for (unsigned bit = 0; bit < 8; bit++) out |= ((value >> bit) & 1) << (7 - bit);
    return out;
}

static int check_read_fifo(const char *state)
{
    UINT8 *ptr = mem + VRAM_B + 0x80;
    gdc_oa6(0xa6, 0);
    for (int i = 0; i < 80; i++) ptr[i] = (UINT8)(19 + i*73);
    const unsigned cmd[] = { 0xa0, 0xb0, 0xb8 };
    for (unsigned lane = 0; lane < 3; lane++) {
        cursor_at(0x4040, 0);
        load_mask(0xffff);
        transfer(2, 37, cmd[lane]);
        unsigned size = lane ? 37 : 74;
        for (unsigned i = 0; i < size; i++) {
            unsigned full = size - i >= 16 && (lane || !(i & 1));
            GDC_TEST((gdc_ia0(0xa0) & 7) == (full ? 3 : 1));
            unsigned offset = lane ? i * 2 + (lane == 2) : i;
            GDC_TEST(gdc_ia2(0xa2) == bus_byte(ptr[offset]));
        }
        GDC_TEST((gdc_ia0(0xa0) & 7) == 4);
        GDC_TEST(read_cursor(0x4040 + 37, 0xffff));
    }
    cursor_at(0x4040, 0);
    load_mask(0xffff);
    transfer(2, 0x3fff, 0xa0);
    GDC_TEST((gdc_ia0(0xa0) & 7) == 3);
    GDC_TEST(gdc_ia2(0xa2) == bus_byte(ptr[0]));
    GDC_TEST(read_cursor(0x4048, 0xffff)); /* cancel unread bytes */
    cursor_at(0x4040, 0);
    load_mask(0xffff);
    transfer(2, 19, 0xa0);
    GDC_TEST(gdc_ia2(0xa2) == bus_byte(19));
    ptr[1] ^= 255; /* High byte already in the FIFO. */
    GDC_TEST(np2a_state_save(state) == NP2A_OK);
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            memset(ptr, 0, 80);
            GDC_TEST(np2a_state_load(state) == NP2A_OK);
        }
        for (unsigned i = 1; i < 38; i++) {
            GDC_TEST(gdc_ia0(0xa0) & 1);
            GDC_TEST(gdc_ia2(0xa2) == bus_byte(19 + i*73));
        }
        GDC_TEST((gdc_ia0(0xa0) & 7) == 4);
    }
    return 1;
}


static void write_gate(unsigned mask, unsigned control)
{
    gdc_oa2(0xa2, 0x5a);
    gdc_oa0(0xa0, mask & 255);
    gdc_oa0(0xa0, mask >> 8);
    gdc_oa0(0xa0, control);
}

static int check_72020(void)
{
    const UINT8 chip = np2cfg.uPD72020;
    UINT8 *p = mem + VRAM_B + 0x80;
    gdc_oa6(0xa6, 0);
    for (int advanced = 0; advanced <= 1; advanced++) {
        np2cfg.uPD72020 = advanced;
        write_gate(0x3cc3, 0);
        cursor_at(0x4040, 0);
        load_mask(0xff00);
        STOREINTELWORD(p, 0xffff);
        transfer(0, 0, 0x22);
        gdc_oa0(0xa0, 255);
        gdc_oa0(0xa0, 255);
        GDC_TEST(LOADINTELWORD(p) == (advanced ? 0xc3ff : 0x00ff));
        GDC_TEST(read_cursor(0x4040 + 43, 0xff00));

        /* With PN, P3[3:0] is address, not WG. P4 supplies WG. */
        write_gate(0xffff, 0x80);
        cursor_at(0xb4040, 0x30);
        gdc_oa0(0xa0, 0);
        GDC_TEST(read_cursor(advanced ? 0xb4040 : 0x34040, 8));
        if (advanced) {
            load_mask(0xffff);
            transfer(2, 0, 0x20);
            gdc_oa0(0xa0, 1);
            gdc_oa0(0xa0, 0);
            GDC_TEST(LOADINTELWORD(p) == 0xffff);
            cursor_at(0x44040, 0);
            gdc_oa0(0xa0, 0x80);
            load_mask(0xffff);
            transfer(2, 0, 0x20);
            gdc_oa0(0xa0, 1);
            gdc_oa0(0xa0, 0);
            GDC_TEST(LOADINTELWORD(p) == 0x0080);
            GDC_TEST(read_cursor(0x44041, 0xffff));
            cursor_at(0xfffff, 0);
            gdc_oa0(0xa0, 0);
            load_mask(0xffff);
            transfer(2, 1, 0xa0);
            GDC_TEST(read_cursor(0, 0xffff));
        }
        write_gate(0, 0x80);
        gdc_oa2(0xa2, 0);
        cursor_at(0x4040, 0);
        load_mask(0xffff);
        transfer(2, 0, 0x20);
        gdc_oa0(0xa0, 1);
        gdc_oa0(0xa0, 0);
        GDC_TEST(LOADINTELWORD(p) == 0xffff);
        GDC_TEST(read_cursor(0x4041, 0xffff));
    }
    np2cfg.uPD72020 = chip;
    return 1;
}

static int check_drawing_clock(void)
{
    const unsigned multipliers[] = {1, 4, 5, 8, 16, 20, 48, 96, 256, 512, 1024, 1747};
    const UINT old_multiple = pccore.multiple;
    const UINT8 old_mode = pccore.cpumode;
    for (unsigned board = 0; board < 2; ++board) {
        pccore.cpumode = board ? CPUMODE_8MHZ : 0;
        UINT64 scale = board ? 22464 : 27648;
        for (size_t i = 0; i < sizeof(multipliers)/sizeof(*multipliers); ++i) {
            UINT m = multipliers[i];
            pccore.multiple = m;
            nevent_reset(NEVENT_GDCSLAVE);
            int expected = (int)(scale * m * 16384 / 15625 + m * 30);
            for (int job = 1; job <= 2; job++) {
                cursor_at(0x4000, 0);
                load_mask(0);
                transfer(2, 0x3fff, 0x23);
                gdc_oa0(0xa0, 0);
                gdc_oa0(0xa0, 0);
                GDC_TEST(gdc.s_drawing == 8);
                GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) == job * expected);
            }
        }
    }
    pccore.multiple = old_multiple;
    pccore.cpumode = old_mode;
    nevent_reset(NEVENT_GDCSLAVE);
    gdcsub_setslavewait(0xffffffffu);
    GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) == 0x7fffffff);
    gdcsub_setslavewait(250);
    GDC_TEST(nevent_getremain(NEVENT_GDCSLAVE) == 0x7fffffff);
    nevent_reset(NEVENT_GDCSLAVE);
    gdc.s_drawing = 0;
    return 1;
}

/* Return VSYNC and HBLANK in bits 5 and 6. On the 72020, read
 * again with VH selected and keep vertical blank in bit 7. */
static unsigned sample_raster_flags(int slave, int advanced)
{
    unsigned flags = (slave ? gdc_ia0(0xa0) : gdc_i60(0x60)) & 0x60;
    if (advanced) {
        UINT8 *p = slave ? gdc.s.para : gdc.m.para;
        UINT8 old = p[5];
        p[5] |= 0x80;
        flags |= ((slave ? gdc_ia0(0xa0) : gdc_i60(0x60)) & 0x40) << 1;
        p[5] = old;
    }
    return flags;
}

/* Exercise the real frame event and both status ports, without running
 * an instruction between probes. Durations are in guest CPU clocks. */
static int check_raster(const char *state)
{
    static const struct {
        UINT8 sync[8];
        unsigned x, visible, front, pulse, back;
    } modes[] = {
        { {0x10,0x4e,0x07,0x25,0x0d,0x0f,0xc8,0x94}, 112,200,15,8,37 },
        { {0x10,0x4e,0x07,0x25,0x07,0x07,0x90,0x65}, 106,400, 7,8,25 },
        { {0x10,0x4e,0x47,0x0c,0x07,0x0d,0x90,0x89}, 100,400,13,2,34 },
        { {0x10,0x4e,0x4b,0x0c,0x03,0x06,0xe0,0x95}, 100,480, 6,2,37 },
        { {0x10,0x4e,0x07,0x24,0x07,0x00,0x90,0x01}, 106,400,64,32,64 }
    };
    /* Measured 7220AD setup, also found in a PC-9801F ROM.
     * https://diarywind.com/blog/e/nec-7220-sync-format.html
     * The status ports expose all 10+8+8 blank characters together. */
    GDC_TEST(!memcmp(defsyncm24, modes[1].sync, 8));
    const unsigned speeds[] = {1, 8, 96};
    const unsigned multiple = pccore.multiple;
    const unsigned chip = np2cfg.uPD72020;
    const unsigned sync = np2cfg.DISPSYNC;
    const unsigned irq_end = np2a_vsync_irq_end;
    const UINT8 wait[] = {1,2,3,4,5,6};
    UINT8 old_wait[6];
    memcpy(old_wait, np2cfg.wait, sizeof(old_wait));
    memcpy(np2cfg.wait, wait, sizeof(wait));
    np2cfg.DISPSYNC = 0;
    pcstat.drawframe = 0;
    for (unsigned mode = 0; mode < NELEMENTS(modes); mode++)
    /* Only the 72020 interprets the last row's zeroes as full counts. */
    for (unsigned advanced = mode == 4; advanced < 2; advanced++)
    for (unsigned trailing = 0; trailing < 2; trailing++)
    for (unsigned speed = 0; speed < NELEMENTS(speeds); speed++) {
        /* Change the setting before the pulse as well as during it. */
        np2a_vsync_irq_end = mode == 3 ? !trailing : trailing;
        int arm_inside = (mode == 1 && speed == 0) || (mode == 2 && speed == 2);
        pccore.multiple = speeds[speed];
        np2cfg.uPD72020 = advanced;
        GDC_PHASE = GDC_ACTIVE;
        gdc.vsync = 0;
        gdc.vsyncint = speed != 2;
        pic.pi[0].irr &= ~PIC_CRTV;
        pic.pi[0].isr &= ~PIC_CRTV;
        gdc.crt15khz = mode == 0 ? 2 : 0;
        gdc.display = (mode == 2 || mode == 3) ? 1 << GDCDISP_31 : 0;
        memcpy(gdc.m.para, modes[mode].sync, 8);
        memcpy(gdc.s.para, modes[mode].sync, 8);
        gdcs.textdisp = 0;
        gdc_updateclock();
        unsigned lines = modes[mode].visible + modes[mode].front + modes[mode].pulse + modes[mode].back;
        unsigned frame = gdc.dispclock + gdc.vsyncclock;
        GDC_TEST(gdc_resumeclock());
        /* Inconsistent clocks should be rebuilt from SYNC. Corrupt
         * individual fields, including a split with the same total. */
        unsigned border = LOADINTELDWORD(GDC_HBLANK);
        STOREINTELDWORD(GDC_HBLANK, border + 1);
        GDC_TEST(!gdc_resumeclock());
        STOREINTELDWORD(GDC_HBLANK, border);
        ++gdc.hsyncclock;
        GDC_TEST(!gdc_resumeclock());
        --gdc.hsyncclock;
        ++gdc.dispclock;
        --gdc.vsyncclock;
        GDC_TEST(!gdc_resumeclock());
        --gdc.dispclock;
        ++gdc.vsyncclock;
        ++pccore.multiple;
        GDC_TEST(!gdc_resumeclock());
        --pccore.multiple;
        GDC_TEST(gdc_resumeclock());
        unsigned t = 0, high = 0, vertical = 0;
        const unsigned boundary[] = {0, modes[mode].visible, modes[mode].visible + modes[mode].front,
                                     lines - modes[mode].back};
        if (mode == 1) {
            /* 21.0526 MHz / 8 / 106, 440 lines. vclock is in tenths of a Hz. */
            GDC_TEST(gdc.hclock == 24826 && gdc.vclock == 564);
            GDC_TEST(LOADINTELDWORD(GDC_HBLANK) == (UINT64)frame * 26 / 106);
        }
        GDC_TEST(LOADINTELWORD(GDC_LINES) == lines);
        GDC_TEST(frame && gdc.rasterclock == frame / lines);
        GDC_TEST(gdc.dispclock == ((UINT64)frame * modes[mode].visible + lines - 1) / lines);
        nevent_allreset();
        CPU_BASECLOCK = CPU_REMCLOCK = 0;
        pcstat.screendispflag = 1;
        nevent_set(NEVENT_FLAMES, gdc.dispclock, screenvsync, NEVENT_ABSOLUTE);
        for (unsigned phase = 0; phase < 4; phase++) {
            GDC_TEST(GDC_PHASE == phase);
            /* A pulse of the correct width can still be in the wrong
             * place. Check every leading edge to within one CPU clock. */
            SINT64 error = (SINT64)t * lines - (SINT64)frame * boundary[phase];
            GDC_TEST(error > -(SINT64)lines && error < (SINT64)lines);
            if (phase == GDC_FRONT && mode == 3) np2a_vsync_irq_end = trailing;
            if (phase == GDC_BACK && arm_inside) {
                /* A write during the pulse is still armed on a leading-edge
                 * machine, consumed on a trailing-edge machine. */
                GDC_TEST(!!(pic.pi[0].irr & PIC_CRTV) == trailing);
                GDC_TEST(gdc.vsyncint == !trailing);
            } else {
                int fired = speed != 2 && phase >= (trailing ? GDC_BACK : GDC_PULSE);
                GDC_TEST(!!(pic.pi[0].irr & PIC_CRTV) == fired);
                GDC_TEST(gdc.vsyncint == (speed != 2 && !fired));
            }
            if (phase != GDC_ACTIVE) {
                GDC_TEST(MEMWAIT_TRAM == 2 && MEMWAIT_VRAM == 4 && MEMWAIT_GRCG == 6);
            }
            int clocks = nevent_getremain(NEVENT_FLAMES);
            GDC_TEST(clocks > 0 && (unsigned)clocks <= frame - t);
            if (phase == GDC_FRONT && mode == 1 && speed == 1) {
                /* Mimic a state without fractional line counters. */
                STOREINTELWORD(GDC_LINES, 0);
                STOREINTELDWORD(GDC_HBLANK, 0);
                GDC_TEST(!gdc_resumeclock());
                GDC_TEST(np2a_state_save(state) == NP2A_OK);
                GDC_PHASE = GDC_ACTIVE;
                memset(GDC_WIDTH, 0, 16);
                nevent_allreset();
                GDC_TEST(np2a_state_load(state) == NP2A_OK);
                GDC_TEST(GDC_PHASE == GDC_FRONT && nevent_getremain(NEVENT_FLAMES) == clocks);
                GDC_TEST(g_nevent.item[NEVENT_FLAMES].proc == screenvsync);
                GDC_TEST(LOADINTELWORD(GDC_LINES) == lines);
                GDC_TEST(LOADINTELDWORD(GDC_HBLANK) == border);
                /* Program 78 visible characters instead of 80 and lengthen the
                 * back porch by two. On the 72020 also change the number of
                 * lines. The current frame must retain its original timing. */
                UINT8 next[8];
                memcpy(next, modes[mode].sync, sizeof(next));
                next[1] -= 2;
                next[4] += 2;
                if (advanced) {
                    next[2] ^= 0x80;
                    next[5] = 1;
                }
                gdc_o62(0x62, 0x0f);
                for (unsigned k = 0; k < 8; ++k) gdc_o60(0x60, next[k]);
                gdc_work(GDCWORK_MASTER);
                GDC_TEST(!memcmp(gdc.m.para, next, 8) && !gdc.m.rcv);
            }
            if (phase == GDC_PULSE) {
                vertical = clocks;
                np2a_vsync_irq_end = !trailing;
                if (arm_inside) {
                    pic.pi[0].irr &= ~PIC_CRTV;
                    gdc_o64(0x64, 0);
                    GDC_TEST(gdc.vsyncint == 1);
                }
                if (mode == 1 && speed == 1) {
                    /* The new SYNC is pending across the next save. */
                    GDC_TEST(LOADINTELDWORD(GDC_HBLANK) == (UINT64)frame * 26 / 106);
                    GDC_TEST(np2a_state_save(state) == NP2A_OK);
                    nevent_allreset();
                    GDC_TEST(np2a_state_load(state) == NP2A_OK);
                    GDC_TEST(GDC_PHASE == GDC_PULSE && nevent_getremain(NEVENT_FLAMES) == clocks);
                    GDC_TEST(gdc.m.para[1] == 76 && gdc.m.para[4] == 9);
                    GDC_TEST(LOADINTELDWORD(GDC_HBLANK) == (UINT64)frame * 26 / 106);
                    GDC_TEST(LOADINTELWORD(GDC_LINES) == lines && gdc.vclock == 564);
                    GDC_TEST(gdc.dispclock + gdc.vsyncclock == frame);
                }
                if (mode == 1 && speed == 0) {
                    /* A pending edge survives a save even after a live edit.
                     * A consumed edge must not fire again on restore. */
                    GDC_TEST(np2a_state_save(state) == NP2A_OK);
                    gdc.m.reserved = !trailing;
                    gdc.vsyncint = 0;
                    nevent_allreset();
                    GDC_TEST(np2a_state_load(state) == NP2A_OK);
                    GDC_TEST(GDC_PHASE == GDC_PULSE && nevent_getremain(NEVENT_FLAMES) == clocks);
                    GDC_TEST(g_nevent.item[NEVENT_FLAMES].proc == screenvsync);
                    GDC_TEST(gdc.vsyncint && !(pic.pi[0].irr & PIC_CRTV));
                    GDC_TEST(np2a_vsync_irq_end == !trailing);
                }
            }
            for (int i = 0; i < clocks; i++, t++) {
                CPU_REMCLOCK = clocks - i;
                unsigned v = phase == GDC_PULSE ? 0x20 : 0;
                unsigned pos = (UINT64)t * lines % frame;
                unsigned h = (UINT64)pos * modes[mode].x >= (UINT64)frame * 80 ? 0x40 : 0;
                unsigned a = gdc_i60(0x60), b = gdc_ia0(0xa0);
                GDC_TEST((a & 0x60) == (v | h) && (b & 0x60) == (v | h));
                high += !!(a & 0x40);
                if (i == 0 || i == clocks / 2) {
                    for (int ctl = 0; ctl < 2; ctl++) {
                        UINT8 *p = ctl ? gdc.s.para : gdc.m.para;
                        p[5] |= 0x80;
                        unsigned old = np2cfg.uPD72020;
                        for (int use = 0; use < 2; use++) {
                            np2cfg.uPD72020 = use;
                            unsigned flag = use ? (phase ? 0x40 : 0) : h;
                            GDC_TEST((gdc_i60(0x60) & 0x40) == (ctl ? h : flag));
                            GDC_TEST((gdc_ia0(0xa0) & 0x40) == (ctl ? flag : h));
                        }
                        np2cfg.uPD72020 = old;
                        p[5] &= 0x7f;
                    }
                }
            }
            /* IN charges the CPU before reading the port. The same
             * instant must give the same bits whether the pending
             * frame event has run or not. Probe the edge, the -1
             * sentinel, the cost of an IN, and the first line end. */
            const int delay[] = {0, 1, 12, (int)gdc.rasterclock-1};
            unsigned early[NELEMENTS(delay)][2];
            unsigned armed = gdc.vsyncint, irq = pic.pi[0].irr;
            unsigned samples = phase == GDC_BACK ? 1 : NELEMENTS(delay);
            for (unsigned k = 0; k < samples; ++k) {
                CPU_REMCLOCK = -delay[k];
                GDC_TEST(nevent_getremain(NEVENT_FLAMES) == -delay[k]);
                early[k][0] = sample_raster_flags(0, advanced);
                early[k][1] = sample_raster_flags(1, advanced);
            }
            GDC_TEST(GDC_PHASE == phase && gdc.vsyncint == armed && pic.pi[0].irr == irq);
            CPU_REMCLOCK = 0;
            nevent_progress();
            int saved = CPU_REMCLOCK;
            for (unsigned k = 0; k < samples; ++k) {
                CPU_REMCLOCK = saved - delay[k];
                GDC_TEST(phase == GDC_BACK || nevent_getremain(NEVENT_FLAMES) > 0);
                unsigned pulse = phase == GDC_FRONT ? 0x20 : 0;
                GDC_TEST((early[k][0] & 0x20) == pulse && (early[k][1] & 0x20) == pulse);
                unsigned vertical_blank = advanced && phase != GDC_BACK ? 0x80 : 0;
                GDC_TEST((early[k][0] & 0x80) == vertical_blank);
                GDC_TEST((early[k][1] & 0x80) == vertical_blank);
                GDC_TEST(early[k][0] == sample_raster_flags(0, advanced));
                GDC_TEST(early[k][1] == sample_raster_flags(1, advanced));
            }
            CPU_REMCLOCK = saved;
        }
        GDC_TEST(t == frame && !pcstat.screendispflag && GDC_PHASE == GDC_ACTIVE);
        if (mode == 1 && speed == 1) {
            /* The ordinary display update must still consume the new SYNC. */
            unsigned next = gdc.dispclock + gdc.vsyncclock;
            GDC_TEST(LOADINTELDWORD(GDC_HBLANK) == (UINT64)next * 28 / 106);
            GDC_TEST(LOADINTELWORD(GDC_LINES) == (advanced ? 438 : 440));
            GDC_TEST(gdc.vclock == (advanced ? 566 : 564));
        }
        int expected = (UINT64)frame * modes[mode].pulse / lines;
        GDC_TEST(abs((int)vertical - expected) <= 1);
        int blank = (UINT64)frame * (modes[mode].x - 80) / modes[mode].x;
        GDC_TEST(abs((int)high - blank) <= lines);
    }
    /* Zero VFP on a 7220 starts VSYNC directly at the end of video.
     * With no frame event, -1 is a sentinel and not a late read. */
    GDC_TEST(!nevent_iswork(NEVENT_FLAMES) && nevent_getremain(NEVENT_FLAMES) == -1);
    np2cfg.uPD72020 = 0;
    UINT8 old = gdc.m.para[5];
    UINT8 sync3 = gdc.m.para[3];
    gdc.m.para[5] = 0;
    gdc.m.para[3] |= 1;
    GDC_TEST(!(gdc_raster_status(1, gdc.m.para) & 0x20));
    GDC_TEST(gdc_raster_status(0, gdc.m.para) & 0x20);
    GDC_TEST(!(gdc_i60(0x60) & 0x60) && !(gdc_ia0(0xa0) & 0x60));
    gdc.m.para[3] = sync3;
    gdc.m.para[5] = old;
    np2cfg.uPD72020 = 1;
    /* A previous save lacks the additional counters. */
    STOREINTELWORD(GDC_LINES, 0);
    gdc.rasterclock = 106;
    gdc.hsyncclock = 80;
    GDC_TEST(!gdc_blank_status(27, gdc.m.para) && gdc_blank_status(26, gdc.m.para));
    gdc.rasterclock = 0;
    GDC_TEST(!gdc_blank_status(0, gdc.m.para));
    pccore.multiple = multiple;
    np2cfg.uPD72020 = chip;
    np2cfg.DISPSYNC = sync;
    np2a_vsync_irq_end = irq_end;
    memcpy(np2cfg.wait, old_wait, sizeof(wait));
    return 1;
}

static int check_controller(void);
static int check_scanout(void);
static int check_splits(void);
static int check_display_changes(void);
static int check_attributes(void);
static int check_cursor_image(void);
static int check_figures(void);
static int check_areas(void);

__attribute__((visibility("default"))) int check_gdc(const char *state)
{
    gdc_forceready(GDCWORK_MASTER);
    gdc_forceready(GDCWORK_SLAVE);
    GDC_TEST(check_controller());
    GDC_TEST(cursor_tests());
    for (unsigned page = 0; page < 2; page++)
    for (unsigned plane = 0; plane < 4; plane++)
        GDC_TEST(check_logic(page, plane));
    GDC_TEST(check_directions());
    GDC_TEST(check_read_fifo(state));
    GDC_TEST(check_72020());
    GDC_TEST(check_figures());
    GDC_TEST(check_areas());
    GDC_TEST(check_drawing_clock());
    GDC_TEST(check_raster(state));
    GDC_TEST(check_scanout());
    GDC_TEST(check_splits());
    GDC_TEST(check_attributes());
    GDC_TEST(check_cursor_image());
    GDC_TEST(check_display_changes());
    return 1;
}
