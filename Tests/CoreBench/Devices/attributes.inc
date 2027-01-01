/* Text-mode checks for a private core. Exercise the complete internal
   line, including the part outside the standard 640-dot crop.
   Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <font/font.h>

static int check_attributes(void)
{
    const unsigned heights[] = {8, 10, 16, 20};
    const unsigned first = 0xfe8;
    const unsigned glyph = 0x80000 + 'A'*16;
    UINT8 saved[32];
    memcpy(saved, fontrom, 16);
    memcpy(saved+16, fontrom+glyph, 16);
    memset(fontrom, 0, 16);
    for (unsigned i = 0; i < 16; i++) fontrom[glyph+i] = (UINT8)(0x69 + i*39);
    memset(&dsync, 0, sizeof dsync);
    memset(&gdc, 0, sizeof gdc);
    memset(&crtc, 0, sizeof crtc);
    memset(&tramflag, 0, sizeof tramflag);
    gdc.bitac = 0x7f;
    gdc.m.para[GDC_PITCH] = 80;
    STOREINTELWORD(gdc.m.para + GDC_SCROLL, first);
    for (unsigned dbl = 0; dbl < 2; dbl++)
    for (unsigned phase = 0; phase < 2; phase++)
    for (unsigned h = 0; h < NELEMENTS(heights); h++)
    for (unsigned k = 0; k < 8; k++) {
        unsigned height = heights[h], width = dbl ? 16 : 8;
        unsigned limit = TEXTXMAX >> dbl;
        unsigned attrs[TEXTXMAX];
        unsigned glyph_height = height <= 10 ? 8 : 16;
        gdc.mode1 = 8 | (dbl ? 4 : 0);
        crtc.reg.bl = height - 1;
        crtc.reg.cl = glyph_height;
        gdc.m.para[GDC_CSRFORM] = height - 1;
        dsync.textymax = height;
        STOREINTELWORD(gdc.m.para + GDC_SCROLL + 2, height << 4);
        tramflag.blinkdisp = phase;
        /* Include blank, hidden, inverted, blinking and ruled cells.
           Vary the last underline's colour independently of the glyph. */
        for (unsigned i = 0; i < limit; i++) {
            unsigned slot = (first + (i << dbl)) & 4095;
            unsigned attr = (i + k*limit) & (dbl ? 0xef : 0xff);
            if (i + 1 == limit) attr = (k << 5) | TXTATR_UL;
            mem[0xa0000 + 2*slot] = 'A';
            mem[0xa0001 + 2*slot] = 0;
            mem[0xa2000 + 2*slot] = (UINT8)attr;
            attrs[i] = attr;
        }
        for (unsigned pass = 0; pass < 2; pass++) {
            memset(np2_tram, 0xee, height*TEXTXMAX*8);
            memset(tramupdate, 0, sizeof tramupdate);
            tramupdate[(first + 32) & 4095] = 1;
            if (dbl) maketext40(pass);
            else maketext(pass);
            for (unsigned y = 0; y < height; y++)
            for (unsigned x = 0; x < TEXTXMAX*8; x++) {
                unsigned i = x / width, pos = x % width;
                unsigned a = attrs[i], color = ((a >> 5) + 1)*16;
                unsigned on = y < glyph_height && (a & TXTATR_ST) &&
                    (!(a & TXTATR_BL) || phase) &&
                    (fontrom[glyph+y] & (128 >> (pos >> dbl)));
                on ^= !!(a & TXTATR_RV);
                if (y+1 == height && x >= 4 && (attrs[(x-4)/width] & TXTATR_UL)) on = 1;
                if (!dbl && (a & TXTATR_VL) && pos == 4) on = 1;
                GDC_TEST(np2_tram[y*TEXTXMAX*8+x] == (on ? color : 0));
            }
        }
    }
    memcpy(fontrom, saved, 16);
    memcpy(fontrom+glyph, saved+16, 16);
    return 1;
}

static void master_cursor(unsigned slot)
{
    ctl_cmd(0, 0x49);
    ctl_param(0, slot & 255);
    ctl_param(0, slot >> 8);
    gdc_work(GDCWORK_MASTER);
}

static void master_form(unsigned top, unsigned bottom)
{
    ctl_cmd(0, 0x4b);
    ctl_param(0, 0x8f);
    ctl_param(0, 0x20 | top); /* steady */
    ctl_param(0, (bottom << 3) | 3); /* blink setting 12 */
    gdc_work(GDCWORK_MASTER);
}

/* Render through the normal frame flags and the master command port.
   Even with hidden characters the cursor is visible. A cursor on the
   first half of a kanji covers both cells. On the second only that cell. */
static int check_cursor_image(void)
{
    const UINT8 shapes[][2] = {{0,15}, {13,15}, {13,14}, {7,9}, {7,9}, {2,14}, {0,0}};
    np2cfg.DISPSYNC = 0;
    pcstat.drawframe = 1;
    for (unsigned dbl = 0; dbl < 2; dbl++) {
        memset(&gdc, 0, sizeof gdc);
        memset(&gdcs, 0, sizeof gdcs);
        memset(&crtc, 0, sizeof crtc);
        memset(&tramflag, 0, sizeof tramflag);
        memset(&dsync, 0, sizeof dsync);
        memcpy(gdc.m.para + GDC_SYNC, defsyncm24, 8);
        memcpy(gdc.s.para + GDC_SYNC, defsyncs24, 8);
        gdc.m.para[GDC_PITCH] = 80;
        STOREINTELWORD(gdc.m.para + GDC_SCROLL + 2, 400*16);
        gdc.bitac = 0x7f;
        gdc.mode1 = 8 | (dbl ? 4 : 0);
        crtc.reg.bl = 15;
        memset(mem + 0xa0000, 0, 0x4000);
        for (unsigned i = 0; i < 4096; i++) mem[0xa2000+i*2] = 0xe0;
        unsigned step = 1u << dbl;
        STOREINTELWORD(mem + 0xa0000 + 160 + 4*step, 0x2122);
        memset(tramupdate, 0, sizeof tramupdate);
        gdcs.textdisp = GDCSCRN_ENABLE | GDCSCRN_EXT | GDCSCRN_ALLDRAW;
        for (unsigned cell = 1; cell <= 4; cell++) {
            master_cursor(80 + cell*step); /* Avoid first-row quirks of the early 7220. */
            for (unsigned j = 0; j < NELEMENTS(shapes); j++) {
                unsigned top = shapes[j][0], bottom = shapes[j][1];
                master_form(top, bottom);
                if (j == 4) GDC_TEST(!(gdcs.textdisp & GDCSCRN_MAKE));
                if (j == 1 || j == 2) {
                    GDC_TEST(!(gdcs.textdisp & GDCSCRN_ALLDRAW));
                    for (unsigned i = 0; i < 4096; i++)
                        GDC_TEST(!!tramupdate[i] == (i == 80 + cell*step));
                }
                screendisp(NULL);
                GDC_TEST(dsync.textymax == 400 && tramflag.curdisp);
                for (unsigned y = 0; y < 32; y++)
                for (unsigned x = 0; x < 640; x++) {
                    unsigned col = x / (8*step);
                    unsigned on = y >= top+16 && y <= bottom+16 &&
                                  (col == cell || (cell == 2 && col == 3));
                    GDC_TEST(np2_tram[y*TEXTXMAX*8+x] == (on ? 128 : 0));
                }
            }
        }
    }
    return 1;
}
