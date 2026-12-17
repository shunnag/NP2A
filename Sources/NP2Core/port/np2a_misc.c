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
#include <commng.h>

#include <stdatomic.h>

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

static _Atomic uint32_t s_joystick;

void np2a_joystick_set(bool connected, uint32_t buttons)
{
	uint32_t v = buttons & 0xffu;
	if (connected) {
		v |= NP2A_JOY_CONNECTED;
	}
	atomic_store_explicit(&s_joystick, v, memory_order_relaxed);
}

/* The PC-98 pad is active low: a pressed direction or button clears its bit.
   All bits set means no direction and no button. */
REG8 joymng_getstat(void)
{
	uint32_t v = atomic_load_explicit(&s_joystick, memory_order_relaxed);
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

void mousemng_initialize(void)
{
	memset(&mousemng, 0, sizeof(mousemng));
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
	int r = (int)v + d;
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

/*
 * Upstream diskdrv_hddbind() walks SCSI units 0-7 (SCSIHDD_MAX), but
 * np2cfg.scsihdd has four entries, so for units 4-7 it reads the np2cfg
 * fields after the array (fontfile, biospath, hdrvroot and the bytes after
 * them) as image paths. With the defaults those opens fail, but the error
 * message would be shown at every reset. Units 4-7 cannot be configured, so
 * their messages are dropped; units that do open are disconnected again by
 * the facade (disconnect_phantom_scsi_units() in np2a_facade.c).
 */
static BOOL is_phantom_scsi_message(const char *msg)
{
	return (msg != NULL) && (strncmp(msg, "SCSI#", 5) == 0) && (msg[5] >= '4') && (msg[5] <= '7');
}

void np2a_port_msgbox(const char *title, const char *msg)
{
	if (is_phantom_scsi_message(msg) || np2a_exit_pending) {
		return;
	}
	np2a_msgbox_count++;
	np2a_post_message(NP2A_MESSAGE_WARNING, title ? title : "", msg ? msg : "");
}
