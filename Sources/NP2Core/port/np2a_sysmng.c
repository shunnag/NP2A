/*
 * NP2A port layer: system notifications from the core. Records configuration
 * changes and drive accesses (for drive LEDs), and MIDI activity.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <pccore.h>
#include <sysmng.h>
#include <diskimage/fddfile.h>
#include <fdd/sxsi.h>
#include <io/iocore.h>

/* An access lights its LED until this many frame ends have passed, counting
   the frame of the access: np2a_drive_status() reports it after that frame
   and the four after it (about 90 ms at normal speed). */
#define NP2A_LED_FRAMES	6

UINT sys_updates;
SYSMNGMISCINFO sys_miscinfo;

static UINT8 s_fdd_led[4];
static UINT8 s_hdd_led;
static UINT8 s_cd_led;
static UINT8 s_midi_led;

void np2a_sysmng_reset(void)
{
	memset(s_fdd_led, 0, sizeof(s_fdd_led));
	s_hdd_led = 0;
	s_cd_led = 0;
	s_midi_led = 0;
}

void sysmng_initialize(void)
{
	sys_updates = 0;
	memset(&sys_miscinfo, 0, sizeof(sys_miscinfo));
	np2a_sysmng_reset();
}

void sysmng_deinitialize(void)
{
}

void sysmng_update(UINT update)
{
	sys_updates |= update;
}

void sysmng_cpureset(void)
{
	sys_updates &= (SYS_UPDATECFG | SYS_UPDATEOSCFG);
}

void sysmng_updatecaption(UINT8 flag)
{
	(void)flag;
}

void sysmng_requestupdatecaption(UINT8 flag)
{
	(void)flag;
}

void sysmng_fddaccess(UINT8 drv)
{
	if (drv < 4) {
		s_fdd_led[drv] = NP2A_LED_FRAMES;
	}
}

/* sxsi_prepare() reports every read, write and format of a SASI/IDE or SCSI
   unit here; CD-ROM drives have a lamp of their own. */
void sysmng_hddaccess(UINT8 drv)
{
	if (sxsi_getdevtype(drv) == SXSIDEV_CDROM) {
		s_cd_led = NP2A_LED_FRAMES;
	} else {
		s_hdd_led = NP2A_LED_FRAMES;
	}
}

/* A MIDI port took a byte (np2a_midi.c). */
void np2a_sysmng_midiaccess(void)
{
	s_midi_led = NP2A_LED_FRAMES;
}

void np2a_sysmng_frame(void)
{
	int i;
	for (i = 0; i < 4; i++) {
		if (s_fdd_led[i]) {
			s_fdd_led[i]--;
		}
	}
	if (s_hdd_led) {
		s_hdd_led--;
	}
	if (s_cd_led) {
		s_cd_led--;
	}
	if (s_midi_led) {
		s_midi_led--;
	}
	/* The MIDI lamp stays on while a note sounds. */
	if (np2a_midi_active_voices() > 0) {
		s_midi_led = NP2A_LED_FRAMES;
	}
}

UINT32 np2a_sysmng_drive_status(void)
{
	UINT32 status = 0;
	int i;

	for (i = 0; i < 4; i++) {
		if (fdc.equip & (1 << i)) {
			status |= NP2A_DRIVE_FDD0_INSTALLED << i;
		}
		if (fdd_diskready((REG8)i)) {
			status |= NP2A_DRIVE_FDD0_INSERTED << i;
		}
		if (s_fdd_led[i]) {
			status |= NP2A_DRIVE_FDD0_ACCESS << i;
		}
	}
	if (s_hdd_led) {
		status |= NP2A_DRIVE_HDD_ACCESS;
	}
	if (s_cd_led) {
		status |= NP2A_DRIVE_CD_ACCESS;
	}
	if (s_midi_led) {
		status |= NP2A_DRIVE_MIDI_ACTIVITY;
	}
	return status;
}
