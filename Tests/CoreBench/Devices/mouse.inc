/* Appended to the two temporary input implementations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <io/iocore.h>
#include <scrnmng.h>
#include <stdio.h>

#if defined(CPUCORE_IA32)
#define check_mouse check_mouse_ia32
#else
#define check_mouse check_mouse_i286
#endif

static int position_reply(unsigned mode, const char *expected)
{
    iocore_out8(0x7ed, mode);
    for (const char *p = "getmpos"; *p; ++p) iocore_out8(0x7ef, *p);
    do {
        if (iocore_inp8(0x7ef) != *expected) return 0;
    } while (*expected++);
    return 1;
}

#define MOUSE_CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s failed\n", #expr); return 0; } } while (0)
__attribute__((visibility("default"))) int check_mouse(void)
{
    SINT16 dx, dy;
    int x, y;
    MOUSE_CHECK(position_reply(0, ""));
    np2a_mouse_position(true, 0, 0);
    MOUSE_CHECK(position_reply(0, "")); /* only at a frame boundary */
    np2a_input_apply();
    MOUSE_CHECK(!np2a_mouse_position_used());
    MOUSE_CHECK(position_reply(0, "0,0"));
    MOUSE_CHECK(np2a_mouse_position_used());
    mousemng_getstat(&dx, &dy, 1);
    MOUSE_CHECK(dx || dy);
    np2a_mouse_position(true, 0, 0);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    MOUSE_CHECK(!dx && !dy);
    np2a_mouse_position(true, 12, 34);
    np2a_mouse_position(true, 65535, 65535);
    np2a_mouse_buttons(true, false);
    np2a_input_apply();
    MOUSE_CHECK(position_reply(0, "65535,65535"));
    MOUSE_CHECK(mousemng_getabspospixel(&x, &y));
    MOUSE_CHECK(x == scrnmng.width - 1 && y == scrnmng.height - 1);
    MOUSE_CHECK(mousemng_getstat(&dx, &dy, 1) == uPD8255A_RIGHTBIT);
    MOUSE_CHECK(dx == 1 && dy == 1);
    np2a_mouse_buttons(false, false);
    np2a_mouse_position(true, 120, 30);
    np2a_mouse_buttons(false, true);
    np2a_mouse_position(true, 500, 700);
    np2a_mouse_buttons(false, false);
    np2a_input_apply();
    MOUSE_CHECK(position_reply(0, "65535,65535"));
    MOUSE_CHECK(mousemng_getstat(&dx, &dy, 1) == (uPD8255A_LEFTBIT | uPD8255A_RIGHTBIT));
    np2a_input_apply();
    MOUSE_CHECK(position_reply(0, "120,30"));
    MOUSE_CHECK(mousemng_getstat(&dx, &dy, 1) == uPD8255A_LEFTBIT);
    np2a_input_apply();
    MOUSE_CHECK(position_reply(0, "500,700"));
    MOUSE_CHECK(mousemng_getstat(&dx, &dy, 1) == (uPD8255A_LEFTBIT | uPD8255A_RIGHTBIT));
    np2a_mouse_buttons(true, true);
    np2a_mouse_position(false, 1, 1);
    np2a_mouse_move(24, -17);
    np2a_input_apply();
    MOUSE_CHECK(position_reply(0, ""));
    MOUSE_CHECK(!mousemng_getabspospixel(&x, &y));
    MOUSE_CHECK(!np2a_mouse_position_used());
    MOUSE_CHECK(mousemng_getstat(&dx, &dy, 1) == (uPD8255A_LEFTBIT | uPD8255A_RIGHTBIT));
    MOUSE_CHECK(dx == 24 && dy == -17);
    np2a_mouse_move(1, -1);
    np2a_input_apply();
    np2a_mouse_move(INT32_MAX, INT32_MIN);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    MOUSE_CHECK(dx == 32767 && dy == -32768);
    return 1;
}
