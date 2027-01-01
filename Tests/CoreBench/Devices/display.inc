/* Appended to io/gdc.c in a private test build. The final GDC test
   may freely use this machine's video RAM before core termination.
   Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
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
    for (unsigned advanced = 0; advanced < 2; advanced++)
    for (unsigned ph = 0; ph < 4; ph++)
    for (unsigned fast = 0; fast < 2; fast++)
    for (unsigned i = 0; i < NELEMENTS(lower); i++) {
        unsigned pitch = lower[i] + (advanced && (ph & 1) ? 256 : 0);
        unsigned cells = (lower[i] & 254) + (advanced && (ph & 2) ? 256 : 0);
        unsigned step = fast ? pitch & ~1u : pitch * 2;
        np2cfg.uPD72020 = advanced;
        gdc.m.para[GDC_SYNC + 4] = (ph & 2) ? 0x47 : 7;
        gdc.s.para[GDC_SYNC + 4] = (ph & 1) ? 0xc3 : 0x83;
        gdc.s.para[GDC_PITCH] = gdc.m.para[GDC_PITCH] = lower[i];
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
