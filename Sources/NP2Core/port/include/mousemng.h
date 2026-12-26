/*
 * NP2A port layer: relative motion and buttons plus the optional
 * NP21/W absolute position protocol.
 */

#ifndef NP2A_MOUSEMNG_H
#define NP2A_MOUSEMNG_H

#include <compiler.h>

#define SUPPORT_MOUSE_ABSOLUTE

enum {
	uPD8255A_LEFTBIT	= 0x80,
	uPD8255A_RIGHTBIT	= 0x20
};

enum {
	MOUSEPROC_SYSTEM	= 0,
	MOUSEPROC_WINUI,
	MOUSEPROC_BG
};

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	SINT16	x;
	SINT16	y;
	UINT8	btn;
	UINT	flag;
	UINT8	showcount;
	UINT16	absx;
	UINT16	absy;
	BOOL	absolute;
} MOUSEMNG;

extern MOUSEMNG mousemng;

void mousemng_initialize(void);
UINT8 mousemng_getstat(SINT16 *x, SINT16 *y, int clear);
UINT8 mousemng_getabspos(int *x, int *y);
UINT8 mousemng_getabspospixel(int *x, int *y);
void mousemng_sync(int mpx, int mpy);
void mousemng_enable(UINT proc);
void mousemng_disable(UINT proc);
void mousemng_toggle(UINT proc);

/* NP2A: fed by the facade */
void mousemng_onmove(int dx, int dy);
void mousemng_setabspos(BOOL available, UINT16 x, UINT16 y);
#if defined(NP2A_RS)
void mousemng_scroll(int steps);
BOOL mousemng_wheel_pending(void);
void mousemng_wheel_reply(char *reply);
void mousemng_wheel_cancel(void);
void mousemng_wheel_reset(void);
#endif
void mousemng_setbuttons(BOOL left, BOOL right);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_MOUSEMNG_H */
