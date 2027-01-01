#include	<compiler.h>
#if !defined(DISABLE_MATH_H)
#include	<math.h>
#endif
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<io/gdc_sub.h>
#include	<io/gdc_pset.h>
#include	<vram/vram.h>


enum {
	RT_MULBIT		= 15,
	RT_TABLEBIT		= 12,
	RT_TABLEMAX		= (1 << RT_TABLEBIT)
};

static	UINT16	gdc_rt[RT_TABLEMAX+1];

typedef struct {
	SINT16	x;
	SINT16	y;
	SINT16	x2;
	SINT16	y2;
} VECTDIR;

const UINT32 gdcplaneseg[4] = {VRAM_E, VRAM_B, VRAM_R, VRAM_G};

static const VECTDIR vectdir[16] = {
					{ 0, 1, 1, 0}, { 1, 1, 1,-1},
					{ 1, 0, 0,-1}, { 1,-1,-1,-1},
					{ 0,-1,-1, 0}, {-1,-1,-1, 1},
					{-1, 0, 0, 1}, {-1, 1, 1, 1},

					{ 0, 1, 1, 1}, { 1, 1, 1, 0},		// SL
					{ 1, 0, 1,-1}, { 1,-1, 0,-1},
					{ 0,-1,-1,-1}, {-1,-1,-1, 0},
					{-1, 0,-1, 1}, {-1, 1, 0, 1}};


#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
const UINT8 gdcbitreverse[0x100] = {
				0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0,
				0x10, 0x90, 0x50, 0xd0, 0x30, 0xb0, 0x70, 0xf0,
				0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8,
				0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8,
				0x04, 0x84, 0x44, 0xc4, 0x24, 0xa4, 0x64, 0xe4,
				0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
				0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec,
				0x1c, 0x9c, 0x5c, 0xdc, 0x3c, 0xbc, 0x7c, 0xfc,
				0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2,
				0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2,
				0x0a, 0x8a, 0x4a, 0xca, 0x2a, 0xaa, 0x6a, 0xea,
				0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
				0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6,
				0x16, 0x96, 0x56, 0xd6, 0x36, 0xb6, 0x76, 0xf6,
				0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee,
				0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe,
				0x01, 0x81, 0x41, 0xc1, 0x21, 0xa1, 0x61, 0xe1,
				0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
				0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9,
				0x19, 0x99, 0x59, 0xd9, 0x39, 0xb9, 0x79, 0xf9,
				0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5,
				0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5,
				0x0d, 0x8d, 0x4d, 0xcd, 0x2d, 0xad, 0x6d, 0xed,
				0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
				0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3,
				0x13, 0x93, 0x53, 0xd3, 0x33, 0xb3, 0x73, 0xf3,
				0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb,
				0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb,
				0x07, 0x87, 0x47, 0xc7, 0x27, 0xa7, 0x67, 0xe7,
				0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
				0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef,
				0x1f, 0x9f, 0x5f, 0xdf, 0x3f, 0xbf, 0x7f, 0xff};
#else
REG8 gdcbitreverse(REG8 data) {

	REG8	ret;
	UINT	cnt;

	ret = 0;
	cnt = 8;
	do {
		ret = (ret * 2) + (data & 1);
		data >>= 1;
	} while(--cnt);
	return(ret);
}
#endif


void gdcsub_initialize(void) {

#if !defined(DISABLE_MATH_H)
	int		i;

	for (i=0; i<=RT_TABLEMAX; i++) {
		gdc_rt[i] = (UINT16)((double)(1 << RT_MULBIT) *
				(1 - sqrt(1 - pow((0.70710678118654 * i) / RT_TABLEMAX, 2))));
	}
#endif
}

void gdcslavewait(NEVENTITEM item) {

	if (item->flag & NEVENT_SETEVENT) {
		gdc.s_drawing = 0;							// clear DRAWING
	}
}

/* Keep pending drawing time in the scheduler, not a signed sum
 * obtained from its (possibly saturated) remaining-time query. */
static void gdc_wait_ticks(UINT64 wait) {

	NEVENTPOSITION pos;

	pos = nevent_getremain(NEVENT_GDCSLAVE) > 0 ?
			NEVENT_RELATIVE : NEVENT_ABSOLUTE;
	gdc.s_drawing = 8;
	/* nevent_set accepts signed deltas. Long zoomed character draws
	 * can span several such intervals. Only one event stays queued. */
	while (wait > 0x7fffffffU) {
		nevent_set(NEVENT_GDCSLAVE, 0x7fffffff, gdcslavewait, pos);
		wait -= 0x7fffffffU;
		pos = NEVENT_RELATIVE;
	}
	nevent_set(NEVENT_GDCSLAVE, (SINT32)wait, gdcslavewait, pos);
}

void gdcsub_setslavewait(UINT32 wait) {

	gdc_wait_ticks(wait);
}

static void calc_gdcslavewait(UINT dots) {

	UINT scale;
	UINT64 clk;

	scale = (pccore.cpumode & CPUMODE_8MHZ) ? 22464 : 27648;
	clk = (UINT64)dots * scale * pccore.multiple / 15625;
	gdc_wait_ticks(clk + 30U * (UINT64)pccore.multiple);
}

void gdcsub_setvectl(GDCVECT *vect, int xx1, int yy1, int xx2, int yy2) {

	UINT	ope;
	int		dy;
	int		dx;
	int		tmp;

	ope = 0;
	dy = yy2 - yy1;
	if (dy < 0) {
		dy = 0 - dy;
	}
	dx = xx2 - xx1;
	if (dx == 0) {
		if (yy1 <= yy2) {
			ope = 7;
		}
		else {
			ope = 3;
		}
	}
	else {
		if (dx > 0) {
			if (yy1 >= yy2) {
				ope += 2;
			}
		}
		else {
			dx = 0 - dx;
			ope += 4;
			if (yy1 <= yy2) {
				ope += 2;
			}
		}
		if (ope & 2) {
			if (dx <= dy) {
				ope += 1;
			}
		}
		else {
			if (dx >= dy) {
				ope += 1;
			}
		}
	}
	if (!((ope + 1) & 2)) {
		tmp = dx;
		dx = dy;
		dy = tmp;
	}
	vect->ope = (UINT8)(ope + 0x08);
	STOREINTELWORD(vect->DC, (UINT16)dx);
	dy = dy * 2;
	STOREINTELWORD(vect->D1, (UINT16)dy);
	dy -= dx;
	STOREINTELWORD(vect->D, (UINT16)dy);
	dy -= dx;
	STOREINTELWORD(vect->D2, (UINT16)dy);
}


// ----

void gdcsub_vect0(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	(void)csrw;
	(void)vect;
	(void)pat;
	(void)ope;
}

void gdcsub_vectp(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	_GDCPSET	pset;

	gdcpset_prepare(&pset, csrw, pat, ope);
	gdcpset(&pset, pset.x, pset.y);
	calc_gdcslavewait(pset.dots);
}

void gdcsub_vectl(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	_GDCPSET	pset;
	UINT		dc;
	REG16		x;
	REG16		y;
	UINT		i;
	UINT16		step;
	UINT		d1;

	gdcpset_prepare(&pset, csrw, pat, ope);
	dc = (LOADINTELWORD(vect->DC)) & 0x3fff;
	if (dc == 0) {
		gdcpset(&pset, pset.x, pset.y);
	}
	else {
		x = pset.x;
		y = pset.y;
		d1 = LOADINTELWORD(vect->D1);
		switch(vect->ope & 7) {
			case 0:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, (REG16)(x + step), y++);
				}
				break;

			case 1:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, x++, (REG16)(y + step));
				}
				break;

			case 2:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, x++, (REG16)(y - step));
				}
				break;

			case 3:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, (REG16)(x + step), y--);
				}
				break;

			case 4:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, (REG16)(x - step), y--);
				}
				break;

			case 5:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, x--, (REG16)(y - step));
				}
				break;

			case 6:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, x--, (REG16)(y + step));
				}
				break;

			case 7:
				for (i=0; i<=dc; i++) {
					step = (UINT16)((((d1 * i) / dc) + 1) >> 1);
					gdcpset(&pset, (REG16)(x - step), y++);
				}
				break;
		}
	}
	calc_gdcslavewait(pset.dots);
}

void gdcsub_vectt(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	_GDCPSET	pset;
	UINT8		multiple;
	UINT		sx;
const VECTDIR	*dir;
	UINT8		muly;
	REG16		cx;
	REG16		cy;
	UINT		xrem;
	UINT8		mulx;

	if (vect->ope & 0x80) {		// SL
		pat = (REG16)((GDCPATREVERSE(pat) << 8) + GDCPATREVERSE(pat >> 8));
	}
	gdcpset_prepare(&pset, csrw, 0xffff, ope);
	multiple = (gdc.s.para[GDC_ZOOM] & 15) + 1;

	sx = LOADINTELWORD(vect->D);
	sx = ((sx - 1) & 0x3fff) + 1;
	if (sx >= 768) {
		sx = 768;
	}
	dir = vectdir + ((vect->ope) & 7);

	muly = multiple;
	while(muly--) {
		cx = pset.x;
		cy = pset.y;
		xrem = sx;
		while(xrem--) {
			mulx = multiple;
			if (pat & 1) {
				pat >>= 1;
				pat |= 0x8000;
				while(mulx--) {
					gdcpset(&pset, cx, cy);
					cx += dir->x;
					cy += dir->y;
				}
			}
			else {
				pat >>= 1;
				while(mulx--) {
					cx += dir->x;
					cy += dir->y;
				}
			}
		}
		pset.x += dir->x2;
		pset.y += dir->y2;
	}
	calc_gdcslavewait(pset.dots);
}

void gdcsub_vectc(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	_GDCPSET	pset;
	UINT		r;
	UINT		m;
	UINT		i;
	UINT		t;
	UINT		x;
	UINT		y;
	UINT		s;

	gdcpset_prepare(&pset, csrw, pat, ope);
	r = (LOADINTELWORD(vect->D)) & 0x3fff;
	m = (r * 10000 + 14141) / 14142;
	if (!m) {
		gdcpset(&pset, pset.x, pset.y);
	}
	else {
		i = (LOADINTELWORD(vect->DM)) & 0x3fff;
		t = (LOADINTELWORD(vect->DC)) & 0x3fff;
		x = pset.x;
		y = pset.y;
		if (t > m) {
			t = m;
		}
		switch((vect->ope) & 7) {
			case 0:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x + s), (REG16)(y + i));
				}
				break;

			case 1:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x + i), (REG16)(y + s));
				}
				break;

			case 2:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x + i), (REG16)(y - s));
				}
				break;

			case 3:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x + s), (REG16)(y - i));
				}
				break;

			case 4:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x - s), (REG16)(y - i));
				}
				break;

			case 5:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x - i), (REG16)(y - s));
				}
				break;

			case 6:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x - i), (REG16)(y + s));
				}
				break;

			case 7:
				for (; i<=t; i++) {
					s = (gdc_rt[(i << RT_TABLEBIT) / m] * r);
					s = (s + (1 << (RT_MULBIT - 1))) >> RT_MULBIT;
					gdcpset(&pset, (REG16)(x - s), (REG16)(y + i));
				}
				break;
		}
	}
	calc_gdcslavewait(pset.dots);
}

void gdcsub_vectr(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope) {

	_GDCPSET	pset;
	UINT		d;
	UINT		d2;
	REG16		x;
	REG16		y;
	UINT		i;
const VECTDIR	*dir;

	gdcpset_prepare(&pset, csrw, pat, ope);
	d = (LOADINTELWORD(vect->D)) & 0x3fff;
	d2 = (LOADINTELWORD(vect->D2)) & 0x3fff;
	x = pset.x;
	y = pset.y;
	dir = vectdir + ((vect->ope) & 7);
	for (i=0; i<d; i++) {
		gdcpset(&pset, x, y);
		x += dir->x;
		y += dir->y;
	}
	for (i=0; i<d2; i++) {
		gdcpset(&pset, x, y);
		x += dir->x2;
		y += dir->y2;
	}
	for (i=0; i<d; i++) {
		gdcpset(&pset, x, y);
		x -= dir->x;
		y -= dir->y;
	}
	for (i=0; i<d2; i++) {
		gdcpset(&pset, x, y);
		x -= dir->x2;
		y -= dir->y2;
	}
	calc_gdcslavewait(pset.dots);
}

void gdcsub_text(UINT32 csrw, const GDCVECT *vect, const UINT8 *pat,
																REG8 ope) {

	_GDCPSET	pset;
	UINT8		multiple;
	UINT		sx;
	UINT		sy;
const VECTDIR	*dir;
	UINT		patnum;
	UINT8		muly;
	REG16		cx;
	REG16		cy;
	UINT		xrem;
	UINT8		bit;
	UINT8		mulx;

	gdcpset_prepare(&pset, csrw, 0xffff, ope);
	multiple = (gdc.s.para[GDC_ZOOM] & 15) + 1;
#if 1
	sy = LOADINTELWORD(vect->DC);
	sy = (sy & 0x3fff) + 1;
	sx = LOADINTELWORD(vect->D);
	sx = ((sx - 1) & 0x3fff) + 1;

	// てきとーにリミット
	if (sx >= 768) {
		sx = 768;
	}
	if (sy >= 768) {
		sy = 768;
	}
#else
	sx = 8;
	sy = 8;
#endif
	dir = vectdir + (((vect->ope & 0x80) >> 4) + ((vect->ope) & 7));
	patnum = 0;

	while(sy--) {
		muly = multiple;
		patnum--;
		while(muly--) {
			cx = pset.x;
			cy = pset.y;
			bit = pat[patnum & 7];
			xrem = sx;
			while(xrem--) {
				mulx = multiple;
				if (bit & 1) {
					bit >>= 1;
					bit |= 0x80;
					while(mulx--) {
						gdcpset(&pset, cx, cy);
						cx += dir->x;
						cy += dir->y;
					}
				}
				else {
					bit >>= 1;
					while(mulx--) {
						cx += dir->x;
						cy += dir->y;
					}
				}
			}
			pset.x += dir->x2;
			pset.y += dir->y2;
		}
	}
	calc_gdcslavewait(pset.dots);
}


// ----

/* Graphics transfers use the same dot order as gdcpset: dAD 0 is
 * bit 7 of the first CPU byte. Keep the mask in GDC order while
 * stepping, including the carry into the next (or previous) word. */
static UINT16 gdc_busword(UINT16 data) {

	return (UINT16)(GDCPATREVERSE(data) |
					(GDCPATREVERSE(data >> 8) << 8));
}

static UINT32 gdc_ead(const UINT8 *para) {

	return LOADINTELWORD(para + GDC_CSRW) |
				((UINT32)(para[GDC_CSRW+2] & GDC_EAD_HIGH(para)) << 16);
}

static UINT8 *gdc_wordptr(UINT32 ead) {

	return mem + (gdcs.access ? VRAM_STEP : 0) +
			gdcplaneseg[(ead >> 14) & 3] + ((ead & 0x3fff) << 1);
}

/* The bit crossing the end of MASK carries into the linear word
 * address. A full mask therefore moves one whole word at a time. */
typedef struct {
	UINT32	ead;
	UINT16	mask;
	UINT8	ctrl;
	UINT	pitch;
} GDCCURSOR;

static void gdc_move(GDCCURSOR *c, UINT direction) {

	const VECTDIR *dir;
	UINT mask;

	dir = vectdir + (direction & 7);
	mask = c->mask;
	c->ead += dir->y * c->pitch;
	if (dir->x > 0) {
		c->ead += mask >> 15;
		c->mask = (UINT16)((mask << 1) | (mask >> 15));
		c->ctrl = (UINT8)(c->ctrl + 0x10);
	}
	else if (dir->x < 0) {
		c->ead -= mask & 1;
		c->mask = (UINT16)((mask >> 1) | (mask << 15));
		c->ctrl = (UINT8)(c->ctrl - 0x10);
	}
}

static void gdc_savecursor(UINT8 *para, const GDCCURSOR *c) {

	UINT8 high;

	high = GDC_EAD_HIGH(para);
	STOREINTELWORD(para + GDC_CSRW, (UINT16)c->ead);
	para[GDC_CSRW+2] = (c->ctrl & ~high) | ((c->ead >> 16) & high);
	STOREINTELWORD(para + GDC_MASK, c->mask);
}

static void gdc_stepword(UINT8 *para, UINT32 ead, UINT16 mask) {

	GDCCURSOR c;

	c.ead = ead;
	c.mask = mask;
	c.ctrl = para[GDC_CSRW+2];
	c.pitch = GDC_PITCH_WORDS(para);
	gdc_move(&c, para[GDC_VECTW]);
	gdc_savecursor(para, &c);
}

static void gdc_rmw(UINT32 ead, UINT16 mask, UINT16 data, UINT op, UINT8 dirty) {

	UINT8 *ptr;
	UINT adrs;
	UINT16 bits;
	UINT16 old;

	bits = gdc_busword(data & mask);
	if (grcg.gdcwithgrcg & 8) {
		if (mask) {
			gdcsub_charge((ead & 0x3fff) << 1,
							(op == GDCOPE_CLEAR) ? 0 : bits);
		}
		return;
	}
	ptr = gdc_wordptr(ead);
	old = LOADINTELWORD(ptr);
	switch (op) {
		case GDCOPE_REPLACE:
			old &= (UINT16)~gdc_busword(mask);
			old |= bits;
			break;
		case GDCOPE_COMPLEMENT:
			old ^= bits;
			break;
		case GDCOPE_CLEAR:
			old &= (UINT16)~bits;
			break;
		case GDCOPE_SET:
			old |= bits;
			break;
	}
	STOREINTELWORD(ptr, old);
	adrs = (ead & 0x3fff) << 1;
	vramupdate[adrs] |= dirty;
	vramupdate[adrs + 1] |= dirty;
}

/* Direct graphics commands start from the live EAD and MASK. BIOS
 * helpers supply independent coordinates and retain their own setup. */
typedef struct {
	GDCCURSOR c;
	UINT16 pat;
	UINT16 enable;
	UINT op;
	UINT8 dirty;
	BOOL special;
} GDCFIGURE;

static void gdc_begin(GDCFIGURE *f, const UINT8 *para) {

	f->c.ead = gdc_ead(para);
	f->c.mask = LOADINTELWORD(para + GDC_MASK);
	f->c.ctrl = para[GDC_CSRW+2];
	f->c.pitch = GDC_PITCH_WORDS(para);
	f->pat = LOADINTELWORD(para + GDC_TEXTW);
	f->op = para[GDC_WRITE] & 3;
	f->enable = np2cfg.uPD72020 ?
			(UINT16)~LOADINTELWORD(para + GDC_WMASK) : 0xffff;
	f->dirty = gdcs.access ? 2 : 1;
	f->special = (grcg.gdcwithgrcg & 8) != 0;
	if (!f->special) {
		gdcs.grphdisp |= f->dirty;
	}
}

static void gdc_mark(GDCFIGURE *f, UINT on) {

	UINT16 mask;

	mask = f->c.mask & f->enable;
	if (mask && (on || f->special || f->op == GDCOPE_REPLACE)) {
		gdc_rmw(f->c.ead, mask, on ? 0xffff : 0, f->op, f->dirty);
	}
}

static void gdc_stroke(GDCFIGURE *f, UINT dir) {

	UINT on;

	on = f->pat & 1;
	f->pat = (UINT16)((f->pat >> 1) | (on << 15));
	gdc_mark(f, on);
	gdc_move(&f->c, dir);
}

/* With a single enabled dot the address is also a linear bit index.
 * Hoist both possible steps out of the loop. The word path below
 * handles multi-bit MASK, WMASK and the charger boards. */
static UINT32 gdc_dotstep(UINT dir, UINT pitch) {

	const VECTDIR *v;

	v = vectdir + (dir & 7);
	return v->y * (pitch << 4) + v->x;
}

static BOOL gdc_bitaccess(const GDCFIGURE *f) {
	return !f->special && f->enable == 0xffff &&
		f->c.mask == (1U << (f->c.ctrl >> 4));
}

static void gdc_bitcursor(GDCFIGURE *f, UINT32 pos) {
	f->c.ead = pos >> 4;
	f->c.ctrl = (UINT8)((f->c.ctrl & 15) | (pos << 4));
	f->c.mask = (UINT16)(1U << (pos & 15));
}

static void gdc_bitplot(const GDCFIGURE *f, UINT8 *page, UINT32 pos, UINT on) {

	UINT8 *ptr;
	UINT adrs;
	UINT mask;

	if (on || f->op == GDCOPE_REPLACE) {
		adrs = (pos >> 3) & 0x7fff;
		ptr = page + gdcplaneseg[(pos >> 18) & 3] + adrs;
		mask = 0x80 >> (pos & 7);
		vramupdate[adrs] |= f->dirty;
		if (f->op == GDCOPE_COMPLEMENT) {
			*ptr ^= mask;
		}
		else if (on && f->op != GDCOPE_CLEAR) {
			*ptr |= mask;
		}
		else {
			*ptr &= ~mask;
		}
	}
}

static void gdc_linebits(GDCFIGURE *f, UINT dir, UINT dots,
							UINT d, UINT d1, UINT d2) {

	UINT32 pos;
	UINT32 axis;
	UINT32 diag;
	UINT8 *page;
	UINT on;
	UINT i;

	axis = gdc_dotstep(dir + (dir & 1), f->c.pitch);
	diag = gdc_dotstep(dir + 1 - (dir & 1), f->c.pitch);
	pos = (f->c.ead << 4) | (f->c.ctrl >> 4);
	page = mem + (gdcs.access ? VRAM_STEP : 0);
	for (i = 0; i < dots; i++) {
		on = (f->pat >> (i & 15)) & 1;
		gdc_bitplot(f, page, pos, on);
		pos += (d & 0x2000) ? axis : diag;
		d += (d & 0x2000) ? d1 : d2;
	}
	gdc_bitcursor(f, pos);
}

static UINT gdc_line(GDCFIGURE *f, const GDCVECT *vect) {

	UINT dir;
	UINT dots;
	UINT d;
	UINT d1;
	UINT d2;
	UINT i;
	UINT step;

	dir = vect->ope & 7;
	dots = (LOADINTELWORD(vect->DC) & 0x3fff) + 1;
	d = LOADINTELWORD(vect->D);
	d1 = LOADINTELWORD(vect->D1);
	d2 = LOADINTELWORD(vect->D2);
	if ((vect->ope & 8) && gdc_bitaccess(f)) {
		gdc_linebits(f, dir, dots, d, d1, d2);
		return dots;
	}
	for (i = 0; i < dots; i++) {
		step = dir;
		if (vect->ope & 8) {
			/* The sign is bit 13, including after an addition.
			 * A tie takes the diagonal in either octant. */
			if (d & 0x2000) {
				step += dir & 1;
				d += d1;
			}
			else {
				step += 1 - (dir & 1);
				d += d2;
			}
		}
		gdc_stroke(f, step);
	}
	return dots;
}

/* D and D2 are distances, not inclusive counts. Each corner
 * is the first pixel of the following edge. Keep the pattern
 * running through the turns, including for XOR. */
static UINT gdc_rectangle(GDCFIGURE *f, const GDCVECT *vect) {

	UINT length[2];
	UINT dir;
	UINT side;
	UINT n;
	UINT i;
	UINT8 *page;
	UINT32 pos;
	UINT32 delta;

	length[0] = LOADINTELWORD(vect->D) & 0x3fff;
	length[1] = LOADINTELWORD(vect->D2) & 0x3fff;
	dir = vect->ope & 7;
	if (gdc_bitaccess(f)) {
		pos = (f->c.ead << 4) | (f->c.ctrl >> 4);
		page = mem + (gdcs.access ? VRAM_STEP : 0);
		i = 0;
		for (side = 0; side < 4; ++side, dir += 2) {
			delta = gdc_dotstep(dir, f->c.pitch);
			for (n = length[side & 1]; n; --n) {
				gdc_bitplot(f, page, pos, (f->pat >> (i & 15)) & 1);
				pos += delta;
				i++;
			}
		}
		gdc_bitcursor(f, pos);
	}
	else {
		for (side = 0; side < 4; ++side, dir += 2) {
			for (n = length[side & 1]; n; --n) {
				gdc_stroke(f, dir);
			}
		}
	}
	return (length[0] + length[1]) * 2;
}

/* One octant at a time. Test the midpoint between the axis step
 * and the inward step. For tangent coordinate i and remaining radius
 * x, the integer part of (x - 1/2)^2 + (i+1)^2 - r^2 starts at 1-r.
 * Decreasing x subtracts 2*(x-1), initially D2. A masked leading
 * dot still advances both coordinates and consumes a drawing cycle. */
static UINT gdc_arc(GDCFIGURE *f, const GDCVECT *vect) {

	UINT dir;
	UINT dots;
	UINT skip;
	UINT i;
	UINT step;
	SINT32 error;
	SINT32 twice;
	UINT8 *page;
	UINT32 pos;
	UINT32 delta[2];

	dir = vect->ope & 7;
	dots = (LOADINTELWORD(vect->DC) & 0x3fff) + 1;
	skip = LOADINTELWORD(vect->DM) & 0x3fff;
	error = -(SINT32)(LOADINTELWORD(vect->D) & 0x3fff);
	twice = LOADINTELWORD(vect->D2) & 0x3fff;
	page = gdc_bitaccess(f) ? mem + (gdcs.access ? VRAM_STEP : 0) : NULL;
	pos = (f->c.ead << 4) | (f->c.ctrl >> 4);
	delta[0] = gdc_dotstep(dir + (dir & 1), f->c.pitch);
	delta[1] = gdc_dotstep(dir + 1 - (dir & 1), f->c.pitch);
	for (i = 0; i < dots; ++i) {
		step = (error >= 0);
		if (step) {
			error -= twice;
			twice -= 2;
		}
		error += (SINT32)(2 * i + 3);
		if (page) {
			if (i >= skip) {
				gdc_bitplot(f, page, pos, (f->pat >> ((i - skip) & 15)) & 1);
			}
			pos += delta[step];
		}
		else {
			step = dir + (step ^ (dir & 1));
			if (i < skip) {
				gdc_move(&f->c, step);
			}
			else {
				gdc_stroke(f, step);
			}
		}
	}
	if (page) gdc_bitcursor(f, pos);
	return dots;
}

void gdcsub_figd(const GDCVECT *vect) {

	GDCFIGURE f;
	UINT dots;

	gdc_begin(&f, gdc.s.para);
	if (vect->ope & 0x40) {
		dots = gdc_rectangle(&f, vect);
	}
	else if (vect->ope & 0x20) {
		dots = gdc_arc(&f, vect);
	}
	else {
		dots = gdc_line(&f, vect);
	}
	/* The DDA also steps while writing the last dot. */
	gdc_savecursor(gdc.s.para, &f.c);
	calc_gdcslavewait(dots);
}

/* Expand a repeating row to exactly 'zoom' words (two repeats).
 * At most 15 pending bits plus the next 16 fit in the accumulator. */
static void gdc_tilewords(UINT16 *out, UINT bits, UINT zoom) {

	UINT run;
	UINT count;
	UINT i;
	UINT32 pending;

	if (zoom == 1) {
		out[0] = (UINT16)(bits * 0x101);
		return;
	}
	run = (1U << zoom) - 1;
	count = 0;
	pending = 0;
	for (i = 0; i < 16; ++i) {
		if (bits & (1U << (i & 7))) {
			pending |= run << count;
		}
		count += zoom;
		if (count >= 16) {
			*out++ = (UINT16)pending;
			pending >>= 16;
			count -= 16;
		}
	}
}

static void gdc_tilespan(GDCFIGURE *f, UINT32 pos, UINT dots,
							const UINT16 *tile, UINT zoom) {

	UINT32 word;
	UINT32 pair;
	UINT shift;
	UINT left;
	UINT mask;
	UINT j;
	UINT16 data;

	shift = pos & 15;
	word = pos >> 4;
	mask = 0xffffU << shift;
	left = dots + shift;
	j = 0;
	pair = 0;
	for (;;) {
		pair = (pair >> 16) | ((UINT32)tile[j] << 16);
		data = (UINT16)(pair >> (16 - shift));
		mask &= f->enable;
		if (left < 16) {
			mask &= (1U << left) - 1;
		}
		if (mask && ((data & mask) || f->op == GDCOPE_REPLACE)) {
			gdc_rmw(word, (UINT16)mask, data, f->op, f->dirty);
		}
		if (left <= 16) break;
		left -= 16;
		word++;
		mask = 0xffff;
		if (++j == zoom) j = 0;
	}
}

/* A simple horizontal run without a charger has no observable
 * bus order. Apply each destination word once. Row origins can still
 * move diagonally, and the last row can end at either edge. */
static void gdc_tilerows(GDCFIGURE *f, const UINT8 *tile, UINT dir,
					UINT next, UINT width, UINT height, UINT zoom) {

	UINT16 row[16];
	UINT32 pos;
	UINT32 delta;
	UINT dots;
	UINT y;
	UINT v;
	UINT bits;

	pos = (f->c.ead << 4) | (f->c.ctrl >> 4);
	delta = gdc_dotstep(next, f->c.pitch);
	dots = width * zoom;
	for (y = 0; y < height; ++y) {
		bits = tile[7 - (y & 7)];
		if (dir == 6) {
			bits = GDCPATREVERSE(bits);
			bits = ((bits * 0x101) >> ((8 - width) & 7)) & 0xff;
		}
		gdc_tilewords(row, bits, zoom);
		for (v = 0; v < zoom; ++v) {
			gdc_tilespan(f, dir == 6 ? pos - (dots - 1) : pos, dots, row, zoom);
			pos += delta;
		}
	}
	if ((height * zoom) & 1) {
		pos += dir == 6 ? 1 - dots : dots - 1;
	}
	gdc_bitcursor(f, pos);
}

/* Walk the destination in alternating directions. The first row
 * starts at bit 0 of PRAM byte 15. Reflect about the requested width,
 * not the end of the 8-bit tile, when returning across a short row. */
void gdcsub_gchrd(const GDCVECT *vect) {

	GDCFIGURE f;
	const UINT8 *tile;
	UINT width;
	UINT height;
	UINT zoom;
	UINT dir;
	UINT next;
	UINT x;
	UINT y;
	UINT v;
	UINT k;
	UINT bits;
	UINT source;
	UINT on;
	UINT reverse;

	gdc_begin(&f, gdc.s.para);
	tile = gdc.s.para + GDC_TEXTW;
	dir = vect->ope & 7;
	next = dir + ((vect->ope & 0x80) ? 1 : 2);
	zoom = (gdc.s.para[GDC_ZOOM] & 15) + 1;
	width = ((LOADINTELWORD(vect->D) - 1) & 0x3fff) + 1;
	height = (LOADINTELWORD(vect->DC) & 0x3fff) + 1;
	/* Retain the port's existing bound for enormous transfers. */
	if (width > 768) width = 768;
	if (height > 768) height = 768;
	if ((dir & 3) == 2 && !f.special && f.c.mask == (1U << (f.c.ctrl >> 4))) {
		gdc_tilerows(&f, tile, dir, next, width, height, zoom);
	}
	else {
		reverse = 0;
		for (y = 0; y < height; ++y) {
			bits = tile[7 - (y & 7)];
			for (v = 0; v < zoom; ++v) {
				for (x = 0; x < width; ++x) {
					source = reverse ? width - 1 - x : x;
					on = (bits >> (source & 7)) & 1;
					for (k = zoom; k; --k) {
						gdc_mark(&f, on);
						gdc_move(&f.c, (k == 1 && x + 1 == width) ?
										next : dir + reverse);
					}
				}
				reverse ^= 4;
			}
		}
	}
	gdc_savecursor(gdc.s.para, &f.c);
	calc_gdcslavewait(width * height * zoom * zoom);
}

/* Queue complete words (or single lanes), never more than 16 bytes.
 * The unused tail of the saved parameter array holds the ring so a
 * state can resume in the middle of a word without rereading VRAM. */
void gdcsub_prefetch(void) {

	UINT8 *para;
	UINT8 *fifo;
	UINT dc;
	UINT pos;
	UINT type;
	UINT width;
	UINT32 ead;
	UINT16 value;

	para = gdc.s.para;
	fifo = para + GDC_TERMDATA;
	type = gdc.s.cmd & 0x18;
	width = type ? 1 : 2;
	dc = LOADINTELWORD(para + GDC_VECTW+1) & 0x3fff;
	/* For RDAT, DC is the number of transfers, not a repeat count. */
	while (dc && gdc.s.snd + width <= GDC_READ_FIFO) {
		ead = gdc_ead(para);
		value = gdc_busword(LOADINTELWORD(gdc_wordptr(ead)));
		pos = gdc.s.ptr - GDC_TERMDATA + gdc.s.snd;
		if (type != 0x18) {
			fifo[pos++ & (GDC_READ_FIFO - 1)] = (UINT8)value;
		}
		if (type != 0x10) {
			fifo[pos & (GDC_READ_FIFO - 1)] = (UINT8)(value >> 8);
		}
		gdc.s.snd += width;
		gdc_stepword(para, ead, LOADINTELWORD(para + GDC_MASK));
		dc--;
	}
	para[GDC_VECTW+1] = (UINT8)dc;
	para[GDC_VECTW+2] = (para[GDC_VECTW+2] & 0xc0) | (dc >> 8);
}

void gdcsub_write(void) {

	UINT8 *para;
	UINT16 lane;
	UINT16 data;
	UINT16 mask;
	UINT32 ead;
	UINT dc;
	UINT8 dirty;

	para = gdc.s.para;
	switch (gdc.s.cmd & 0x18) {
		case 0x00:
			lane = 0xffff;
			data = LOADINTELWORD(para + GDC_CODE);
			break;
		case 0x10:
			lane = 0x00ff;
			data = para[GDC_CODE];
			break;
		case 0x18:
			lane = 0xff00;
			data = (UINT16)(para[GDC_CODE] << 8);
			break;
		default:
			return;
	}
	/* WG selects data writes. Otherwise the LSB supplies the
	 * graphics pattern. Only the addressed lane participates. */
	if (np2cfg.uPD72020) {
		lane &= (UINT16)~LOADINTELWORD(para + GDC_WMASK);
	}
	if (!(GDC_EXTENDED(para) ? (para[GDC_WG] & 0x80) : (para[GDC_CSRW+2] & 8))) {
		data = (para[GDC_CODE] & 1) ? 0xffff : 0;
	}
	dc = LOADINTELWORD(para + GDC_VECTW+1) & 0x3fff;
	/* DC+1 applies only to the first parameter group. */
	para[GDC_VECTW+1] = 0;
	para[GDC_VECTW+2] &= 0xc0;
	calc_gdcslavewait(dc + 1);
	dirty = gdcs.access ? 2 : 1;
	gdcs.grphdisp |= dirty;
	do {
		ead = gdc_ead(para);
		mask = LOADINTELWORD(para + GDC_MASK);
		gdc_rmw(ead, mask & lane, data, gdc.s.cmd & 3, dirty);
		gdc_stepword(para, ead, mask);
	} while (dc--);
}
