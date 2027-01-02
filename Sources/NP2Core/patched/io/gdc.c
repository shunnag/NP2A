#include	<compiler.h>
#include	<scrnmng.h>
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<io/gdc_cmd.tbl>
#include	<io/gdc_sub.h>
#include	<vram/vram.h>
#include	<vram/palettes.h>
#include	<timing.h>
#if defined(BIOS_IO_EMULATION)
#include	<bios/bios.h>
#endif
#if defined(SUPPORT_IA32_HAXM)
#include	<i386hax/haxfunc.h>
#include	<i386hax/haxcore.h>
#endif

#if !defined(CPUCORE_IA32)
#define	SEARCH_SYNC
#endif
#define	TURE_SYNC

typedef struct {
	UINT32	clock;
	UINT	minx;
	UINT	maxx;
	UINT	miny;
	UINT	maxy;
} GDCCLK;

// 31kHzの時の動作クロックが不明…
static const GDCCLK gdcclk[] = {
			{14318180 / 8, 112 - 8, 112 + 8, 200, 300},
			{21052600 / 8, 106 - 6, 106 + 6, 400, 575},
			{25260000 / 8, 100 - 8, 100 + 8, 400, 575}};


typedef struct {
	UINT8	master[8];
	UINT8	slave[8];
} GDCSYNC;

static const UINT8 defsyncm15[8] = {0x10,0x4e,0x07,0x25,0x0d,0x0f,0xc8,0x94};
static const UINT8 defsyncs15[8] = {0x06,0x26,0x03,0x11,0x86,0x0f,0xc8,0x94};

static const UINT8 defsyncm24[8] = {0x10,0x4e,0x07,0x25,0x07,0x07,0x90,0x65};
static const UINT8 defsyncs24[8] = {0x06,0x26,0x03,0x11,0x83,0x07,0x90,0x65};

#if 0
static const UINT8 defsyncm31[8] = {0x10,0x4e,0x47,0x0c,0x07,0x0d,0x90,0x89};
static const UINT8 defsyncs31[8] = {0x06,0x26,0x41,0x0c,0x83,0x0d,0x90,0x89};
#endif	/* 0 */


static const UINT8 defdegpal[4] = {0x04,0x15,0x26,0x37};
static const UINT16 defanapal[16] = {
				0x000,0x007,0x070,0x077,0x700,0x707,0x770,0x777,
				0x444,0x00f,0x0f0,0x0ff,0xf00,0xf0f,0xff0,0xfff};


void gdc_setdegitalpal(int color, REG8 value) {

	if (color & 4) {
		color &= 3;
		value &= 0x0f;
		if ((gdc.degpal[color] ^ value) & 0x07) {
			gdcs.palchange = GDCSCRN_REDRAW;
		}
		gdc.degpal[color] &= 0xf0;
		gdc.degpal[color] |= value;
	}
	else {
		color &= 3;
		value <<= 4;
		if ((gdc.degpal[color] ^ value) & 0x70) {
			gdcs.palchange = GDCSCRN_REDRAW;
		}
		gdc.degpal[color] &= 0x0f;
		gdc.degpal[color] |= value;
	}
}

void gdc_setdegpalpack(int color, REG8 value) {

	if ((gdc.degpal[color] ^ value) & 0x77) {
		gdcs.palchange = GDCSCRN_REDRAW;
	}
	gdc.degpal[color] = (UINT8)value;
}

void gdc_setanalogpal(int color, int rgb, REG8 value) {

	UINT8		*ptr;
	PAL1EVENT	*event;

	ptr = ((UINT8 *)(gdc.anapal + color)) + rgb;
	if (((*ptr) ^ value) & 0x0f) {
		gdcs.palchange = GDCSCRN_REDRAW;
		if (palevent.events < PALEVENTMAX) {
			if (GDC_PHASE == GDC_ACTIVE && !gdc.vsync) {
				event = palevent.event + palevent.events;
				event->clock = g_nevent.item[NEVENT_FLAMES].clock -
											(CPU_BASECLOCK - CPU_REMCLOCK);
				event->color = (UINT16)((color * sizeof(RGB32)) + rgb);
				event->value = (UINT8)value;
				palevent.events++;
			}
			else {
				palevent.vsyncpal = 1;
			}
		}
	}
	*ptr = value;
}

void gdc_setanalogpalall(const UINT16 *paltbl) {

	UINT	c;
	UINT	pal;

	for (c=0; c<16; c++) {
		pal = *paltbl++;
#if defined(SUPPORT_PC9821)
		gdc.anareg[(c * 3) + 0] = (pal >> 8) & 15;
		gdc.anareg[(c * 3) + 1] = (pal >> 4) & 15;
		gdc.anareg[(c * 3) + 2] = (pal >> 0) & 15;
#endif
		gdc_setanalogpal(c, offsetof(RGB32, p.g), (REG8)((pal >> 8) & 15));
		gdc_setanalogpal(c, offsetof(RGB32, p.r), (REG8)((pal >> 4) & 15));
		gdc_setanalogpal(c, offsetof(RGB32, p.b), (REG8)((pal >> 0) & 15));
	}
}


void gdc_paletteinit(void) {

	int		c;

	CopyMemory(gdc.degpal, defdegpal, 4);
	for (c=0; c<8; c++) {
		gdc.anapal[c+0].p.b = ((c&1)?0x0f:0);
		gdc.anapal[c+8].p.b = ((c&1)?0x0a:0);
		gdc.anapal[c+0].p.r = ((c&2)?0x0f:0);
		gdc.anapal[c+8].p.r = ((c&2)?0x0a:0);
		gdc.anapal[c+0].p.g = ((c&4)?0x0f:0);
		gdc.anapal[c+8].p.g = ((c&4)?0x0a:0);
	}
	gdc.anapal[8].p.b = 0x07;
	gdc.anapal[8].p.r = 0x07;
	gdc.anapal[8].p.g = 0x07;
	gdcs.palchange = GDCSCRN_REDRAW;
}

#if defined(SUPPORT_PC9821)
void gdc_analogext(BOOL extend) {
	
#if defined(SUPPORT_CRT31KHZ)
	if (extend) {
		gdc.analog |= (1 << GDCANALOG_256);
		vramop.operate |= (1 << VOPBIT_VGA);
#if defined(SUPPORT_IA32_HAXM)
		i386hax_vm_setmemoryarea(vramex + ((vramop.mio1[0] & 15) << 15), 0xA8000, 0x8000);
		i386hax_vm_setmemoryarea(vramex + ((vramop.mio1[2] & 15) << 15), 0xB0000, 0x8000);
#endif
	}
	else {
		gdc.analog &= ~(1 << (GDCANALOG_256));
		vramop.operate &= ~(1 << VOPBIT_VGA);
#if defined(SUPPORT_IA32_HAXM)
		i386hax_vm_removememoryarea(vramex + ((vramop.mio1[0] & 15) << 15), 0xA8000, 0x8000);
		i386hax_vm_removememoryarea(vramex + ((vramop.mio1[2] & 15) << 15), 0xB0000, 0x8000);
#endif
	}
	gdcs.palchange = GDCSCRN_REDRAW;
	gdcs.grphdisp |= GDCSCRN_EXT | GDCSCRN_ALLDRAW2;
	MEMM_VRAM(vramop.operate);
#endif
}
#endif


// --------------------------------------------------------------------------

void gdc_vectreset(GDCDATA item) {

	item->para[GDC_VECTW+1] = 0x00;
	item->para[GDC_VECTW+2] = 0x00;
	item->para[GDC_VECTW+3] = 0x08;
	item->para[GDC_VECTW+4] = 0x00;
	item->para[GDC_VECTW+5] = 0x08;
	item->para[GDC_VECTW+6] = 0x00;
	item->para[GDC_VECTW+7] = 0xff;
	item->para[GDC_VECTW+8] = 0xff;
	item->para[GDC_VECTW+9] = 0xff;
	item->para[GDC_VECTW+10] = 0xff;
}

static void vectdraw(void) {

	UINT32		csrw;
const GDCVECT	*vect;
	REG16		textw;
	REG8		ope;

	csrw = LOADINTELDWORD(gdc.s.para + GDC_CSRW);
	vect = (GDCVECT *)(gdc.s.para + GDC_VECTW);
	textw = LOADINTELWORD(gdc.s.para + GDC_TEXTW);
	ope = gdc.s.para[GDC_WRITE];

	if (vect->ope < 0x10 || (vect->ope & 0xf8) == 0x20 ||
		(vect->ope & 0xf8) == 0x40) {
		gdcsub_figd(vect);
		gdc_vectreset(&gdc.s);
		return;
	}
	/* Preserve the legacy handling of undocumented combinations. */
	if (!(vect->ope & 0x78)) {
		gdcsub_vectp(csrw, vect, textw, ope); // Single Dot Writing?
    }
	if (vect->ope & 0x08) {
		gdcsub_vectl(csrw, vect, textw, ope);
	}
	if (vect->ope & 0x10) {		// undocumented
		gdcsub_vectt(csrw, vect, textw, ope);
	}
	if (vect->ope & 0x20) {
		gdcsub_vectc(csrw, vect, textw, ope);
	}
	if (vect->ope & 0x40) {
		gdcsub_vectr(csrw, vect, textw, ope);
	}
	gdc_vectreset(&gdc.s);
}

static void textdraw(void) {

	UINT32		csrw;
const GDCVECT	*vect;
	REG16		textw;
	REG8		ope;

	csrw = LOADINTELDWORD(gdc.s.para + GDC_CSRW);
	vect = (GDCVECT *)(gdc.s.para + GDC_VECTW);
	textw = gdc.s.para[GDC_TEXTW + 7];
	textw = (textw << 8) + textw;
	ope = gdc.s.para[GDC_WRITE];
	
	if ((vect->ope & 0x78) == 0x10) {
		gdcsub_gchrd(vect);
		gdc_vectreset(&gdc.s);
		return;
	}
	if (!(vect->ope & 0x78)) {
		gdcsub_vectp(csrw, vect, textw, ope); // Single Dot Writing?
    }
	if (vect->ope & 0x08) {		// undocumented
		gdcsub_vectl(csrw, vect, textw, ope);
	}
	if (vect->ope & 0x10) {
		gdcsub_text(csrw, vect, gdc.s.para + GDC_TEXTW, ope);
	}
	if (vect->ope & 0x20) {		// undocumented
		gdcsub_vectc(csrw, vect, textw, ope);
	}
	if (vect->ope & 0x40) {		// undocumented
		gdcsub_vectr(csrw, vect, textw, ope);
	}
	gdc_vectreset(&gdc.s);
}

/* Enabling text also selects the attribute-coloured graphics
 * renderer in monochrome mode. A screen copy alone is not enough. */
static void gdc_text_output(int id, BOOL enable) {

	if ((id == GDCWORK_MASTER) && (gdc.mode1 & 2) &&
			(!!(gdcs.textdisp & GDCSCRN_ENABLE) != enable)) {
		gdcs.grphdisp |= GDCSCRN_ALLDRAW2;
		gdcs.palchange = GDCSCRN_REDRAW;
	}
}

void gdc_work(int id) {

	GDCDATA		item;
	UINT8		*dispflag;
	UINT		i;
	UINT8		data;

	item = (id == GDCWORK_MASTER)?&gdc.m:&gdc.s;
	dispflag = (id == GDCWORK_MASTER)?&gdcs.textdisp:&gdcs.grphdisp;

	for (i=0; i<item->cnt; i++) {
		data = (UINT8)item->fifo[i];
		if (item->fifo[i] & 0xff00) {
			item->cmd = data;
			item->paracb = 0;
			if (data == GDC_CMD_WMASK && id == GDCWORK_SLAVE && np2cfg.uPD72020) {
				item->ptr = GDC_WMASK;
				item->rcv = 3;
				item->snd = 0;
				continue;
			}
			if (id == GDCWORK_SLAVE && (data & 0xe7) == CMD_READ &&
					(data & 0x18) != 0x08) {
				item->ptr = GDC_TERMDATA;
				item->rcv = 0;
				item->snd = 0;
				gdcsub_prefetch();
				continue;
			}
			if ((data & 0xe4) == CMD_WRITE) {
				item->para[GDC_WRITE] = data;
				switch(data & 0x18) {
					case 0x00:
						item->rcv = 2;
						item->paracb = 1;
						break;

					case 0x10:
					case 0x18:
						item->rcv = 1;
						item->paracb = 1;
						break;

					default:
						item->rcv = 0;
						break;
				}
				item->ptr = GDC_CODE;
				item->snd = 0;
				continue;
			}
			switch(data) {
				case CMD_START_:
				case CMD_START:
				case CMD_SYNC_ON:
					gdc_text_output(id, 1);
					(*dispflag) |= GDCSCRN_ENABLE | GDCSCRN_ALLDRAW2;
					pcstat.screenupdate |= 2;
					break;

				case CMD_STOP_:
				case CMD_STOP:
				case CMD_SYNC_OFF:
					gdc_text_output(id, 0);
					(*dispflag) &= (~GDCSCRN_ENABLE);
//					(*dispflag) |= GDCSCRN_ALLDRAW2;
					pcstat.screenupdate |= 2;
					break;

				case CMD_VECTW:
					/* FIGS starts a fresh parameter list, even if the
					 * previous list was never followed by FIGD. */
					gdc_vectreset(item);
					break;

				case CMD_VECTE:
					if (id != GDCWORK_MASTER) {
						vectdraw();
					}
					break;

				case CMD_TEXTE:
					if (id != GDCWORK_MASTER) {
						textdraw();
					}
					break;
			}
			item->ptr = gdc_cmd[data].pos;
			item->rcv = gdc_cmd[data].outdatas;
			item->snd = gdc_cmd[data].indatas;
			if (item->snd) {
				switch(item->ptr) {
					case GDC_CSRR:
						item->para[GDC_CSRR+0] = item->para[GDC_CSRW+0];
						item->para[GDC_CSRR+1] = item->para[GDC_CSRW+1];
						item->para[GDC_CSRR+2] = item->para[GDC_CSRW+2] &
												GDC_EAD_HIGH(item->para);
						item->para[GDC_CSRR+3] = item->para[GDC_MASK+0];
						item->para[GDC_CSRR+4] = item->para[GDC_MASK+1];
						break;
				}
			}
		}
		else if (item->rcv) {
			/* The extra registers are outside the ordinary parameter
			 * table. Never use their offsets to index gdc_dirtyflag. */
			if (item->ptr >= GDC_WMASK && item->ptr <= GDC_WG) {
				if (item->ptr < GDC_WCONTROL) data ^= 0xff;
				item->para[item->ptr++] = data;
				item->rcv--;
				continue;
			}
			if (item->para[item->ptr] != data) {
				/* A steady cursor can change shape without moving.
				 * Invalidate its cell when either scan limit changes. */
				if (id == GDCWORK_MASTER && (item->para[GDC_CSRFORM] & 0x80) &&
						(item->ptr == GDC_CSRFORM + 1 || item->ptr == GDC_CSRFORM + 2)) {
					UINT mask = (item->ptr == GDC_CSRFORM + 1) ? 0x1f : 0xf8;
					UINT pos = LOADINTELWORD(item->para + GDC_CSRW);
					if (((item->para[item->ptr] ^ data) & mask) && pos < 0x1000) {
						tramupdate[pos] |= 1;
						(*dispflag) |= GDCSCRN_REDRAW;
					}
				}
				item->para[item->ptr] = data;
				(*dispflag) |= gdc_dirtyflag[id][item->ptr];
			}
			/* RESET and SYNC load PITCH from active words per line.
			 * Even a repeated AW replaces a later explicit PITCH.
			 * PH, where available, comes from parameter 5. */
			if (item->ptr == GDC_SYNC + 1) {
				UINT8 pitch = (UINT8)(data + 2);
				if (item->para[GDC_PITCH] != pitch) {
					item->para[GDC_PITCH] = pitch;
					(*dispflag) |= gdc_dirtyflag[id][GDC_PITCH];
				}
			}
			(item->ptr)++;
			(item->rcv)--;
			if (!item->rcv && item->cmd == CMD_CSRW) {
				/* Only the optional third byte loads the one-hot mask. */
				STOREINTELWORD(item->para + GDC_MASK, 1U << (data >> 4));
				if (GDC_EXTENDED(item->para)) {
					/* In extended graphics mode P4 carries WG. */
					item->ptr = GDC_WG;
					item->rcv = 1;
				}
			}
			if ((!(item->rcv)) && (id == GDCWORK_SLAVE) &&
				(((item->cmd) & 0xe4) == 0x20)) {
				gdcsub_write();
				/* WDAT accepts more groups until the next command. */
				item->ptr = GDC_CODE;
				item->rcv = (item->cmd & 0x10) ? 1 : 2;
			}
		}
	}
	item->cnt = 0;
}

// BIOSとかで弄った時にリセット
void gdc_forceready(int id) {

	GDCDATA	item;
	item = (id == GDCWORK_MASTER)?&gdc.m:&gdc.s;
	if (item->cnt) {
		gdc_work(id);
	}
	item->rcv = 0;
	item->snd = 0;
}


void gdc_updateclock(void) {

	UINT		tmp;
	UINT		cr;
	UINT		hfbs;
	UINT		vfbs;
	UINT		lf;
	UINT		x;
	UINT		y;
	UINT		cnt;
const GDCCLK	*clk;
	UINT32		hclock;

	cr = gdc.m.para[GDC_SYNC + 1] + 2;
	tmp = LOADINTELWORD(gdc.m.para + GDC_SYNC + 2);
	hfbs = tmp & 0x1f;									// HS
	hfbs += tmp >> 10;									// HFP
	vfbs = GDC_VLINES((tmp >> 5) & 0x1f, 32);							// VS
	hfbs += gdc.m.para[GDC_SYNC + 4] & 0x3f;			// HBP
	vfbs += GDC_VLINES(gdc.m.para[GDC_SYNC + 5] & 0x3f, 64);			// VFP
	tmp = LOADINTELWORD(gdc.m.para + GDC_SYNC + 6);
	lf = ((tmp - 1) & 0x3ff) + 1;
	vfbs += GDC_VLINES(tmp >> 10, 64);									// VBP

	hfbs += 3;
	x = cr + hfbs;
	if (!vfbs) {
		vfbs = 1;
	}
	y = lf + vfbs;
//	TRACEOUT(("h %d:%d / v %d:%d", cr, x, lf, y));

#if defined(SUPPORT_CRT31KHZ)
	if (gdc.display & (1 << GDCDISP_31)) {
		clk = gdcclk + 2;
	}
	else
#endif
	if (!(gdc.crt15khz & 2)) {							// 24.83±300Hz
		clk = gdcclk + 1;
	}
	else {												// 15.98±300Hz
		clk = gdcclk;
	}

	if (x < clk->minx) {
		cr = (clk->minx * cr) / x;
		x = clk->minx;
	}
	else if (x > clk->maxx) {
		cr = (clk->maxx * cr) / x;
		x = clk->maxx;
	}
	if (y < clk->miny) {
		lf = (clk->miny * lf) / y;
		y = clk->miny;
	}
	else if (y > clk->maxy) {
		lf = (clk->maxy * lf) / y;
		y = clk->maxy;
	}
	hclock = clk->clock / x;
	gdc.hclock = hclock;
	gdc.vclock = hclock * 10 / y;
	cnt = (pccore.baseclock * y) / hclock;
	cnt *= pccore.multiple;
	gdc.rasterclock = cnt / y;
	gdc.hsyncclock = (gdc.rasterclock * cr) / x;
	/* Rounding every line down would add the remainder of up to
	 * 400 divisions to the vertical blanking interval at low clocks. */
	gdc.dispclock = (UINT32)(((UINT64)cnt * lf + y - 1) / y);
	STOREINTELWORD(GDC_LINES, y);
	STOREINTELDWORD(GDC_HBLANK, (UINT64)cnt * (x - cr) / x);
	gdc.vsyncclock = cnt - gdc.dispclock;
	timing_setrate(y, hclock);
}

void gdc_restorekacmode(void) {

	UINT8	bit;

	bit = (((!np2cfg.uPD72020) && (gdc.mode1 & 0x20))?0x00:0xff);
	if (gdc.bitac != bit) {
		gdc.bitac = bit;
		gdcs.textdisp |= GDCSCRN_ALLDRAW2;
	}
}


/* RESET is decoded ahead of the FIFO. Keep programmed parameters
 * (except the 72020 extension) until the host supplies replacements.
 * The optional eight bytes use the same register layout as SYNC. */
static BOOL gdc_reset_command(int id, REG8 cmd) {

	GDCDATA item;
	UINT8 *dispflag;

	if (cmd != CMD_RESET &&
			(!np2cfg.uPD72020 || (cmd != 0x01 && cmd != 0x09))) {
		return FALSE;
	}
	if (id == GDCWORK_MASTER) {
		item = &gdc.m;
		dispflag = &gdcs.textdisp;
		gdc.m_drawing = 0;
	} else {
		item = &gdc.s;
		dispflag = &gdcs.grphdisp;
		gdc.s_drawing = 0;
		nevent_reset(NEVENT_GDCSLAVE);
		nevent_waitreset(NEVENT_GDCSLAVE);
	}
	item->cnt = 0;
	item->cmd = (UINT8)cmd;
	item->paracb = 0;
	item->ptr = GDC_SYNC;
	item->rcv = 8;
	item->snd = 0;
	ZeroMemory(item->para + GDC_WMASK, 4);
	/* RESET1/2 blank the display, RESET3 leaves it enabled. */
	gdc_text_output(id, cmd == 0x09);
	*dispflag &= ~GDCSCRN_ENABLE;
	if (cmd == 0x09) *dispflag |= GDCSCRN_ENABLE;
	*dispflag |= GDCSCRN_ALLDRAW2;
	pcstat.screenupdate |= 2;
	return TRUE;
}

/* The GDC has one 16-entry FIFO, shared between the two directions.
 * Keep the larger state buffer for compatibility. Service a full
 * batch before the next input instead of dropping a command. */
// ---- I/O master

static void IOOUTCALL gdc_o60(UINT port, REG8 dat) {

	if (gdc.m.cnt >= GDC_READ_FIFO) {
		gdc_work(GDCWORK_MASTER);
	}
	gdc.m.fifo[gdc.m.cnt++] = dat;
	(void)port;
}

static void IOOUTCALL gdc_o62(UINT port, REG8 dat) {
	
	if (gdc_reset_command(GDCWORK_MASTER, dat)) return;
	if (gdc.m.cnt >= GDC_READ_FIFO) {
		gdc_work(GDCWORK_MASTER);
	}
	gdc.m.fifo[gdc.m.cnt++] = 0x100 | dat;
	gdc_work(GDCWORK_MASTER);
	(void)port;
}

static void IOOUTCALL gdc_o64(UINT port, REG8 dat) {

	gdc.vsyncint = 1;
	(void)port;
	(void)dat;
}

static void IOOUTCALL gdc_o68(UINT port, REG8 dat) {

	REG8	bit;
	
	if (!(dat & 0xf0)) {
		bit = 1 << ((dat >> 1) & 7);
		/* Column width and vertical rule / semigraphics selection
		 * also affect text that was already in TRAM. */
		if ((bit & (0x01 | 0x04)) && (!!(gdc.mode1 & bit) != (dat & 1))) {
			gdcs.textdisp |= GDCSCRN_ALLDRAW;
		}
		if (dat & 1) {
			gdc.mode1 |= bit;
		}
		else {
			gdc.mode1 &= ~bit;
		}
		if (bit & (0x01 | 0x04 | 0x10)) {
			gdcs.grphdisp |= GDCSCRN_ALLDRAW2;
		}
		else if (bit == 0x02) {
			gdcs.grphdisp |= GDCSCRN_ALLDRAW2;
			gdcs.palchange = GDCSCRN_REDRAW;
		}
		else if (bit == 0x08) {
			gdcs.textdisp |= GDCSCRN_ALLDRAW2;
		}
		else if (bit == 0x20) {
			gdc_restorekacmode();
		}
		else if (bit == 0x80) {
			pcstat.screenupdate |= 2;
		}
		gdcs.msw_accessable = gdc.mode1 & 0x40;
	}
	(void)port;
}

static void IOOUTCALL gdc_o6a(UINT port, REG8 dat) {

	REG8	bit;

	if (!(dat & 0xf8)) {
		bit = (dat >> 1) & 3;
		dat &= 1;
		if (bit == 2) {
			/* 04h and 05h cannot change even the latch while
			 * locked. Compare the actual route separately: an
			 * older saved state can have a stale mode bit. */
			if (!(gdc.mode2 & 8) || grcg.chip != 3) {
				return;
			}
			if (((vramop.operate >> VOPBIT_EGC) ^ dat) & 1) {
				vramop.operate ^= 1 << VOPBIT_EGC;
				MEMM_VRAM(vramop.operate);
			}
		}
		if (!(((gdc.mode2 >> bit) ^ dat) & 1)) {
			return;
		}
		gdc.mode2 ^= (1 << bit);
		if (bit == 0 && (gdc.display & (1 << GDCDISP_ANALOG))) {
			gdc.analog &= ~(1 << GDCANALOG_16);
			gdc.analog |= (dat << GDCANALOG_16);
			gdcs.palchange = GDCSCRN_REDRAW;
			vramop.operate &= ~(1 << VOPBIT_ANALOG);
			vramop.operate |= dat << VOPBIT_ANALOG;
			MEMM_VRAM(vramop.operate);
		}
		gdcs.mode2 = gdc.mode2;
	}
	else {
		switch(dat) {
#if defined(SUPPORT_PC9821)
#if defined(SUPPORT_CRT31KHZ)
			case 0x20:
				if (gdc.mode2 & 0x08) {
					gdc_analogext(FALSE);
				}
				break;

			case 0x21:
				if (gdc.mode2 & 0x08) {
					gdc_analogext(TRUE);
				}
				break;
			case 0x68:
				gdc.analog &= ~(1 << GDCANALOG_256E);
				break;

			case 0x69:
				gdc.analog |= (1 << GDCANALOG_256E);
				break;
#endif
#endif
			case 0x40:
			case 0x80:					// EPSON?
				gdc.display &= ~(1 << GDCDISP_PLAZMA);
				gdcs.textdisp |= GDCSCRN_EXT;
				break;

			case 0x41:
			case 0x81:					// EPSON?
				gdc.display |= (1 << GDCDISP_PLAZMA);
				gdcs.textdisp |= GDCSCRN_EXT;
				break;

			case 0x82:
				gdc.clock &= ~1;
				gdcs.grphdisp |= GDCSCRN_EXT;
				break;

			case 0x83:
				gdc.clock |= 1;
				gdcs.grphdisp |= GDCSCRN_EXT;
				break;

			case 0x84:
				gdc.clock &= ~2;
				gdcs.grphdisp |= GDCSCRN_EXT;
				break;

			case 0x85:
				gdc.clock |= 2;
				gdcs.grphdisp |= GDCSCRN_EXT;
				break;
		}
	}
	(void)port;
}

static void IOOUTCALL gdc_o6e(UINT port, REG8 dat) {

	switch(dat) {
		case 0:
			gdc.crt15khz &= ~1;
			gdcs.textdisp |= GDCSCRN_ALLDRAW2;
			break;

		case 1:
			gdc.crt15khz |= 1;
			gdcs.textdisp |= GDCSCRN_ALLDRAW2;
			break;
	}
	(void)port;
}

/* The callback and a port read crossing the end of active display
 * must round the same two positions, even with a zero front porch.
 * Do not latch anything until the callback runs. */
void gdc_sync_edges(UINT32 *start, UINT32 *end) {

	UINT fp, pulse, bp, lines;
	UINT32 blank = gdc.vsyncclock;

	fp = gdc.m.para[GDC_SYNC + 5] & 63;
	pulse = (LOADINTELWORD(gdc.m.para + GDC_SYNC + 2) >> 5) & 31;
	bp = LOADINTELWORD(gdc.m.para + GDC_SYNC + 6) >> 10;
	fp = GDC_VLINES(fp, 64);
	pulse = GDC_VLINES(pulse, 32);
	bp = GDC_VLINES(bp, 64);
	lines = fp + pulse + bp;
	*start = lines ? (UINT32)((UINT64)blank * fp / lines) : 0;
	*end = lines ? (UINT32)((UINT64)blank * (fp + pulse) / lines) : blank;
}

static REG8 gdc_blank_status(SINT32 remain, const UINT8 *para) {
	UINT32 lines, period;
	SINT64 tail = remain;
	UINT64 pos;
	BOOL vertical = np2cfg.uPD72020 && (para[GDC_SYNC + 5] & 0x80);

	if (vertical && remain > 0)
		return (GDC_PHASE != GDC_ACTIVE || gdc.vsync) ? 0x40 : 0;
	/* Keep the signed offset until the end of the current frame. An
	 * IN can cross a pending event without crossing the frame end. */
	if (GDC_PHASE == GDC_ACTIVE) {
		tail += gdc.vsyncclock;
	} else if (GDC_PHASE == GDC_FRONT) {
		tail += (SINT64)LOADINTELDWORD(GDC_WIDTH) + LOADINTELDWORD(GDC_TRAIL);
	} else if (GDC_PHASE == GDC_PULSE) {
		tail += LOADINTELDWORD(GDC_TRAIL);
	}
	if (tail <= 0) return 0;
	if (vertical) return 0x40;
	if (!gdc.rasterclock) return 0;
	lines = LOADINTELWORD(GDC_LINES);
	period = gdc.dispclock + gdc.vsyncclock;
	if (!lines || !period) {
		/* State saved before the fractional line timing was added. */
		UINT32 r = remain > 0 ? (UINT32)remain % gdc.rasterclock : 0;
		return r && r + gdc.hsyncclock <= gdc.rasterclock ? 0x40 : 0;
	}
	pos = ((UINT64)tail * lines) % period;
	return pos && pos <= LOADINTELDWORD(GDC_HBLANK) ? 0x40 : 0;
}

static REG8 gdc_raster_status(SINT32 remain, const UINT8 *para) {
	REG8 pulse = gdc.vsync;

	if (remain <= 0) {
		/* -1 also means no frame event, e.g. between two frames. */
		if (remain == -1 && !nevent_iswork(NEVENT_FLAMES)) {
			if (np2cfg.uPD72020 && (para[GDC_SYNC + 5] & 0x80) &&
					(GDC_PHASE != GDC_ACTIVE || pulse)) pulse |= 0x40;
			return pulse;
		}
#ifdef TURE_SYNC
		/* Read the new phase at the event clock itself, just as
		 * after dispatch. IRQ2 and the FIFO still belong to the event. */
		if (GDC_PHASE == GDC_FRONT)
			pulse = (UINT32)(-(SINT64)remain) < LOADINTELDWORD(GDC_WIDTH) ? 0x20 : 0;
		else if (GDC_PHASE == GDC_PULSE)
			pulse = 0;
		else if (GDC_PHASE == GDC_ACTIVE) {
			UINT32 start, end, late = (UINT32)(-(SINT64)remain);
			gdc_sync_edges(&start, &end);
			pulse = late >= start && late < end ? 0x20 : 0;
		}
#endif
	}
	return pulse | gdc_blank_status(remain, para);
}

static REG8 IOINPCALL gdc_i60(UINT port) {

	REG8	ret;
	SINT32	remain;

	remain = nevent_getremain(NEVENT_FLAMES);
	ret = 0x80 | gdc_raster_status(remain, gdc.m.para);
	if (gdc.m.snd) {
		ret |= 0x01;
	}
	if (gdc.m.cnt >= GDC_READ_FIFO) {
		ret |= 0x02;
	}
	if (!gdc.m.cnt) {
		if (!gdc.m.snd) ret |= 0x04;
	}
	else {
		gdc_work(GDCWORK_MASTER);
	}
#ifdef SEARCH_SYNC		// ToDo: フェッチキューを参照するように…
	if ((CPU_INPADRS) && (CPU_REMCLOCK >= 5)) {
		UINT32 addr;
		UINT16 jadr;
		UINT16 memv;
		addr = CPU_INPADRS;
		jadr = 0xfa74;
		memv = MEML_READ16(addr);
		while((memv == 0x00eb) || (memv == 0x5fe6)) {
			jadr -= 0x200;
			addr += 2;
			memv = MEML_READ16(addr);
		}
		if ((memv == 0x20a8) || (memv == 0x2024)) {
			memv = MEML_READ16(addr + 2);
			if (memv == jadr) {					// je
				if (!gdc.vsync) {
					CPU_REMCLOCK = -1;
				}
			}
			else if (memv == (jadr + 1)) {		// jne
				if (gdc.vsync) {
					CPU_REMCLOCK = -1;
				}
			}
		}
	}
#endif
	(void)port;
	return(ret);
}

static REG8 IOINPCALL gdc_i62(UINT port) {

	if (gdc.m.snd) {
		gdc.m.snd--;
		return(gdc.m.para[gdc.m.ptr++]);
	}
	(void)port;
	return(0xff);
}

static REG8 IOINPCALL gdc_i68(UINT port) {

	(void)port;
	return(gdc.mode1);
}

static REG8 IOINPCALL gdc_i6a(UINT port) {

	(void)port;
	return(gdc.mode2);
}


// ---- I/O slave

static void IOOUTCALL gdc_oa0(UINT port, REG8 dat) {

	if (gdc.s.cnt >= GDC_READ_FIFO) {
		gdc_work(GDCWORK_SLAVE);
	}
	gdc.s.fifo[gdc.s.cnt++] = dat;
//	TRACEOUT(("GDC-B %.2x [%.4x:%.4x]", dat, CPU_CS, CPU_IP));
	if (gdc.s.paracb) {
		gdc_work(GDCWORK_SLAVE);
	}
	(void)port;
}

static void IOOUTCALL gdc_oa2(UINT port, REG8 dat) {
	
	if (gdc_reset_command(GDCWORK_SLAVE, dat)) return;
	if (gdc.s.cnt >= GDC_READ_FIFO) {
		gdc_work(GDCWORK_SLAVE);
	}
	gdc.s.fifo[gdc.s.cnt++] = 0x100 | dat;
//	TRACEOUT(("GDC-A %.2x", dat));
	gdc_work(GDCWORK_SLAVE);
	(void)port;
}

static void IOOUTCALL gdc_oa4(UINT port, REG8 dat) {

	if ((gdcs.disp ^ dat) & 1) {
		gdcs.disp = dat & 1;
		pcstat.screenupdate |= 2;
	}
	(void)port;
}

static void IOOUTCALL gdc_oa6(UINT port, REG8 dat) {

	dat = dat & 1;
	if (gdcs.access != dat) {
		gdcs.access = (UINT8)dat;
		vramop.operate &= ~(1 << VOPBIT_ACCESS);
		vramop.operate |= dat << VOPBIT_ACCESS;
		MEMM_VRAM(vramop.operate);
	}
	(void)port;
}

static REG8 IOINPCALL gdc_ia0(UINT port) {

	REG8	ret;
	SINT32	remain;

	remain = nevent_getremain(NEVENT_FLAMES);
	ret = 0x80 | gdc_raster_status(remain, gdc.s.para) | gdc.s_drawing;
	if (gdc.s.snd) {
		ret |= 0x01;
	}
	if (gdc.s.cnt >= GDC_READ_FIFO || gdc.s.snd == GDC_READ_FIFO) {
		ret |= 0x02;
	}
	if (!gdc.s.cnt) {
		if (!gdc.s.snd) ret |= 0x04;
	}
	else {
		gdc_work(GDCWORK_SLAVE);
	}
#ifdef SEARCH_SYNC
	if ((CPU_INPADRS) && (CPU_REMCLOCK >= 5)) {
		UINT32 addr;
		UINT16 jadr;
		UINT16 memv;
		addr = CPU_INPADRS;
		jadr = 0xfa74;
		memv = MEML_READ16(addr);
		while((memv == 0x00eb) || (memv == 0x5fe6)) {
			jadr -= 0x200;
			addr += 2;
			memv = MEML_READ16(addr);
		}
		if ((memv == 0x20a8) || (memv == 0x2024)) {
			memv = MEML_READ16(addr + 2);
			if (memv == jadr) {					// je
				if (!gdc.vsync) {
					CPU_REMCLOCK = -1;
				}
			}
			else if (memv == (jadr + 1)) {		// jne
				if (gdc.vsync) {
					CPU_REMCLOCK = -1;
				}
			}
		}
	}
#endif
	(void)port;
	return(ret);
}

#if defined(CPUCORE_IA32) && defined(__aarch64__) && defined(__clang__)
extern UINT iocore_poll_clock(UINT port, IOINP handler);

/* A read of an empty command FIFO has no side effects. Bit 5 is stable
 * only up to the frame event (including the TURE_SYNC correction).
 * Return whole taken iterations, in clocks. Leave at least one clock
 * for the next real IN, which must sample all bits at the proper time. */
UINT gdc_vsync_cycles(UINT port, UINT waiting, UINT clocks)
{
	UINT bus;
	SINT32 window;
	if ((gdc.vsync & 0x20) != waiting || !gdc.rasterclock)
		return 0;
	if (port == 0xa0) {
		if (gdc.s.cnt || (gdc.s_drawing & 0x20)) return 0;
		bus = iocore_poll_clock(port, gdc_ia0);
	} else {
		if (port != 0x60 || gdc.m.cnt) return 0;
		bus = iocore_poll_clock(port, gdc_i60);
	}
	if (!bus || bus > 0xffff) return 0;
	window = nevent_getremain(NEVENT_FLAMES);
	if (window >= CPU_REMCLOCK) window = CPU_REMCLOCK - 1;
	if (window <= 0) return 0;
	clocks += bus;
	return (UINT)window / clocks * clocks;
}
#endif

static REG8 IOINPCALL gdc_ia2(UINT port) {

	if (gdc.s.snd) {
		REG8 value = gdc.s.para[gdc.s.ptr++];
		gdc.s.snd--;
		if ((gdc.s.cmd & 0xe7) == CMD_READ) {
			if (gdc.s.ptr == GDC_TERMDATA + GDC_READ_FIFO) {
				gdc.s.ptr = GDC_TERMDATA;
			}
			gdcsub_prefetch();
		}
		return(value);
	}
	(void)port;
	return(0xff);
}

static REG8 IOINPCALL gdc_ia4(UINT port) {

	(void)port;
	return(gdcs.disp);
}

static REG8 IOINPCALL gdc_ia6(UINT port) {

	(void)port;
	return(gdcs.access);
}


// ---- I/O palette

static void IOOUTCALL gdc_oa8(UINT port, REG8 dat) {

	if (gdc.analog & ((1 << GDCANALOG_256) + (1 << GDCANALOG_16))) {
		gdc.palnum = dat;
	}
	else {
		gdc_setdegpalpack(3, dat);
	}
	(void)port;
}

static void IOOUTCALL gdc_oaa(UINT port, REG8 dat) {

#if defined(SUPPORT_PC9821)
	if (gdc.analog & (1 << GDCANALOG_256)) {
		gdcs.palchange = GDCSCRN_REDRAW;
		gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 0] = dat;
	}
	else
#endif
	if (gdc.analog & (1 << GDCANALOG_16)) {
#if defined(SUPPORT_PC9821)
		gdc.anareg[(gdc.palnum * 3) + 0] = dat;
#endif
		gdc_setanalogpal(gdc.palnum & 15, offsetof(RGB32, p.g), dat);
	}
	else {
		gdc_setdegpalpack(1, dat);
	}
	(void)port;
}

static void IOOUTCALL gdc_oac(UINT port, REG8 dat) {

#if defined(SUPPORT_PC9821)
	if (gdc.analog & (1 << GDCANALOG_256)) {
		gdcs.palchange = GDCSCRN_REDRAW;
		gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 1] = dat;
	}
	else
#endif
	if (gdc.analog & (1 << GDCANALOG_16)) {
#if defined(SUPPORT_PC9821)
		gdc.anareg[(gdc.palnum * 3) + 1] = dat;
#endif
		gdc_setanalogpal(gdc.palnum & 15, offsetof(RGB32, p.r), dat);
	}
	else {
		gdc_setdegpalpack(2, dat);
	}
	(void)port;
}

static void IOOUTCALL gdc_oae(UINT port, REG8 dat) {

#if defined(SUPPORT_PC9821)
	if (gdc.analog & (1 << GDCANALOG_256)) {
		gdcs.palchange = GDCSCRN_REDRAW;
		gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 2] = dat;
	}
	else
#endif
	if (gdc.analog & (1 << GDCANALOG_16)) {
#if defined(SUPPORT_PC9821)
		gdc.anareg[(gdc.palnum * 3) + 2] = dat;
#endif
		gdc_setanalogpal(gdc.palnum & 15, offsetof(RGB32, p.b), dat);
	}
	else {
		gdc_setdegpalpack(0, dat);
	}
	(void)port;
}

#if defined(SUPPORT_PC9821)
static REG8 IOINPCALL gdc_ia8(UINT port) {

	if (gdc.analog & ((1 << GDCANALOG_256) + (1 << GDCANALOG_16))) {
		return(gdc.palnum);
	}
	(void)port;
	return(gdc.degpal[3]);
}

static REG8 IOINPCALL gdc_iaa(UINT port) {

	if (gdc.analog & (1 << GDCANALOG_256)) {
		return(gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 0]);
	}
	if (gdc.analog & (1 << GDCANALOG_16)) {
		return(gdc.anareg[(gdc.palnum * 3) + 0]);
	}
	(void)port;
	return(gdc.degpal[1]);
}

static REG8 IOINPCALL gdc_iac(UINT port) {

	if (gdc.analog & (1 << GDCANALOG_256)) {
		return(gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 1]);
	}
	if (gdc.analog & (1 << GDCANALOG_16)) {
		return(gdc.anareg[(gdc.palnum * 3) + 1]);
	}
	(void)port;
	return(gdc.degpal[2]);
}

static REG8 IOINPCALL gdc_iae(UINT port) {

	if (gdc.analog & (1 << GDCANALOG_256)) {
		return(gdc.anareg[(16 * 3) + (gdc.palnum * 4) + 2]);
	}
	if (gdc.analog & (1 << GDCANALOG_16)) {
		return(gdc.anareg[(gdc.palnum * 3) + 2]);
	}
	(void)port;
	return(gdc.degpal[0]);
}
#endif


// ---- extend

#if defined(SUPPORT_PC9821)
static void IOOUTCALL gdc_o9a0(UINT port, REG8 dat) {

	gdc.ff2 = dat;
	(void)port;
}

static REG8 IOINPCALL gdc_i9a0(UINT port) {

	REG8	ret;

	ret = 0;
	switch(gdc.ff2) {
		case 0x00:
			ret = 0xff;
			break;

		case 0x01:
			ret = (gdc.mode1 >> 1) & 1;
			break;

		case 0x02:
			ret = (gdc.mode1 >> 4) & 1;
			break;

		case 0x03:
			ret = (gdc.mode1 >> 7) & 1;
			break;

		case 0x04:
			ret = (gdc.mode2 >> 0) & 1;
			break;

		case 0x05:
			ret = (gdc.display >> GDCDISP_PLAZMA) & 1;
			break;

		case 0x07:
			ret = (vramop.operate >> VOPBIT_EGC) & 1;
			break;

		case 0x08:
			ret = (gdc.mode2 >> 3) & 1;
			break;

		case 0x09:
			ret = (gdc.clock >> 0) & 1;
			break;

		case 0x0a:
			ret = (gdc.analog >> GDCANALOG_256) & 1;
			break;

		case 0x0b:
			ret = 1;
			break;

		case 0x0d:
			ret = (gdc.analog >> GDCANALOG_256E) & 1;
			break;
	}
	ret |= (gdc.clock & 2);
	(void)port;
	return(ret);
}
#endif

#if defined(SUPPORT_CRT31KHZ)
static void IOOUTCALL gdc_o9a8(UINT port, REG8 dat) {

	if ((gdc.display ^ (dat << GDCDISP_31)) & (1 << GDCDISP_31)) {
		gdc.display ^= (1 << GDCDISP_31);
		gdcs.textdisp |= GDCSCRN_EXT;
	}
	(void)port;
}

static REG8 IOINPCALL gdc_i9a8(UINT port) {

	(void)port;
	return((gdc.display >> GDCDISP_31) & 1);
}
#endif


// ---- I/F

static const IOOUT gdco60[8] = {
					gdc_o60,	gdc_o62,	gdc_o64,	NULL,
					gdc_o68,	gdc_o6a,	NULL,		gdc_o6e};

static const IOOUT gdcoa0[8] = {
					gdc_oa0,	gdc_oa2,	gdc_oa4,	gdc_oa6,
					gdc_oa8,	gdc_oaa,	gdc_oac,	gdc_oae};

static const IOINP gdci60[8] = {
					gdc_i60,	gdc_i62,	NULL,		NULL,
					gdc_i68,	gdc_i6a,	NULL,		NULL};

#if defined(SUPPORT_PC9821)
static const IOINP gdcia0[8] = {
					gdc_ia0,	gdc_ia2,	gdc_ia4,	gdc_ia6,
					gdc_ia8,	gdc_iaa,	gdc_iac,	gdc_iae};
#else
static const IOINP gdcia0[8] = {
					gdc_ia0,	gdc_ia2,	gdc_ia4,	gdc_ia6,
					NULL,		NULL,		NULL,		NULL};
#endif


void gdc_biosreset(void) {

#if defined(SUPPORT_PC9821)
	UINT	i;
	UINT	j;
	UINT8	tmp;
	UINT8	*pal;
#endif

	if (!(pccore.dipsw[0] & 0x01)) {
		gdc.mode1 = 0x98;
		gdc.m.para[GDC_CSRFORM + 0] = 0x0f;
		gdc.m.para[GDC_CSRFORM + 1] = 0xc0;
		gdc.m.para[GDC_CSRFORM + 2] = 0x7b;
		CopyMemory(gdc.m.para + GDC_SYNC, defsyncm24, 8);
		gdc.s.para[GDC_CSRFORM + 0] = 1;
		CopyMemory(gdc.s.para + GDC_SYNC, defsyncs24, 8);
	}
	else {
		gdc.crt15khz = 3;
		gdc.mode1 = 0x80;
		gdc.m.para[GDC_CSRFORM + 0] = 0x07;
		gdc.m.para[GDC_CSRFORM + 1] = 0xc0;
		gdc.m.para[GDC_CSRFORM + 2] = 0x3b;
		CopyMemory(gdc.m.para + GDC_SYNC, defsyncm15, 8);
		CopyMemory(gdc.s.para + GDC_SYNC, defsyncs15, 8);
	}
	if (pccore.dipsw[0] & 0x80) {
		gdc.s.para[GDC_SYNC] = 0x16;
	}
	gdc_vectreset(&gdc.m);
	gdc_vectreset(&gdc.s);

	gdc.clock = 0;
	gdc.m.para[GDC_PITCH] = 80;
	gdc.s.para[GDC_PITCH] = 40;

	gdc.bitac = 0xff;

	// vram bank
	gdcs.disp = 0;
	gdcs.access = 0;
	gdc.analog &= ~(1 << GDCANALOG_16);
	gdcs.palchange = GDCSCRN_REDRAW;

	gdc.mode2 &= ~(1 << 0);
	gdc.mode2 &= ~(1 << 2);
	gdc.mode2 &= ~(1 << 3);
	gdcs.mode2 = gdc.mode2;

	vramop.operate &= ~(1 << VOPBIT_ACCESS);
	vramop.operate &= ~(1 << VOPBIT_EGC);
	vramop.operate &= ~(1 << VOPBIT_ANALOG);
#if defined(SUPPORT_PC9821)
	gdc.analog &= ~(1 << (GDCANALOG_256));
	vramop.operate &= ~(1 << VOPBIT_VGA);
#endif
	MEMM_VRAM(vramop.operate);

	// palette
	CopyMemory(gdc.degpal, defdegpal, 4);
	if (gdc.display & (1 << GDCDISP_ANALOG)) {
		gdc_setanalogpalall(defanapal);
	}
#if defined(SUPPORT_PC9821)
	pal = gdc.anareg + (16 * 3);
	for (i=0; i<256; i+=8) {
		tmp = (UINT8)((i)?(i - 4):0);
		pal[0] = tmp;
		pal[1] = tmp;
		pal[2] = tmp;
		pal += 4;
		for (j=1; j<8; j++) {
			pal[0] = (UINT8)((i + 7) * ((j >> 2) & 1));
			pal[1] = (UINT8)((i + 7) * ((j >> 1) & 1));
			pal[2] = (UINT8)((i + 7) * ((j >> 0) & 1));
			pal += 4;
		}
	}
#endif
	gdcs.textdisp = GDCSCRN_ALLDRAW2 | GDCSCRN_EXT;
	gdcs.grphdisp = GDCSCRN_ALLDRAW2 | GDCSCRN_EXT;
	gdcs.palchange = GDCSCRN_REDRAW;
	pcstat.screenupdate |= 2;
}

void gdc_reset(const NP2CFG *pConfig) {

	ZeroMemory(&gdc, sizeof(gdc));
	ZeroMemory(&gdcs, sizeof(gdcs));

#if !defined(SUPPORT_PC9821)
	if (pConfig->color16 & 1)
#endif
	{
		gdc.display |= (1 << GDCDISP_ANALOG);
	}
	if (!(pccore.dipsw[0] & 0x04)) {			// dipsw1-3 on
		gdc.display |= (1 << GDCDISP_PLAZMA2);
	}
	gdc_biosreset();

	(void)pConfig;
}

/* The SYNC registers can already describe the next frame. At bind,
 * prefer the running counters if they match a complete timing that
 * gdc_updateclock could have produced. A reset or an older save
 * without fractional raster counters still needs gdc_updateclock. */
static BOOL gdc_resumeclock(void) {

	UINT lines = LOADINTELWORD(GDC_LINES);
	UINT32 hz = gdc.hclock;
	UINT32 blank = LOADINTELDWORD(GDC_HBLANK);
	UINT i;

	if (!hz || !lines) return FALSE;
	for (i = 0; i < NELEMENTS(gdcclk); i++) {
		const GDCCLK *clk = gdcclk + i;
		UINT x = clk->clock / hz;
		UINT lf, hb;
		UINT64 cnt;

		if (x < clk->minx || x > clk->maxx || clk->clock / x != hz ||
				lines < clk->miny || lines > clk->maxy) continue;
		cnt = (UINT64)pccore.baseclock * lines / hz * pccore.multiple;
		if (cnt < lines || cnt > 0x7fffffff || !gdc.dispclock ||
				!gdc.vsyncclock || blank >= cnt ||
				cnt != (UINT64)gdc.dispclock + gdc.vsyncclock ||
				gdc.rasterclock != cnt / lines ||
				gdc.vclock != hz * 10 / lines) return FALSE;

		/* Recover whole visible lines and blank characters, undoing
		 * the round-up and round-down respectively, then verify both. */
		lf = (UINT)((UINT64)gdc.dispclock * lines / cnt);
		hb = (UINT)(((UINT64)blank * x + cnt - 1) / cnt);
		if (!hb || gdc.dispclock != (cnt * lf + lines - 1) / lines ||
				blank != cnt * hb / x ||
				gdc.hsyncclock != (gdc.rasterclock * (x - hb)) / x) return FALSE;
		timing_setrate(lines, hz);
		return TRUE;
	}
	return FALSE;
}

void gdc_bind(void) {

	if (!gdc_resumeclock()) {
		gdc_updateclock();
	}
#if defined(SUPPORT_PC9821)
	iocore_attachout(0x09a0, gdc_o9a0);
	iocore_attachinp(0x09a0, gdc_i9a0);
#endif
#if defined(SUPPORT_CRT31KHZ)
	iocore_attachout(0x09a8, gdc_o9a8);
	iocore_attachinp(0x09a8, gdc_i9a8);
#endif
	iocore_attachsysoutex(0x0060, 0x0cf1, gdco60, 8);
	iocore_attachsysinpex(0x0060, 0x0cf1, gdci60, 8);
	iocore_attachsysoutex(0x00a0, 0x0cf1, gdcoa0, 8);
	iocore_attachsysinpex(0x00a0, 0x0cf1, gdcia0, 8);
}

