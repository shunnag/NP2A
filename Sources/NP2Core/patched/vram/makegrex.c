#include	<compiler.h>

#if defined(SUPPORT_PC9821)

#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<vram/vram.h>
#include	<vram/scrndraw.h>
#include	<vram/dispsync.h>
#include	<vram/makegrex.h>
#include	<vram/maketext.h>


typedef struct {
	UINT8	*vm;
	UINT	liney;
	UINT	pitch;
} _MKGREX, *MKGREX;


/* One byte in vramupdate covers eight pixels in each bank. Copy
 * complete groups as a span, but leave unmodified cells untouched in
 * partially dirty groups. Neither source nor flags may cross a bank. */
static BOOL grex_row(UINT8 *dst, UINT cell, UINT pages, BOOL redraw) {
	UINT x = 0;
	UINT mask = (pages == 3) ? 0xffff : 0x7fff;
	const UINT8 *bank = vramex + ((pages == 2) ? 0x40000 : 0);
	const UINT64 bits = pages * 0x0101010101010101ULL;
	BOOL changed = FALSE;

	while (x < TEXTXMAX) {
		UINT index = LOW15(cell);
		const UINT8 *src = bank + cell * 8;
		if (TEXTXMAX - x >= 8 && index <= 0x8000 - 8) {
			UINT64 flags;
			memcpy(&flags, vramupdate + index, 8);
			flags &= bits;
			if (redraw || flags == bits) {
				memcpy(dst, src, 64);
				changed = TRUE;
			} else if (flags) {
				for (UINT j = 0; j < 8; j++) {
					if (vramupdate[index + j] & pages)
						memcpy(dst + j * 8, src + j * 8, 8);
				}
				changed = TRUE;
			}
			x += 8;
			dst += 64;
			cell = (cell + 8) & mask;
		} else {
			if (redraw || (vramupdate[index] & pages)) {
				memcpy(dst, src, 8);
				changed = TRUE;
			}
			x++;
			dst += 8;
			cell = (cell + 1) & mask;
		}
	}
	return changed;
}

/* Extended (512 KiB) mode wraps after 65536 cells and tests either
 * dirty bit. Single pages wrap after 32768 and test only their bit. */
static BOOL grphput(MKGREX mg, int gpos, UINT pages, BOOL redraw) {
	UINT mask = (pages == 3) ? 0xffff : 0x7fff;
	UINT vad = (LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos) << 1) & mask;
	UINT remain = LOADINTELWORD(gdc.s.para + GDC_SCROLL + gpos + 2);
	remain = (remain & (mask >> 1)) >> 4;
	do {
		if (grex_row(mg->vm, vad, pages, redraw))
			renewal_line[mg->liney] |= pages;
		if (++mg->liney >= dsync.grphymax) return TRUE;
		mg->vm += TEXTXMAX * 8;
		vad = (vad + mg->pitch) & mask;
	} while (--remain);
	return FALSE;
}

void VRAMCALL makegrphex(int page, int alldraw) {

	_MKGREX	mg;
	int		i;
	UINT	pages;

	mg.pitch = gdc.s.para[GDC_PITCH];
	if (!(gdc.clock & 0x80)) {
		mg.pitch <<= 1;
	}
	mg.pitch &= 0xfe;
	mg.liney = dsync.grph_vbp;

	pages = (gdc.analog & 4) ? 3 : (page ? 2 : 1);
	mg.vm = np2_vram[pages == 2] + dsync.grphvad;
	while (!grphput(&mg, 0, pages, alldraw) &&
	       !grphput(&mg, 4, pages, alldraw)) {
	}
	for (i = 0; i < 0x8000; i++) {
		vramupdate[i] &= ~pages;
	}
}
#endif

