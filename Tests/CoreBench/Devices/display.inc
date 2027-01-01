/* Appended to io/gdc.c in a private test build. The final GDC test
   may freely use this machine's video RAM before core termination.
   Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <mem/memtram.h>
#include <vram/scrndraw.h>
#include <vram/dispsync.h>
#include <vram/makegrph.h>
#include <vram/makegrex.h>
#include <vram/maketext.h>
#include <vram/maketgrp.h>

enum { SCAN_ROWS = 7, SCAN_WIDTH = TEXTXMAX * 8 };
static unsigned scan_blue(unsigned a, unsigned page)
{
    return (a*19 + (a >> 5)*11 + (a >> 8)*7 + page*83) & 255;
}

static unsigned scan_rgb(unsigned cell)
{
    return ((cell >> 7) ^ (cell >> 8) ^ (cell / 5)) % 7 + 1;
}

/* Use contrasting patterns that differ even across multiples of 256. */
static void scan_pattern(void)
{
    memset(pal_monotable, 0, 16);
    pal_monotable[1] = 1;
    memset(mem + 0xa0000, 0, 0x4000);
    for (unsigned i = 0; i < 0x1000; i++)
        mem[0xa2000 + 2*i] = (scan_rgb(i) << 5) | TXTATR_RV;
    for (unsigned page = 0; page < 2; page++) {
        UINT8 *base = mem + page*VRAM_STEP;
        memset(base + VRAM_R, 0, 0x8000);
        memset(base + VRAM_G, 0, 0x8000);
        memset(base + VRAM_E, 0, 0x8000);
        for (unsigned i = 0; i < 0x8000; i++) {
            base[VRAM_B + i] = scan_blue(i, page);
#if defined(SUPPORT_PC9821)
            memset(vramex + (page*32768 + i)*8, scan_blue(i, page), 8);
#endif
        }
    }
}

static int check_scanout(void)
{
    const UINT8 lower[] = {40, 80, 126, 128, 254, 255};
    const unsigned first = 0x7fd0, first_t = 0xff0;
    memset(&dsync, 0, sizeof dsync);
    memset(&crtc, 0, sizeof crtc);
    memset(&tramflag, 0, sizeof tramflag);
    memset(&gdc, 0, sizeof gdc);
    dsync.textymax = dsync.grphymax = SCAN_ROWS;
    gdc.bitac = 0x7f;
    crtc.reg.bl = 15;
    STOREINTELWORD(gdc.m.para + GDC_SCROLL, first_t);
    STOREINTELWORD(gdc.m.para + GDC_SCROLL + 2, SCAN_ROWS << 4);
    STOREINTELWORD(gdc.s.para + GDC_SCROLL, first >> 1);
    scan_pattern();
    for (unsigned advanced = 0; advanced < 2; advanced++)
    for (unsigned ph = 0; ph < 4; ph++)
    for (unsigned fast = 0; fast < 2; fast++)
    for (unsigned sync = 0; sync < 2; sync++)
    for (unsigned i = 0; i < NELEMENTS(lower); i++) {
        if (sync && (lower[i] & 1)) continue; /* AW must be even. */
        unsigned pitch = lower[i] + (advanced && (ph & 1) ? 256 : 0);
        unsigned cells = (lower[i] & 254) + (advanced && (ph & 2) ? 256 : 0);
        unsigned step = fast ? pitch & ~1u : pitch * 2;
        np2cfg.uPD72020 = advanced;
        if (sync) {
            /* Feed the same pixel checks from the command ports. No
               explicit PITCH follows SYNC on either controller. */
            for (unsigned slave = 0; slave < 2; slave++) {
                const UINT8 *params = slave ? defsyncs24 : defsyncm24;
                unsigned high = !!(ph & (slave ? 1 : 2));
                ctl_cmd(slave, 0x47);
                ctl_param(slave, 96);
                ctl_cmd(slave, 0x0f);
                for (unsigned n = 0; n < 8; n++) {
                    unsigned v = n == 1 ? lower[i] - 2 : params[n];
                    if (n == 4 && high) v |= 0x40;
                    ctl_param(slave, v);
                }
                (void)ctl_status(slave);
            }
        } else {
            gdc.m.para[GDC_SYNC + 4] = (ph & 2) ? 0x47 : 7;
            gdc.s.para[GDC_SYNC + 4] = (ph & 1) ? 0xc3 : 0x83;
            gdc.s.para[GDC_PITCH] = gdc.m.para[GDC_PITCH] = lower[i];
        }
        gdc.clock = fast ? 128 : 0;
        STOREINTELWORD(gdc.s.para + GDC_SCROLL + 2, (fast << 14) | (SCAN_ROWS << 4));
        for (unsigned page = 0; page < 2; page++)
        for (unsigned full = 0; full < 2; full++) {
            memset(vramupdate, 3, sizeof vramupdate);
            memset(np2_vram[page], 0xee, SCAN_WIDTH*SCAN_ROWS);
            makegrph(page, full);
            for (unsigned y = 0; y < SCAN_ROWS; y++)
            for (unsigned x = 0; x < SCAN_WIDTH; x++) {
                unsigned a = (first + step*y + x/8) & 32767;
                unsigned bit = (scan_blue(a,page) >> (7-x%8)) & 1;
                GDC_TEST(np2_vram[page][y*SCAN_WIDTH + x] == bit);
            }
#if defined(SUPPORT_PC9821)
            for (unsigned wide = 0; wide <= !page; wide++) {
                gdc.analog = wide ? 4 : 0;
                memset(vramupdate, 3, sizeof vramupdate);
                memset(np2_vram[page], 0xee, SCAN_WIDTH*SCAN_ROWS);
                makegrphex(page, full);
                for (unsigned y = 0; y < SCAN_ROWS; y++)
                for (unsigned x = 0; x < SCAN_WIDTH; x++) {
                    unsigned a = first + step*y + x/8;
                    GDC_TEST(np2_vram[page][y*SCAN_WIDTH + x] ==
                             scan_blue(a & 32767, wide ? a >> 15 : page));
                }
                gdc.analog = 0;
            }
#endif
            for (unsigned dbl = 0; dbl < 2; dbl++) {
                memset(tramupdate, 1, sizeof tramupdate);
                memset(np2_tram, 0xee, SCAN_WIDTH*SCAN_ROWS);
                if (dbl) maketext40(full);
                else maketext(full);
                memset(tramupdate, 1, sizeof tramupdate);
                memset(vramupdate, 3, sizeof vramupdate);
                memset(np2_vram[page], 0xee, SCAN_WIDTH*SCAN_ROWS);
                if (dbl) maketextgrph40(page, full, full);
                else maketextgrph(page, full, full);
                for (unsigned y = 0; y < SCAN_ROWS; y++)
                for (unsigned x = 0; x < SCAN_WIDTH; x++) {
                    unsigned col = dbl ? (x/16)*2 : x/8;
                    unsigned color = scan_rgb((first_t + cells*y + col) & 4095);
                    unsigned a = (first + step*y + x/8) & 32767;
                    unsigned bit = (scan_blue(a,page) >> (7-x%8)) & 1;
                    GDC_TEST(np2_tram[y*SCAN_WIDTH + x] == 16*(color+1));
                    GDC_TEST(np2_vram[page][y*SCAN_WIDTH + x] == bit*color);
                }
            }
        }
    }
    return 1;
}

/* SCROLL lengths count displayed scanlines, even when LR repeats a
   source row. Check both signs of the difference in back porch. */
static int check_splits(void)
{
    enum { rows = 23 };
    const unsigned start[] = {0x7fd0, 0x0180, 0x2244, 0x3988};
    const unsigned length[] = {5, 3, 4, 6};
    memset(&dsync, 0, sizeof dsync);
    memset(&crtc, 0, sizeof crtc);
    memset(&gdc, 0, sizeof gdc);
    dsync.textymax = dsync.grphymax = rows;
    gdc.bitac = 0x7f;
    crtc.reg.bl = 15;
    scan_pattern();
    STOREINTELWORD(gdc.m.para + GDC_SCROLL + 2, rows << 4);
    gdc.m.para[GDC_PITCH] = 80;
    gdc.s.para[GDC_PITCH] = 80;
    for (unsigned advanced = 0; advanced < 2; advanced++)
    for (unsigned mode = 0; mode < 4; mode++)
    for (unsigned delay = 0; delay < 3; delay++) {
        unsigned repeat = mode < 3 ? mode + 1 : 1;
        unsigned cycle = advanced ? 8 : 18;
        np2cfg.uPD72020 = advanced;
        dsync.text_vbp = delay == 1 ? 3 : 0;
        dsync.grph_vbp = delay == 2 ? 3 : 0;
        dsync.textvad = dsync.text_vbp * SCAN_WIDTH;
        dsync.grphvad = dsync.grph_vbp * SCAN_WIDTH;
        gdc.s.para[GDC_CSRFORM] = repeat - 1;
        for (unsigned i = 0; i < 4; i++) {
            UINT8 *p = gdc.s.para + GDC_SCROLL + i*4;
            unsigned im = mode == 3 && (i & 1);
            STOREINTELWORD(p, start[i] >> 1);
            STOREINTELWORD(p + 2, (im << 14) | (length[i] << 4));
        }
        for (unsigned page = 0; page < 2; page++)
        for (unsigned full = 0; full < 2; full++)
        for (unsigned kind = 0; kind < 3; kind++) {
            unsigned first = kind && delay == 1 ? 3 : dsync.grph_vbp;
            memset(tramupdate, 0, sizeof tramupdate);
            memset(vramupdate, 3, sizeof vramupdate);
            memset(np2_vram[page], 0xee, SCAN_WIDTH*(rows+1));
            if (!kind) makegrph(page, full);
            if (kind == 1) maketextgrph(page, full, full);
            if (kind == 2) maketextgrph40(page, full, full);
            for (unsigned y = 0; y <= rows; y++) {
                if (y < first || y == rows) {
                    for (unsigned x = 0; x < SCAN_WIDTH; x++)
                        GDC_TEST(np2_vram[page][y*SCAN_WIDTH+x] == 0xee);
                    continue;
                }
                unsigned line = (y - dsync.grph_vbp) % cycle, part = 0;
                while (line >= length[part])
                    line -= length[part++];
                unsigned step = mode == 3 && (part & 1) ? 80 : 160;
                unsigned a = start[part] + (line / repeat)*step;
                unsigned t = kind ? (y - dsync.text_vbp)*80 : 0;
                for (unsigned x = 0; x < SCAN_WIDTH; x++) {
                    unsigned b = scan_blue((a + x/8) & 32767, page);
                    unsigned col = kind == 2 ? x/16*2 : x/8;
                    unsigned color = kind ? scan_rgb(t + col) : 1;
                    unsigned want = ((b >> (7-x%8)) & 1) * color;
                    GDC_TEST(np2_vram[page][y*SCAN_WIDTH+x] == want);
                }
            }
        }
    }
    return 1;
}

/* Render through the normal display, palette and memory paths. */
static void mixed_screen(unsigned analog)
{
    np2cfg.DISPSYNC = 0;
    pcstat.drawframe = 1;
    memset(&gdc, 0, sizeof gdc);
    memset(&gdcs, 0, sizeof gdcs);
    memset(&crtc, 0, sizeof crtc);
    memset(&tramflag, 0, sizeof tramflag);
    memset(&dsync, 0, sizeof dsync);
    memcpy(gdc.m.para + GDC_SYNC, defsyncm24, 8);
    memcpy(gdc.s.para + GDC_SYNC, defsyncs24, 8);
    gdc.m.para[GDC_PITCH] = 80;
    gdc.s.para[GDC_PITCH] = 40;
    gdc.m.para[GDC_CSRFORM] = 15;
    STOREINTELWORD(gdc.m.para + GDC_SCROLL + 2, 400*16);
    STOREINTELWORD(gdc.s.para + GDC_SCROLL + 2, 400*16);
    gdc.bitac = 0x7f;
    gdc.mode1 = 0x8a;
    crtc.reg.bl = 15;
    crtc.reg.cl = 16;
    gdc.analog = analog;
    gdc_paletteinit();
    gdc.degpal[1] = 0x40;
    gdc.anapal[1].p.b = 0;
    gdc.anapal[1].p.g = 15;
    memset(mem + 0xa0000, 0, 0x4000);
    mem[0xa2000] = 0x40 | TXTATR_RV;
    mem[0xa2002] = 0x60 | TXTATR_RV;
    mem[0xa2004] = 0x80 | TXTATR_VL;
    memset(tramupdate, 0, sizeof tramupdate);
    memset(vramupdate, 0, sizeof vramupdate);
    for (unsigned page = 0; page < 2; page++) {
        UINT8 *v = mem + page*VRAM_STEP;
        memset(v + VRAM_R, 0, 0x8000);
        memset(v + VRAM_G, 0, 0x8000);
        memset(v + VRAM_E, 0, 0x8000);
        memset(v + VRAM_B, 0xff, 0x8000);
    }
    gdcs.textdisp = gdcs.grphdisp = GDCSCRN_ENABLE | GDCSCRN_EXT | GDCSCRN_ALLDRAW2;
    screendisp(NULL);
}

static int check_display_changes(void)
{
    mixed_screen(0);
    GDC_TEST(np2_tram[8] == 64 && np2_vram[0][8] == 3);
    gdc_o68(0x68, 5);
    screendisp(NULL);
    GDC_TEST(np2_tram[8] == 48 && np2_vram[0][8] == 2);
    gdc_o68(0x68, 4);
    screendisp(NULL);
    GDC_TEST(np2_tram[8] == 64 && np2_vram[0][8] == 3);

    GDC_TEST(np2_tram[20] == 80);
    gdc_o68(0x68, 1);
    screendisp(NULL);
    GDC_TEST(!np2_tram[20]);
    gdc_o68(0x68, 0);
    screendisp(NULL);
    GDC_TEST(np2_tram[20] == 80);
    gdc_o68(0x68, 0);
    GDC_TEST(!(gdcs.textdisp & GDCSCRN_MAKE));

    for (unsigned analog = 0; analog < 2; analog++) {
        mixed_screen(analog);
        gdc_oa4(0xa4, 1);
        screendisp(NULL);
        GDC_TEST(np2_vram[1][0] == 2);
        gdc_oa4(0xa4, 0);
        screendisp(NULL);
        memtram_wr8(0xa2000, 0xa0 | TXTATR_RV);
        screendisp(NULL);
        GDC_TEST(np2_vram[0][0] == 5);
        gdc_oa4(0xa4, 1);
        screendisp(NULL);
        GDC_TEST(np2_vram[1][0] == 5);

        if (analog) gdc_oa8(0xa8, 1);
        gdc_oaa(0xaa, 0);
        screendisp(NULL);
        GDC_TEST(!pal_monotable[1] && np2_vram[1][0] == 0);
        gdc_oa4(0xa4, 0);
        screendisp(NULL);
        GDC_TEST(np2_vram[0][0] == 0);
        gdc_oaa(0xaa, analog ? 15 : 0x40);
        screendisp(NULL);
        GDC_TEST(pal_monotable[1] && np2_vram[0][0] == 5);

        for (unsigned source = 0; source < 3; source++) {
            if (source == 0) gdc_o62(0x62, CMD_STOP);
            if (source == 1) { CPU_AH = 0x0d; bios0x18(); }
            if (source == 2) gdc_o62(0x62, CMD_RESET);
            GDC_TEST(!(gdcs.textdisp & GDCSCRN_ENABLE));
            for (unsigned page = 0; page < 2; page++) {
                gdc_oa4(0xa4, page);
                screendisp(NULL);
                GDC_TEST(np2_vram[page][0] == 1);
            }
            if (source == 1) { CPU_AH = 0x0c; bios0x18(); }
            else gdc_o62(0x62, CMD_START);
            GDC_TEST(gdcs.textdisp & GDCSCRN_ENABLE);
            for (int page = 1; page >= 0; page--) {
                gdc_oa4(0xa4, page);
                screendisp(NULL);
                GDC_TEST(np2_vram[page][0] == 5);
            }
        }

        gdc_oa2(0xa2, CMD_STOP);
        memtram_wr8(0xa2000, 0xc0 | TXTATR_RV);
        screendisp(NULL);
        gdc_oa2(0xa2, CMD_START);
        screendisp(NULL);
        GDC_TEST(np2_vram[0][0] == 6);
        gdc_o68(0x68, 2);
        gdc_oa4(0xa4, 1);
        screendisp(NULL);
        gdc_oa4(0xa4, 0);
        screendisp(NULL);
        gdc_o62(0x62, CMD_STOP);
        GDC_TEST(!(gdcs.grphdisp & GDCSCRN_ALLDRAW2) && !gdcs.palchange);
        gdc_o62(0x62, CMD_START);
        GDC_TEST(!(gdcs.grphdisp & GDCSCRN_ALLDRAW2) && !gdcs.palchange);
    }
    CPU_AH = 0x42;
    CPU_CH = 0xa0;
    bios0x18();
    GDC_TEST((gdc.mode1 & 2) && gdcs.palchange);
    gdcs.palchange = 0;
    CPU_AH = 0x42;
    CPU_CH = 0x80;
    bios0x18();
    GDC_TEST(!(gdc.mode1 & 2) && gdcs.palchange);
    return 1;
}
