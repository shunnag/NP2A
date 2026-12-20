/* NP2Kai OPN address port. Copyright (c) 2026 shunnag. MIT. */
#pragma once

#include <np2_ymfm.h>

/* YM2608 Application Manual, section on registers 2Dh-2Fh. No data
 * write is required. Only YM2203 and YM2608 sockets call this helper. */
static inline void np2_opna_prescale(POPNA opna, REG8 address)
{
	if (address >= 0x2d && address <= 0x2f && opna->userdata) {
		sound_sync();
		np2_ymfm_write((np2_ymfm *)opna->userdata, address, 0);
	}
}
