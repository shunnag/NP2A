/* Appended only in the temporary Cirrus test target.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "../../port/np2a_port.h"
#include <scrnmng.h>
#include <stdio.h>

#if defined(CPUCORE_IA32)
#define check_display check_display_ia32
#else
#define check_display check_display_i286
#endif
#define SCREEN(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); return 0; } } while (0)

static UINT32 displayed_pixel(np2a_framebuffer *fb, int x, int y)
{
    UINT32 color;
    memcpy(&color, fb->pixels + fb->bytes_per_row * y + x * 4, 4);
    return color & 0xffffff;
}

/* Simulate a driver leaving the MMIO aperture enabled. Compare the
   wide writers with ordered lane accesses on both compiled cores. */
static int check_packed_stores(void)
{
    static CirrusVGAState s;
    UINT8 expected[512], actual[512], fifo[4];
    int saved = cirrusvga_updated;
    memset(&s, 0, sizeof(s));
    s.cirrus_addr_mask = sizeof(actual) - 1;
    s.linear_mmio_mask = sizeof(actual) - 256;
    s.sr[4] = 8;
    s.sr[0x17] = 0x44;
    s.gr[0x0b] = 0x24;
    for (unsigned width = 2; width <= 4; width += 2) {
        for (unsigned i = 0; i + width <= 256; ++i) {
            UINT32 addr = 0xf0000000u + i, value = 0x4512abefu ^ i;
            s.vram_ptr = expected;
            memset(expected, 0x66, sizeof(expected));
            for (unsigned byte = 0; byte < width; ++byte)
                cirrus_linear_writeb(&s, addr + byte, (value >> (8 * byte)) & 255);
            s.vram_ptr = actual;
            memset(actual, 0x66, sizeof(actual));
            cirrusvga_updated = 0;
            SCREEN(cirrus_packed_write(&s, addr, value, width));
            SCREEN(cirrusvga_updated && !memcmp(actual, expected, sizeof(actual)));
            memset(actual, 0x66, sizeof(actual));
            cirrusvga_updated = 0;
            if (width == 2) cirrus_linear_writew(&s, addr, value);
            else cirrus_linear_writel(&s, addr, value);
            SCREEN(cirrusvga_updated && !memcmp(actual, expected, sizeof(actual)));
        }
        cirrusvga_updated = 0;
        SCREEN(!cirrus_packed_write(&s, 257 - width, 1, width));
        s.sr[0x17] = 0;
        SCREEN(!cirrus_packed_write(&s, 513 - width, 1, width));
        s.sr[0x17] = 0x44;
        s.cirrus_srcptr = fifo;
        s.cirrus_srcptr_end = fifo + 1;
        SCREEN(!cirrus_packed_write(&s, 0, 1, width));
        s.cirrus_srcptr = s.cirrus_srcptr_end = NULL;
        s.sr[4] = 0;
        SCREEN(!cirrus_packed_write(&s, 0, 1, width));
        s.sr[4] = 8;
        s.gr[5] = 4;
        SCREEN(!cirrus_packed_write(&s, 0, 1, width));
        s.gr[5] = 0;
        s.gr[0x0b] = 2;
        SCREEN(!cirrus_packed_write(&s, 0, 1, width));
        s.gr[0x0b] = 0x14;
        SCREEN(!cirrus_packed_write(&s, 0, 1, width));
        s.gr[0x0b] = 0x24;
        SCREEN(!cirrusvga_updated && !memcmp(actual, expected, sizeof(actual)));
    }
    cirrusvga_updated = saved;
    return 1;
}

__attribute__((visibility("default"))) int check_display(void)
{
    np2a_framebuffer fb;
    CirrusVGAState *s = cirrusvga;
    SCREEN(check_packed_stores());
    /* Actual CRTC, including address units, 555/565 and a padded pitch. */
    SCREEN(s && s->vram_ptr && s->get_resolution && s->get_bpp);
    np2clvga.gd54xxtype = CIRRUS_98ID_Xe10;
    np2wab.vramoffs = 0;
    memset(s->cr, 0, sizeof(s->cr));
    memset(s->sr, 0, sizeof(s->sr));
    s->sr[7] = 1 | CIRRUS_SR7_BPP_16;
    s->cr[1] = 99;
    s->cr[0x12] = 87;
    s->cr[7] = 0x40;
    s->cr[0xd] = 3;
    s->cr[0x13] = 201;
    s->cirrus_hidden_dac_data = 0;
    UINT8 *v = s->vram_ptr;
    memset(v, 0, CIRRUS_VRAM_SIZE_1MB);
    v[12] = 0x00;
    v[13] = 0x7c;
    v[12 + 1608] = 0x1f;
    np2wab_setRelayState(2);
    np2wab_drawframe();
    np2a_scrn_get(&fb);
    SCREEN(fb.width == 800 && fb.height == 600 && fb.dirty && fb.size_changed);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xff0000 && displayed_pixel(&fb, 0, 1) == 0xff);
    s->cirrus_hidden_dac_data = 1;
    np2wab_drawframe();
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && !fb.size_changed && displayed_pixel(&fb, 0, 0) == 0x7b8200);
    np2wab_drawframe();
    np2a_scrn_get(&fb);
    SCREEN(!fb.dirty && !fb.size_changed);
    cirrusvga_updated = 0;
    v[12 + 1608 * 599 + 1598] = 31;
    np2wab_drawframe();
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 799, 599) == 255);

    /* Non-aligned start, a pixel across the VRAM boundary and a short
       visible row. The 32-bit source has an ignored high byte. */
    const UINT32 size = CIRRUS_VRAM_SIZE_1MB;
    CIRRUS_SCANOUT frame = { .vram = v, .size = size, .width = 35, .height = 33,
                             .depth = 24, .pitch = 128, .start = size - 1 };
    v[size - 1] = 0x56;
    v[0] = 0x34;
    v[1] = 0x12;
    v[127] = 0x88;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.width == 35 && fb.height == 33 && fb.size_changed);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0x123456 && displayed_pixel(&fb, 0, 1) == 0x88);
    frame.depth = 32;
    frame.pitch = 144;
    v[2] = 0xef;
    v[3] = 0xcb;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0x123456 && displayed_pixel(&fb, 1, 0) == 0xcb);
    frame.start = 0;
    frame.depth = 8;
    frame.pitch = 35;
    UINT8 palette[768] = {0};
    palette[3] = 63;
    frame.palette = palette;
    memset(v, 1, 35 * 33);
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xff0000);
    palette[4] = 63;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 0, 0) == 0xffff00);
    /* Normal, invert, background, foreground. Test the final bank. */
    frame.cursor_size = 32;
    frame.cursor_limit = size;
    frame.cursor_bank = 63;
    UINT8 hidden[48] = {0};
    frame.cursor_palette = hidden;
    hidden[2] = 63;
    hidden[46] = 63;
    memset(v + size - 16384, 0, 16384);
    v[size - 256] = 0x50;
    v[size - 128] = 0x30;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xffff00 && displayed_pixel(&fb, 1, 0) == 0xff);
    SCREEN(displayed_pixel(&fb, 2, 0) == 0xff && displayed_pixel(&fb, 3, 0) == 0xff00);
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(!fb.dirty);
    hidden[2] = 0;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 2, 0) == 0);
    /* Moving by one pixel must erase the previous inversion before
       applying the new mask. Also change the shape without moving. */
    frame.cursor_x = 1;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 1, 0) == 0xffff00);
    SCREEN(displayed_pixel(&fb, 2, 0) == 0xff && displayed_pixel(&fb, 3, 0) == 0);
    v[size - 256] = 0x90;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 1, 0) == 0xff);
    SCREEN(displayed_pixel(&fb, 2, 0) == 0xffff00 && displayed_pixel(&fb, 4, 0) == 0xff00);
    frame.cursor_y = 1;
    v[35 + 1] = 0;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(fb.dirty && displayed_pixel(&fb, 1, 0) == 0xffff00);
    SCREEN(displayed_pixel(&fb, 1, 1) == 0xffffff);
    v[35 + 1] = 1;
    frame.cursor_size = 64;
    frame.cursor_x = -63;
    frame.cursor_y = -63;
    v[size - 9] = v[size - 1] = 1;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xff00 && displayed_pixel(&fb, 3, 0) == 0xffff00);
    frame.arrow = FakeMouseCursorData;
    frame.cursor_x = 34;
    frame.cursor_y = 32;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xffff00 && displayed_pixel(&fb, 34, 32) == 0);
    frame.arrow = NULL;
    frame.cursor_size = 0;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 34, 32) == 0xffff00);
    const SCRNSURF *gdc = scrnmng_surflock();
    SCREEN(gdc);
    memset(gdc->ptr, 0, gdc->yalign);
    scrnmng_surfunlock(gdc);
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(displayed_pixel(&fb, 0, 0) == 0xffff00);
    frame.width = WAB_MAX_WIDTH + 1;
    cirrus_scanout(&frame);
    frame.width = 1;
    frame.size = 0;
    cirrus_scanout(&frame);
    np2a_scrn_get(&fb);
    SCREEN(!fb.dirty && fb.width == 35 && fb.height == 33);
    np2wab_setRelayState(0);
    return 1;
}
