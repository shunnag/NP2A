/* Japanese SP4, Xe10, 800x600. Check all three regions, including the
 * device name and the focused button. No match means no keystroke.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <zlib.h>

static unsigned driver_prompt_area(const np2a_framebuffer *f, int x, int y, int w, int h)
{
    uint8_t line[800*3];
    unsigned sum = 0;
    for (int j = 0; j < h; ++j) {
        const uint8_t *p = f->pixels + (j + y) * f->bytes_per_row + 4*x;
        for (int i = 0; i < w; ++i, p += 4) {
            line[i*3] = p[2]; line[i*3+1] = p[1]; line[i*3+2] = p[0];
        }
        sum = (unsigned)crc32(sum, line, (unsigned)w * 3);
    }
    return sum;
}

static int driver_prompt(unsigned device)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK);
    return f.width == 800 && f.height == 600 && f.format == NP2A_PIXEL_FORMAT_BGRX8888 &&
           driver_prompt_area(&f, 319, 262, 301, 31) == device &&
           driver_prompt_area(&f, 146, 139, 508, 18) == 0xc55c05cd &&
           driver_prompt_area(&f, 319, 363, 322, 62) == 0x98769ea6;
}
