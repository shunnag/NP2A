#include	<compiler.h>
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<vram/vram.h>
#include	<vram/scrndraw.h>
#include	<vram/dispsync.h>
#include	<vram/makegrph.h>
#include	<vram/makegrph.mcr>
#include	<vram/maketext.h>


typedef struct {
	UINT8	*vm;
	UINT	liney;
//	UINT	pitch;
	UINT	lr;
} _MKGRPH, *MKGRPH;


#if (!defined(MEMOPTIMIZE)) || (MEMOPTIMIZE == 0)

	UINT32	grph_table[4*256*2];

void makegrph_initialize(void) {

	int		i, j;
	UINT8	bit;
	UINT32	tmp;

	tmp = 0;
	for (i=0; i<256; i++) {
#if defined(BYTESEX_LITTLE)
		for (bit=1; bit<0x10; bit<<=1)
#else
		for (bit=8; bit; bit>>=1)
#endif
		{
			tmp <<= 8;
			if (i & bit) {
				tmp++;
			}
		}
		for (j=0; j<4; j++, tmp<<=1) {
			grph_table[j*512+i*2+1] = tmp;
		}
#if defined(BYTESEX_LITTLE)
		for (; bit; bit<<=1)
#else
		for (bit=0x80; bit & 0xf0; bit>>=1)
#endif
		{
			tmp <<= 8;
			if (i & bit) {
				tmp++;
			}
		}
		for (j=0; j<4; j++, tmp<<=1) {
			grph_table[j*512+i*2+0] = tmp;
		}
	}
}

#elif (MEMOPTIMIZE == 1)

	UINT32	grph_table1[256*2];

void makegrph_initialize(void) {

	int		i;
	UINT8	bit;
	UINT32	tmp;

	tmp = 0;
	for (i=0; i<256; i++) {
#if defined(BYTESEX_LITTLE)
		for (bit=1; bit<0x10; bit<<=1)
#else
		for (bit=8; bit; bit>>=1)
#endif
		{
			tmp <<= 8;
			if (i & bit) {
				tmp++;
			}
		}
		grph_table1[i*2+1] = tmp;
#if defined(BYTESEX_LITTLE)
		for (; bit; bit<<=1)
#else
		for (bit=0x80; bit & 0xf0; bit>>=1)
#endif
		{
			tmp <<= 8;
			if (i & bit) {
				tmp++;
			}
		}
		grph_table1[i*2+0] = tmp;
	}
}

#else

	UINT32	grph_table0[16];

void makegrph_initialize(void) {

	int		i;
	UINT8	bit;
	UINT32	tmp;

	tmp = 0;
	for (i=0; i<16; i++) {
#if defined(BYTESEX_LITTLE)
		for (bit=1; bit<0x10; bit<<=1)
#else
		for (bit=8; bit; bit>>=1)
#endif
		{
			tmp <<= 8;
			if (i & bit) {
				tmp++;
			}
		}
		grph_table0[i] = tmp;
	}
}
#endif


#if defined(__aarch64__) && defined(__clang__) && defined(BYTESEX_LITTLE) && (!defined(MEMOPTIMIZE) || MEMOPTIMIZE == 0)
#include <arm_neon.h>
/* Transpose four single-bit planes into two 4-bit pixels per byte.
 * The high nibble is four pixels to the left of the low nibble. */
static inline __attribute__((always_inline)) void
grph_tile(UINT8 *dst, UINT addr, uint8x16_t flags, BOOL blend) {
	uint8x16_t b = vld1q_u8(mem + addr + VRAM_B);
	uint8x16_t r = vld1q_u8(mem + addr + VRAM_R);
	uint8x16_t g = vld1q_u8(mem + addr + VRAM_G);
	uint8x16_t e = vld1q_u8(mem + addr + VRAM_E);
	uint8x16_t br0 = vbslq_u8(vdupq_n_u8(0x55), b, r << 1);
	uint8x16_t br1 = vbslq_u8(vdupq_n_u8(0x55), b >> 1, r);
	uint8x16_t ge0 = vbslq_u8(vdupq_n_u8(0x55), g, e << 1);
	uint8x16_t ge1 = vbslq_u8(vdupq_n_u8(0x55), g >> 1, e);
	uint8x16_t px[4];
	uint8x16x4_t first, last;
	px[0] = vbslq_u8(vdupq_n_u8(0x33), br1 >> 2, ge1);
	px[1] = vbslq_u8(vdupq_n_u8(0x33), br0 >> 2, ge0);
	px[2] = vbslq_u8(vdupq_n_u8(0x33), br1, ge1 << 2);
	px[3] = vbslq_u8(vdupq_n_u8(0x33), br0, ge0 << 2);
#pragma clang loop unroll(full)
	for (int i = 0; i < 4; i++) {
		first.val[i] = vzip1q_u8(px[i] >> 4, px[i] & 15);
		last.val[i] = vzip2q_u8(px[i] >> 4, px[i] & 15);
	}
	if (blend) {
		/* Each cell contributes eight pixels, two lanes in each
		 * component of a four-way interleaved load. */
		uint8x16x4_t a = vld4q_u8(dst);
		uint8x16x4_t b = vld4q_u8(dst + 64);
		uint8x16_t lo = vzip1q_u8(flags, flags);
		uint8x16_t hi = vzip2q_u8(flags, flags);
#pragma clang loop unroll(full)
		for (int i = 0; i < 4; ++i) {
			first.val[i] = vbslq_u8(lo, first.val[i], a.val[i]);
			last.val[i] = vbslq_u8(hi, last.val[i], b.val[i]);
		}
	}
	vst4q_u8(dst, first);
	vst4q_u8(dst + 64, last);
}
#define GRPH_NEON
#endif

/* The display buffer is byte-aligned. Keep all row pointers in bytes.
 * Each table pair contains the contributions to eight pixels. A
 * component contributes a distinct bit, so a 64-bit sum cannot carry
 * between the pixels. Use memcpy for unaligned sources and destinations. */
static inline void grph_store(UINT8 *dst, UINT address) {
#if !defined(MEMOPTIMIZE) || MEMOPTIMIZE == 0
	UINT64 b, r, g, e;
	memcpy(&b, grph_table + 2 * mem[address + VRAM_B], 8);
	memcpy(&r, grph_table + 2 * mem[address + VRAM_R] + 0x200, 8);
	memcpy(&g, grph_table + 2 * mem[address + VRAM_G] + 0x400, 8);
	memcpy(&e, grph_table + 2 * mem[address + VRAM_E] + 0x600, 8);
	b += r + g + e;
	memcpy(dst, &b, 8);
#else
	UINT32 pixels[2];
	GRPHDATASET(pixels, address);
	memcpy(dst, pixels, 8);
#endif
}

static inline BOOL grph_row(UINT8 *p, UINT vc, UINT page, BOOL dirty) {
	UINT x = 0;
	UINT mask = 1 << page;
	BOOL changed = FALSE;

	while (x < TEXTXMAX) {
#if defined(GRPH_NEON)
		/* Never load across a 32 KiB plane wrap. Clean groups need no
		 * writes. Mixed groups retain every unmodified pixel. */
		if (TEXTXMAX - x >= 16 && vc <= 0x8000 - 16) {
			uint8x16_t flags = vtstq_u8(vld1q_u8(vramupdate + vc), vdupq_n_u8(mask));
			/* Every byte is now 00 or FF. Pack each adjacent pair into
			 * nibbles, then select one bit per cell in display order. */
			uint8x8_t cells = vshrn_n_u16(vreinterpretq_u16_u8(flags), 4);
			UINT64 all = 0x1111111111111111ULL;
			UINT64 bits = vget_lane_u64(vreinterpret_u64_u8(cells), 0) & all;
			if (!dirty || bits) {
				/* A few scalar cells cost less than reading and blending
				 * an entire tile. An all-dirty tile needs no old pixels. */
				if (!dirty || bits == all) {
					grph_tile(p, vc + page * VRAM_STEP, flags, FALSE);
				} else if (__builtin_popcountll(bits) > 3) {
					grph_tile(p, vc + page * VRAM_STEP, flags, TRUE);
				} else {
					do {
						UINT j = __builtin_ctzll(bits) >> 2;
						grph_store(p + j * 8, vc + j + page * VRAM_STEP);
						bits &= bits - 1;
					} while (bits);
				}
				changed = TRUE;
			}
			x += 16;
			vc = LOW15(vc + 16);
			p += 128;
			continue;
		}
#endif
		if (!dirty || (vramupdate[vc] & mask)) {
			grph_store(p, vc + page * VRAM_STEP);
			changed = TRUE;
		}
		x++;
		vc = LOW15(vc + 1);
		p += 8;
	}
	return changed;
}

static BOOL grphput_indirty0(MKGRPH mkgrph, int gpos) {

	_MKGRPH	mg;
	UINT	vad;
	UINT	remain;
	UINT	pitch;
	UINT	mul;

	mg = *mkgrph;
	vad = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 0);
	vad = LOW15(vad << 1);
	remain = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 2);
	pitch = gdc.s.para[GDC_PITCH];
	if (!(remain & (1 << 14))) {
		pitch <<= 1;
	}
	pitch &= 0xfe;
	remain = LOW14(remain) >> 4;
	mul = mg.lr;
	while(1) {
		if ((!(mg.liney & 1)) || (!(gdc.mode1 & 0x10))) {
			if (grph_row(mg.vm, vad, 0, TRUE)) {
				renewal_line[mg.liney] |= 1;
			}
		}
		mg.liney++;
		if (mg.liney >= dsync.grphymax) {
			return(TRUE);
		}
		mg.vm += TEXTXMAX * 8;
		remain--;
		if (!remain) {
			break;
		}
		mul--;
		if (!mul) {
			mul = mg.lr;
			vad = LOW15(vad + pitch);
		}
	}
	mkgrph->vm = mg.vm;
	mkgrph->liney = mg.liney;
	return(FALSE);
}

static BOOL grphput_indirty1(MKGRPH mkgrph, int gpos) {

	_MKGRPH	mg;
	UINT	vad;
	UINT	remain;
	UINT	pitch;
	UINT	mul;

	mg = *mkgrph;
	vad = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 0);
	vad = LOW15(vad << 1);
	remain = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 2);
	pitch = gdc.s.para[GDC_PITCH];
	if (!(remain & (1 << 14))) {
		pitch <<= 1;
	}
	pitch &= 0xfe;
	remain = LOW14(remain) >> 4;
	mul = mg.lr;
	while(1) {
		if ((!(mg.liney & 1)) || (!(gdc.mode1 & 0x10))) {
			if (grph_row(mg.vm, vad, 1, TRUE)) {
				renewal_line[mg.liney] |= 2;
			}
		}
		mg.liney++;
		if (mg.liney >= dsync.grphymax) {
			return(TRUE);
		}
		mg.vm += TEXTXMAX * 8;
		remain--;
		if (!remain) {
			break;
		}
		mul--;
		if (!mul) {
			mul = mg.lr;
			vad = LOW15(vad + pitch);
		}
	}
	mkgrph->vm = mg.vm;
	mkgrph->liney = mg.liney;
	return(FALSE);
}

static BOOL grphput_all0(MKGRPH mkgrph, int gpos) {

	_MKGRPH	mg;
	UINT	vad;
	UINT	remain;
	UINT	pitch;
	UINT	mul;

	mg = *mkgrph;
	vad = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 0);
	vad = LOW15(vad << 1);
	remain = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 2);
	pitch = gdc.s.para[GDC_PITCH];
	if (!(remain & (1 << 14))) {
		pitch <<= 1;
	}
	pitch &= 0xfe;
	remain = LOW14(remain) >> 4;
	mul = mg.lr;
	while(1) {
		if ((!(mg.liney & 1)) || (!(gdc.mode1 & 0x10))) {
			grph_row(mg.vm, vad, 0, FALSE);
		}
		renewal_line[mg.liney] |= 1;
		mg.liney++;
		if (mg.liney >= dsync.grphymax) {
			return(TRUE);
		}
		mg.vm += TEXTXMAX * 8;
		remain--;
		if (!remain) {
			break;
		}
		mul--;
		if (!mul) {
			mul = mg.lr;
			vad = LOW15(vad + pitch);
		}
	}
	mkgrph->vm = mg.vm;
	mkgrph->liney = mg.liney;
	return(FALSE);
}

static BOOL grphput_all1(MKGRPH mkgrph, int gpos) {

	_MKGRPH	mg;
	UINT	vad;
	UINT	remain;
	UINT	pitch;
	UINT	mul;

	mg = *mkgrph;
	vad = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 0);
	vad = LOW15(vad << 1);
	remain = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 2);
	pitch = gdc.s.para[GDC_PITCH];
	if (!(remain & (1 << 14))) {
		pitch <<= 1;
	}
	pitch &= 0xfe;
	remain = LOW14(remain) >> 4;
	mul = mg.lr;
	while(1) {
		if ((!(mg.liney & 1)) || (!(gdc.mode1 & 0x10))) {
			grph_row(mg.vm, vad, 1, FALSE);
		}
		renewal_line[mg.liney] |= 2;
		mg.liney++;
		if (mg.liney >= dsync.grphymax) {
			return(TRUE);
		}
		mg.vm += TEXTXMAX * 8;
		remain--;
		if (!remain) {
			break;
		}
		mul--;
		if (!mul) {
			mul = mg.lr;
			vad = LOW15(vad + pitch);
		}
	}
	mkgrph->vm = mg.vm;
	mkgrph->liney = mg.liney;
	return(FALSE);
}

void VRAMCALL makegrph(int page, int alldraw) {

	_MKGRPH	mg;
	int		i;

//	mg.pitch = gdc.s.para[GDC_PITCH];
//	if (!(gdc.clock & 0x80)) {
//		mg.pitch <<= 1;
//	}
//	mg.pitch &= 0xfe;
	mg.lr = (gdc.s.para[GDC_CSRFORM] & 0x1f) + 1;
	mg.liney = dsync.grph_vbp;

	if (!page) {
		mg.vm = np2_vram[0] + dsync.grphvad;
		if (!alldraw) {
			while(1) {
				if (grphput_indirty0(&mg, 0)) {
					break;
				}
				if (grphput_indirty0(&mg, 4)) {
					break;
				}
				if (np2cfg.uPD72020) {
					continue;
				}
				if (grphput_indirty0(&mg, 8)) {
					break;
				}
				if (grphput_indirty0(&mg, 12)) {
					break;
				}
			}
		}
		else {
			while(1) {
				if (grphput_all0(&mg, 0)) {
					break;
				}
				if (grphput_all0(&mg, 4)) {
					break;
				}
				if (np2cfg.uPD72020) {
					continue;
				}
				if (grphput_all0(&mg, 8)) {
					break;
				}
				if (grphput_all0(&mg, 12)) {
					break;
				}
			}
		}
		for (i=0; i<0x8000; i+=4) {
			*(UINT32 *)(vramupdate + i) &= ~0x01010101;
		}
	}
	else {
		mg.vm = np2_vram[1] + dsync.grphvad;
		if (!alldraw) {
			while(1) {
				if (grphput_indirty1(&mg, 0)) {
					break;
				}
				if (grphput_indirty1(&mg, 4)) {
					break;
				}
				if (np2cfg.uPD72020) {
					continue;
				}
				if (grphput_indirty1(&mg, 8)) {
					break;
				}
				if (grphput_indirty1(&mg, 12)) {
					break;
				}
			}
		}
		else {
			while(1) {
				if (grphput_all1(&mg, 0)) {
					break;
				}
				if (grphput_all1(&mg, 4)) {
					break;
				}
				if (np2cfg.uPD72020) {
					continue;
				}
				if (grphput_all1(&mg, 8)) {
					break;
				}
				if (grphput_all1(&mg, 12)) {
					break;
				}
			}
		}
		for (i=0; i<0x8000; i+=4) {
			*(UINT32 *)(vramupdate + i) &= ~0x02020202;
		}
	}
}

