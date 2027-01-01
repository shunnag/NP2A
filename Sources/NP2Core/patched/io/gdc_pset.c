#include	<compiler.h>
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<mem/memegc.h>
#include	<io/gdc_sub.h>
#include	<io/gdc_pset.h>
#include	<vram/vram.h>


static void MEMCALL _nop(GDCPSET pset, UINT addr, UINT bit) {

	(void)pset;
	(void)addr;
	(void)bit;
}

static void MEMCALL _replace0(GDCPSET pset, UINT addr, UINT bit) {

	vramupdate[addr] |= pset->update.b[0];
	pset->base.ptr[addr] &= ~(0x80 >> bit);
}

static void MEMCALL _replace1(GDCPSET pset, UINT addr, UINT bit) {

	vramupdate[addr] |= pset->update.b[0];
	pset->base.ptr[addr] |= (0x80 >> bit);
}

static void MEMCALL _complemnt(GDCPSET pset, UINT addr, UINT bit) {

	vramupdate[addr] |= pset->update.b[0];
	pset->base.ptr[addr] ^= (0x80 >> bit);
}

static void MEMCALL _clear(GDCPSET pset, UINT addr, UINT bit) {

	vramupdate[addr] |= pset->update.b[0];
	pset->base.ptr[addr] &= ~(0x80 >> bit);
}

static void MEMCALL _set(GDCPSET pset, UINT addr, UINT bit) {

	vramupdate[addr] |= pset->update.b[0];
	pset->base.ptr[addr] |= (0x80 >> bit);
}


/* On EGC boards a GDC write reaches the charger as one bus word.
 * The controller reads zero before modifying that word. The plane
 * inhibit bits run B, R, G, I, unlike the order of EAD bits 15:14. */
void gdcsub_charge(UINT addr, UINT16 data) {

	UINT8 *page;
	UINT8 *p;
	UINT8 dirty;
	UINT i;
	UINT16 bits;
	UINT16 old;

	if (vramop.operate & (1 << VOPBIT_EGC)) {
		egc_writeword(addr, data);
		return;
	}
	bits = (grcg.gdcwithgrcg & 4) ? data : 0xffff;
	if (!bits || (grcg.modereg & 15) == 15) {
		return;
	}
	page = mem + (gdcs.access ? VRAM_STEP : 0) + addr;
	dirty = gdcs.access ? 2 : 1;
	gdcs.grphdisp |= dirty;
	vramupdate[addr] |= dirty;
	vramupdate[addr + 1] |= dirty;
	for (i = 0; i < 4; i++) {
		if (!(grcg.modereg & (1U << i))) {
			p = page + gdcplaneseg[(i + 1) & 3];
			old = LOADINTELWORD(p);
			old = (old & ~bits) | (grcg.tile[i].w & bits);
			STOREINTELWORD(p, old);
		}
	}
}

static void MEMCALL withzero(GDCPSET pset, UINT addr, UINT bit) {

	(void)pset;
	(void)bit;
	gdcsub_charge(addr & ~1U, 0);
}

static void MEMCALL withcharger(GDCPSET pset, UINT addr, UINT bit) {

	UINT16 data;

	(void)pset;
	data = (UINT16)((0x80U >> bit) << ((addr & 1) << 3));
	gdcsub_charge(addr & ~1U, data);
}

static const GDCPFN psettbl[4][2] = {
				{_replace0,	_replace1},
				{_nop,		_complemnt},
				{_nop,		_clear},
				{_nop,		_set}};


// ----

void MEMCALL gdcpset_prepare(GDCPSET pset, UINT32 csrw, REG16 pat, REG8 op) {

	UINT8	*base;
	UINT8	update;

	op &= 3;
	if (grcg.gdcwithgrcg & 8) {
		pset->func[0] = withzero;
		pset->func[1] = (op == GDCOPE_CLEAR) ? withzero : withcharger;
	}
	else {
		base = mem;
		update = 1;
		if (gdcs.access) {
			base += VRAM_STEP;
			update = 2;
		}
		pset->func[0] = psettbl[op][0];
		pset->func[1] = psettbl[op][1];
		pset->base.ptr = base + gdcplaneseg[(csrw >> 14) & 3];
		gdcs.grphdisp |= update;
		pset->update.b[0] = update;
		pset->update.b[1] = update;
	}
	pset->pattern = pat;
	pset->x = (UINT16)((((csrw & 0x3fff) % 40) << 4) + ((csrw >> 20) & 0x0f));
	pset->y = (UINT16)((csrw & 0x3fff) / 40);
	pset->dots = 0;
}

void MEMCALL gdcpset(GDCPSET pset, REG16 x, REG16 y) {

	UINT	dot;

	dot = pset->pattern & 1;
	pset->pattern = (pset->pattern >> 1) + (dot << 15);
	pset->dots++;
	x = LOW16(x);
	y = LOW16(y);
	if (y > 409) {
		return;
	}
	else if (y == 409) {
		if (x >= 384) {
			return;
		}
	}
	else {
		if (x >= 640) {
			return;
		}
	}
	/* WMASK suppresses the write, not the pattern or drawing step. */
	if (np2cfg.uPD72020 &&
		(gdc.s.para[GDC_WMASK + ((x >> 3) & 1)] & (1U << (x & 7)))) {
		return;
	}
	(*pset->func[dot])(pset, (y * 80) + (x >> 3), x & 7);
}

