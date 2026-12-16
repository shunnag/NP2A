/*
 * NP2A port layer: small host services the core expects from every port:
 * port settings, task state, joystick (none), mouse, serial/parallel/MIDI
 * (no device), message boxes.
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

/* ---- joystick: none ----------------------------------------------------- */

/* All bits set: no direction, no button (the PC-98 pad is active low). */
REG8 joymng_getstat(void)
{
	return 0xff;
}

REG8 joymng_available(void)
{
	return 0;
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

/* ---- serial / parallel / MIDI: no device -------------------------------- */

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
}

COMMNG commng_create(UINT device, BOOL onReset)
{
	(void)device;
	(void)onReset;
	return &com_nc;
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
	np2a_post_message(NP2A_MESSAGE_WARNING, title ? title : "", msg ? msg : "");
}
