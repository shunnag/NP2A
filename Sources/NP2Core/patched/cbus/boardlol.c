#include	<compiler.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<cbus/cbuscore.h>
#include	<cbus/boardlol.h>
#include	<sound/sound.h>
#include	<sound/soundrom.h>
#include	<sound/fmboard.h>
#if defined(SUPPORT_YMFM_FIX)
#include <np2_opna_io.h>
#endif
#include	<sound/s98.h>

/**
 * SNE Little Orchestra
 * YM2203(OPN) with panning
 *
 */
static void IOOUTCALL opn_o188(UINT port, REG8 dat) {

	g_opna[0].s.addrl = dat;
#if defined(SUPPORT_YMFM_FIX)
	np2_opna_prescale(&g_opna[0], dat);
#endif
	g_opna[0].s.data = dat;
	(void)port;
}

static void IOOUTCALL opn_o18a(UINT port, REG8 dat) {

	UINT	addr;

	if ((g_opna[0].s.addrl & 0xb4) == 0xb4)
		return;

	g_opna[0].s.data = dat;
	addr = g_opna[0].s.addrl;
	S98_put(NORMAL2608, addr, dat);
	opna_writeRegister(&g_opna[0], g_opna[0].s.addrl, dat);
/*
	if (addr < 0x10) {
		if (addr != 0x0e) {
			psggen_setreg(&psg1, addr, dat);
		}
	}
	else if (addr < 0x100) {
		if (addr < 0x30) {
			if (addr == 0x28) {
				if ((dat & 0x0f) < 3) {
					opngen_keyon(dat & 0x0f, dat);
				}
			}
			else {
				fmtimer_setreg(addr, dat);
				if (addr == 0x27) {
					opnch[2].extop = dat & 0xc0;
				}
			}
		}
		else if (addr < 0xc0) {
			opngen_setreg(0, addr, dat);
		}
		g_opna[0].s.reg[addr] = dat;
	}
*/
	(void)port;
}

static REG8 IOINPCALL opn_i188(UINT port) {

	(void)port;
	return g_opna[0].s.status;
}

static REG8 IOINPCALL opn_i18a(UINT port) {

	UINT	addr;

	addr = g_opna[0].s.addrl;
	if (addr == 0x0e) {
		return(fmboard_getjoy(&g_opna[0]));
	}
	else if (addr < 0x10) {
		return opna_readRegister(&g_opna[0], addr);
	}
	(void)port;
	return(g_opna[0].s.data);
}

// ----

static const IOOUT opn_o[4] = {
			opn_o188,	opn_o18a,	NULL,		NULL};

static const IOINP opn_i[4] = {
			opn_i188,	opn_i18a,	NULL,		NULL};

void boardlol_reset(const NP2CFG *pConfig) {
	opna_reset(&g_opna[0], OPNA_MODE_2203 | OPNA_HAS_TIMER);
	opngen_setcfg(&g_opna[0].opngen, 3, OPN_STEREO | 0x007);
	opna_timer(&g_opna[0], (pConfig->snd26opt & 0xc0) | 0x10, NEVENT_FMTIMERA, NEVENT_FMTIMERB);
	soundrom_loadex(pConfig->snd26opt & 7, OEMTEXT("26"));
	g_opna[0].s.base = (pConfig->snd26opt & 0x10)?0x000:0x100;
	// Fixed pan: FM on the left and SSG on the right.
	g_opna[0].s.reg[0xb4] = 0x80;
	g_opna[0].s.reg[0xb5] = 0x80;
	g_opna[0].s.reg[0xb6] = 0x80;
}

void boardlol_bind(void) {
	UINT i;
	opna_bind(&g_opna[0]);
	for (i = 0; i < 3; i++)
		psggen_setpan(&g_opna[0].psg, i, 1);
	cbuscore_attachsndex(0x188 - g_opna[0].s.base, opn_o, opn_i);
}
void boardlol_unbind(void)
{
	cbuscore_detachsndex(0x188 - g_opna[0].s.base);
}

