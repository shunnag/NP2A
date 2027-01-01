/*
 * NP2A port layer: small host services the core expects from every port:
 * port settings, task state, joystick, mouse, serial/parallel/MIDI
 * (the MIDI boards' ports from np2a_midi.c, no device for the rest),
 * message boxes.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <np2.h>
#include <taskmng.h>
#include <joymng.h>
#include <mousemng.h>
#include <scrnmng.h>
#include <commng.h>

#include <stdatomic.h>
#if defined(NP2A_RS)
#include <npjoy.h>
#endif

/* ---- port settings ------------------------------------------------------ */

NP2OSCFG np2oscfg;
char modulefile[MAX_PATH];

/* ---- task --------------------------------------------------------------- */

BOOL task_avail;

void taskmng_initialize(void)
{
	task_avail = TRUE;
}

/* Called by the core when the guest asks the emulator to quit. The frontend
   owns the run loop, so this only records the request and tells it. */
void taskmng_exit(void)
{
	if (task_avail) {
		task_avail = FALSE;
		np2a_post_message(NP2A_MESSAGE_INFO, "NP2A", "The guest requested to quit the emulator.");
	}
}

void taskmng_rol(void)
{
}

BOOL taskmng_sleep(UINT32 tick)
{
	(void)tick;
	return task_avail;
}

/* ---- joystick ----------------------------------------------------------- */

/* NP2A_JOY_* bits of the pad, plus this bit while a pad is connected. The
   frontend sets it from any thread; the core reads it on the emulation
   thread whenever the guest reads the joystick port. */
#define NP2A_JOY_CONNECTED	0x80000000u

static _Atomic uint64_t s_joystick = UINT64_C(0x8000800000000000);

#if defined(NP2A_RS)
uint8_t rs_joy_sample(uint16_t *x, uint16_t *y)
{
	uint64_t sample = atomic_load_explicit(&s_joystick, memory_order_relaxed);
	*x = (uint16_t)(sample >> 32);
	*y = (uint16_t)(sample >> 48);
	return (sample & NP2A_JOY_CONNECTED) ? (uint8_t)((sample >> 8) & 15u) : 0xff;
}
#endif

void np2a_joystick_set(bool connected, uint32_t buttons)
{
	int x = !!(buttons & NP2A_JOY_RIGHT) - !!(buttons & NP2A_JOY_LEFT);
	int y = !!(buttons & NP2A_JOY_DOWN) - !!(buttons & NP2A_JOY_UP);
	np2a_joystick_sample(connected, buttons, x < 0 ? 0 : x ? 65535 : 32768,
		y < 0 ? 0 : y ? 65535 : 32768, (uint8_t)(buttons >> 4));
}

void np2a_joystick_sample(bool connected, uint32_t buttons, uint16_t x, uint16_t y, uint8_t face)
{
	uint64_t v = connected ? (uint64_t)y << 48 | (uint64_t)x << 32 |
		NP2A_JOY_CONNECTED | (uint32_t)(face & 15u) << 8 | (buttons & 0xffu) :
		UINT64_C(0x8000800000000000);
	atomic_store_explicit(&s_joystick, v, memory_order_relaxed);
}

/* The PC-98 pad is active low: a pressed direction or button clears its bit.
   All bits set means no direction and no button. */
REG8 joymng_getstat(void)
{
	uint32_t v = (uint32_t)atomic_load_explicit(&s_joystick, memory_order_relaxed);
	REG8 ret = 0xff;

	if (!(v & NP2A_JOY_CONNECTED)) {
		return ret;
	}
	if (v & NP2A_JOY_UP) {
		ret &= (REG8)~JOY_UP_BIT;
	}
	if (v & NP2A_JOY_DOWN) {
		ret &= (REG8)~JOY_DOWN_BIT;
	}
	if (v & NP2A_JOY_LEFT) {
		ret &= (REG8)~JOY_LEFT_BIT;
	}
	if (v & NP2A_JOY_RIGHT) {
		ret &= (REG8)~JOY_RIGHT_BIT;
	}
	if (v & NP2A_JOY_BUTTON1) {
		ret &= (REG8)~JOY_BTN1_BIT;
	}
	if (v & NP2A_JOY_BUTTON2) {
		ret &= (REG8)~JOY_BTN2_BIT;
	}
	if (v & NP2A_JOY_RAPID1) {
		ret &= (REG8)~JOY_RAPIDBTN1_BIT;
	}
	if (v & NP2A_JOY_RAPID2) {
		ret &= (REG8)~JOY_RAPIDBTN2_BIT;
	}
	return ret;
}

REG8 joymng_available(void)
{
	return (atomic_load_explicit(&s_joystick, memory_order_relaxed) & NP2A_JOY_CONNECTED) ? 1 : 0;
}

void joymng_initialize(void)
{
}

void joymng_deinitialize(void)
{
}

void joymng_sync(void)
{
}

/* ---- mouse -------------------------------------------------------------- */

MOUSEMNG mousemng;
static _Atomic bool s_mouse_position_used;

#if defined(NP2A_RS)
/* Emulation thread only. A PC-98 bus mouse has no wheel interrupt.
   A tiny bus movement wakes the Windows class driver only after the
   guest has identified itself. The filter replaces it with the same
   absolute position. No timer or additional guest IRQ is needed. */
static bool s_wheel_driver;
static int s_pending_wheel;

/* Leaving the screen cancels input, not the driver's registration.
   A core reset or state load also resets the NP2 system port. */
void mousemng_wheel_cancel(void)
{
	s_pending_wheel = 0;
}

void mousemng_wheel_reset(void)
{
	s_wheel_driver = false;
	mousemng_wheel_cancel();
}

void mousemng_scroll(int steps)
{
	if (!mousemng.absolute || !s_wheel_driver) return;
	long long sum = (long long)s_pending_wheel + steps;
	s_pending_wheel = sum > 31 ? 31 : sum < -31 ? -31 : (int)sum;
	if (!mousemng.x && !mousemng.y && s_pending_wheel) mousemng.x = 1;
}

BOOL mousemng_wheel_pending(void)
{
	return s_pending_wheel && s_wheel_driver && mousemng.absolute;
}

/* mw1: W, two 6+6+4 bit coordinates (low group first), detents + 64,
   check group and NUL. Printable groups keep the system port's string
   framing and leave its parameter register and every guest register alone. */
void mousemng_wheel_reply(char *reply)
{
	int x, y;
	/* RSMOUSE probes at driver startup, often in relative mode.
	   The first absolute position can arrive together with a detent. */
	s_wheel_driver = true;
	if (!mousemng_getabspos(&x, &y)) {
		reply[0] = 'R';
		reply[1] = 0;
		return;
	}
	reply[0] = 'W';
	for (int i = 1; i <= 6; ++i) {
		int v = i <= 3 ? x : y;
		reply[i] = 32 + ((v >> (6 * ((i - 1) % 3))) & 63);
	}
	reply[7] = 64 + s_pending_wheel;
	s_pending_wheel = 0;
	unsigned check = 0;
	for (int i = 1; i <= 7; ++i) check = check * 3 + reply[i];
	reply[8] = 32 + (check & 63);
	reply[9] = 0;
}
#endif

void mousemng_initialize(void)
{
#if defined(NP2A_RS)
	mousemng_wheel_reset();
#endif
	memset(&mousemng, 0, sizeof(mousemng));
	atomic_store(&s_mouse_position_used, false);
	mousemng.btn = uPD8255A_LEFTBIT | uPD8255A_RIGHTBIT;
}

UINT8 mousemng_getstat(SINT16 *x, SINT16 *y, int clear)
{
	*x = mousemng.x;
	*y = mousemng.y;
	if (clear) {
		mousemng.x = 0;
		mousemng.y = 0;
	}
	return mousemng.btn;
}

static SINT16 addclamp(SINT16 v, int d)
{
	long long r = (long long)v + d;
	if (r > 32767) {
		r = 32767;
	} else if (r < -32768) {
		r = -32768;
	}
	return (SINT16)r;
}

void mousemng_sync(int mpx, int mpy)
{
	mousemng_onmove(mpx, mpy);
}

void mousemng_onmove(int dx, int dy)
{
	mousemng.x = addclamp(mousemng.x, dx);
	mousemng.y = addclamp(mousemng.y, dy);
}

/* The NT mouse filter queries getmpos on receipt of a mouse packet.
   Supply one small step only when the position changes. No host window
   coordinates, buttons or cursor visibility are queried by the core. */
void mousemng_setabspos(BOOL available, UINT16 x, UINT16 y)
{
	if (!available) {
		if (mousemng.absolute) {
			mousemng.x = mousemng.y = 0;
			mousemng.absx = mousemng.absy = 0;
			mousemng.absolute = FALSE;
			atomic_store(&s_mouse_position_used, false);
		}
		return;
	}
	if (mousemng.absolute && x == mousemng.absx && y == mousemng.absy) return;
	mousemng.x = x < mousemng.absx ? -1 : x > mousemng.absx;
	mousemng.y = y < mousemng.absy ? -1 : y > mousemng.absy;
	if (!mousemng.x && !mousemng.y) mousemng.x = 1;
	mousemng.absx = x;
	mousemng.absy = y;
	mousemng.absolute = TRUE;
}

UINT8 mousemng_getabspos(int *x, int *y)
{
	if (!mousemng.absolute) return 0;
	*x = mousemng.absx;
	*y = mousemng.absy;
	atomic_store(&s_mouse_position_used, true);
	return 1;
}

bool np2a_mouse_position_used(void)
{
	return atomic_load(&s_mouse_position_used);
}

UINT8 mousemng_getabspospixel(int *x, int *y)
{
	if (!mousemng_getabspos(x, y) || scrnmng.width <= 0 || scrnmng.height <= 0) return 0;
	*x = (*x * scrnmng.width) >> 16;
	*y = (*y * scrnmng.height) >> 16;
	return 1;
}

/* The bits are active low: a pressed button clears its bit. */
void mousemng_setbuttons(BOOL left, BOOL right)
{
	UINT8 btn = uPD8255A_LEFTBIT | uPD8255A_RIGHTBIT;
	if (left) {
		btn &= (UINT8)~uPD8255A_LEFTBIT;
	}
	if (right) {
		btn &= (UINT8)~uPD8255A_RIGHTBIT;
	}
	mousemng.btn = btn;
}

void mousemng_enable(UINT proc)
{
	(void)proc;
}

void mousemng_disable(UINT proc)
{
	(void)proc;
}

void mousemng_toggle(UINT proc)
{
	(void)proc;
}

/* ---- serial / parallel / MIDI ------------------------------------------- */

const UINT32 cmserial_speed[10] = {
	110, 300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200
};

static UINT nc_read(COMMNG self, UINT8 *data)
{
	(void)self;
	(void)data;
	return 0;
}

static UINT nc_write(COMMNG self, UINT8 data)
{
	(void)self;
	(void)data;
	return 0;
}

static UINT nc_writeretry(COMMNG self)
{
	(void)self;
	return 1;
}

static void nc_blocktransfer(COMMNG self)
{
	(void)self;
}

static UINT nc_lastwritesuccess(COMMNG self)
{
	(void)self;
	return 1;
}

static UINT8 nc_getstat(COMMNG self)
{
	(void)self;
	return 0xf0;
}

static INTPTR nc_msg(COMMNG self, UINT msg, INTPTR param)
{
	(void)self;
	(void)msg;
	(void)param;
	return 0;
}

static void nc_release(COMMNG self)
{
	(void)self;
}

static _COMMNG com_nc = {
	COMCONNECT_OFF, nc_read, nc_write, nc_writeretry, nc_blocktransfer,
	nc_blocktransfer, nc_lastwritesuccess, nc_getstat, nc_msg, nc_release,
	0, 0, 0
};

void commng_initialize(void)
{
	np2a_midi_initialize();
}

/* The MIDI boards' ports have a device of their own (np2a_midi.c), for
   both values of onReset; every other port has none. Never NULL: the boards
   write without checking. */
COMMNG commng_create(UINT device, BOOL onReset)
{
	COMMNG midi = np2a_midi_open(device);
	(void)onReset;
	return (midi != NULL) ? midi : &com_nc;
}

void commng_destroy(COMMNG hdl)
{
	if (hdl != NULL) {
		hdl->release(hdl);
	}
}

/* ---- message boxes ------------------------------------------------------ */

void np2a_port_msgbox(const char *title, const char *msg)
{
	if (np2a_exit_pending) {
		return;
	}
	np2a_msgbox_count++;
	np2a_post_message(NP2A_MESSAGE_WARNING, title ? title : "", msg ? msg : "");
}
