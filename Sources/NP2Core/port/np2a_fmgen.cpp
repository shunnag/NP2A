/*
 * NP2A port layer: fmgen helpers that need its C++ declarations.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>

#if !defined(NP2A_WITHOUT_FMGEN)

#include <stdlib.h>

#include <sound/fmgen/fmgen_opna.h>
#include "np2a_port.h"

/*
 * fmgen's state records hold the output rate the chip synthesised for
 * (OPNBase::DataLoad() restores rate, psgrate, the prescaler and the chip's
 * clock ratio), so a state saved at another sample rate leaves the chip
 * running at that rate inside the stream's: every FM, SSG, rhythm and ADPCM
 * sound off pitch by the ratio of the two rates. This moves the chip to the
 * stream's rate as OPNA::SetRate() does it.
 *
 * The operators recompute their phase steps and envelope rates from the new
 * clock ratio only when marked (Operator::Prepare()); upstream's opna_bind()
 * has just marked them all by writing the FM registers again during the
 * load, and no samples are mixed before the facade calls this, so they pick
 * the new ratio up. PSG::SetClock(), however, sets the noise period to half
 * of what PSG::SetReg(6) sets (an upstream inconsistency), so register 6 is
 * written again with the value it holds.
 */
BOOL np2a_fmgen_follow_rate(void *chip, UINT clock, UINT rate)
{
	FM::OPNA *opna = static_cast<FM::OPNA *>(chip);
	FM::OPNAData *data;
	UINT current;

	if ((opna == NULL) || (rate == 0)) {
		return FALSE;
	}
	/* OPNAData includes a copy of the 256 KiB ADPCM memory. */
	data = static_cast<FM::OPNAData *>(malloc(sizeof(FM::OPNAData)));
	if (data == NULL) {
		return FALSE;
	}
	opna->DataSave(data);
	current = data->opnabase.opnbase.psgrate;
	free(data);
	if (current == rate) {
		return FALSE;
	}
	opna->SetRate(clock, rate, false);
	opna->SetReg(6, opna->GetReg(6));
	return TRUE;
}

#endif /* !defined(NP2A_WITHOUT_FMGEN) */
