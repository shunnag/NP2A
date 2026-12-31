/* Appended to np2a_input.c in the disposable build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(NP2A_RS)
#include <io/iocore.h>
#include <stdio.h>

static int wheel_query(int x, int y, int steps)
{
    for (const char *p = "mw1"; *p; ++p) iocore_out8(0x7ef, *p);
    if (x < 0) return iocore_inp8(0x7ef) == 'R' && !iocore_inp8(0x7ef);
    if (iocore_inp8(0x7ef) != 'W') return 0;
    int d[7], check = 0;
    for (int i = 0; i < 7; i++) {
        int v = iocore_inp8(0x7ef);
        if (v < 32 || v > 95) return 0;
        check = (check * 3 + v) & 63;
        d[i] = v - 32;
    }
    return x == d[0] + 64 * d[1] + 4096 * d[2] && y == d[3] + 64 * d[4] + 4096 * d[5] &&
           steps == d[6] - 32 && iocore_inp8(0x7ef) == 32 + check && !iocore_inp8(0x7ef);
}

#define WHEEL_OK(x) do { if (!(x)) { fprintf(stderr, "wheel line %d: %s\n", __LINE__, #x); return 0; } } while (0)
__attribute__((visibility("default"))) int rs_wheel_check(void)
{
    SINT16 dx, dy;
    /* Relative mode is enough to identify RSMOUSE at DriverEntry.
       Exercise the first detent both on entry and one frame later. */
    WHEEL_OK(wheel_query(-1, 0, 0));
    for (unsigned delay = 0; delay <= 1; ++delay) {
        np2a_mouse_position(true, 3000, 5000);
        if (delay) np2a_input_apply();
        np2a_mouse_wheel(-1);
        np2a_input_apply();
        WHEEL_OK(mousemng_wheel_pending() && wheel_query(3000, 5000, -1));
        WHEEL_OK(wheel_query(3000, 5000, 0));
        np2a_mouse_wheel(1);
        np2a_input_apply();
        WHEEL_OK(mousemng_wheel_pending());
        np2a_mouse_position(false, 0, 0);
        np2a_input_apply();
        WHEEL_OK(!mousemng_wheel_pending());
    }
    /* A reset between the two drivers drops the negotiation as well. */
    mousemng_wheel_reset();
    np2a_mouse_position(true, 0, 65535);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    /* A legacy driver must not get a synthetic movement. */
    np2a_mouse_wheel(1);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    WHEEL_OK(!dx && !dy && !mousemng_wheel_pending() && wheel_query(0, 65535, 0));
    np2a_mouse_wheel(-4);
    np2a_mouse_wheel(1);
    WHEEL_OK(wheel_query(0, 65535, 0));
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    WHEEL_OK(dx == 1 && !dy && wheel_query(0, 65535, -3));
    WHEEL_OK(wheel_query(0, 65535, 0));
    /* The synthetic step should be ready for the first normal 8255
       sample, with no residue for the following frame. Never advance
       regular motion or overwrite movement not yet latched. */
    _MOUSEIF saved = mouseif;
    mouseif.x = mouseif.y = mouseif.rx = mouseif.ry = 0;
    mouseif.upd8255.portc |= 0x10;
    np2a_mouse_wheel(1);
    np2a_input_apply();
    WHEEL_OK(mousemng_wheel_pending());
    mouseif_sync();
    WHEEL_OK(mouseif.x == 1 && !mouseif.y && !mouseif.rx && !mouseif.sx);
    WHEEL_OK(mouseif.intrclock == saved.intrclock && mouseif.timing == saved.timing);
    WHEEL_OK(mouseif.latch_x == saved.latch_x && mouseif.latch_y == saved.latch_y);
    WHEEL_OK(wheel_query(0, 65535, 1) && !mousemng_wheel_pending());
    mouseif.x = 0;
    mouseif_sync();
    WHEEL_OK(!mouseif.x && !mouseif.y);
    np2a_mouse_position(true, 1, 65534);
    np2a_input_apply();
    mouseif_sync();
    WHEEL_OK(!mouseif.x && !mouseif.y && mouseif.rx == 1 && mouseif.ry == -1);
    np2a_mouse_wheel(2);
    np2a_input_apply();
    mouseif_sync();
    WHEEL_OK(mouseif.x == 1 && mouseif.y == -1 && mouseif.rx == 1 && !mouseif.ry);
    WHEEL_OK(wheel_query(1, 65534, 2));
    mouseif = saved;
    np2a_mouse_position(true, 0, 65535);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    np2a_mouse_buttons(true, false);
    np2a_mouse_position(true, 4321, 56789);
    np2a_mouse_buttons(false, false);
    np2a_mouse_wheel(INT32_MAX);
    np2a_input_apply();
    WHEEL_OK(wheel_query(0, 65535, 0));
    np2a_input_apply();
    WHEEL_OK(wheel_query(4321, 56789, 0));
    np2a_input_apply();
    WHEEL_OK(wheel_query(4321, 56789, 31));
    np2a_mouse_wheel(INT32_MIN);
    np2a_input_apply();
    WHEEL_OK(wheel_query(4321, 56789, -31));
    np2a_mouse_wheel(2);
    np2a_input_apply();
    np2a_mouse_wheel(3);
    np2a_mouse_position(false, 0, 0);
    np2a_mouse_position(true, 0, 0);
    np2a_input_apply();
    WHEEL_OK(wheel_query(0, 0, 0));
    np2a_mouse_position(false, 0, 0);
    np2a_mouse_move(22, -7);
    np2a_mouse_wheel(3);
    np2a_input_apply();
    mousemng_getstat(&dx, &dy, 1);
    WHEEL_OK(dx == 22 && dy == -7 && wheel_query(-1, 0, 0));
    return 1;
}
#endif
