#include	<compiler.h>
#include	<scrnmng.h>
#include	<vram/scrndraw.h>
#include	<vram/sdraw.h>
#include	<vram/palettes.h>
#if defined(SUPPORT_VIDEOFILTER)
#include	<vram/videofilter.h>
#endif

#if defined(SUPPORT_VIDEOFILTER)
BOOL	bVFEnable;
BOOL	bVFImport;
#endif

#if !defined(NP2_SIZE_QVGA) || defined(SIZE_VGATEST)

#if defined(SUPPORT_VIDEOFILTER)
/* Fast inline VF pixel write per BPP. Reads pre-filtered RGB from sdraw->vfDest
 * directly instead of paying VideoFilter_PutDest()'s per-call overhead.
 * 8BPP variant intentionally a no-op: original PutDest had no case for BPP=1. */
#define VFPUTPIXEL_8(ptr, x, y)   ((void)0)
#define VFPUTPIXEL_16(ptr, x, y)  do { \
		uint32_t _vp = sdraw->vfDest[(y) * sdraw->vfW + (x)]; \
		*(UINT16 *)(ptr) = (UINT16)((((_vp) & 0xF8) >> 3) | (((_vp) & 0xFC00) >> 5) | (((_vp) & 0xF80000) >> 8)); \
	} while(0)
#define VFPUTPIXEL_24(ptr, x, y)  do { \
		uint32_t _vp = sdraw->vfDest[(y) * sdraw->vfW + (x)]; \
		(ptr)[RGB24_R] = (UINT8)(((_vp) >> 16) & 0xFF); \
		(ptr)[RGB24_G] = (UINT8)(((_vp) >> 8) & 0xFF); \
		(ptr)[RGB24_B] = (UINT8)((_vp) & 0xFF); \
	} while(0)
#define VFPUTPIXEL_32(ptr, x, y)  (*(UINT32 *)(ptr) = sdraw->vfDest[(y) * sdraw->vfW + (x)])
#else
#define VFPUTPIXEL_8(ptr, x, y)   ((void)0)
#define VFPUTPIXEL_16(ptr, x, y)  ((void)0)
#define VFPUTPIXEL_24(ptr, x, y)  ((void)0)
#define VFPUTPIXEL_32(ptr, x, y)  ((void)0)
#endif

#if defined(SUPPORT_8BPP)
#define	SDSYM(sym)				sdraw8##sym
#define	SDSETPIXEL(ptr, pal)	*(ptr) = (pal) + START_PAL
#define	VFPUTPIXEL(ptr, x, y)	VFPUTPIXEL_8(ptr, x, y)
#include	<vram/sdraw.mcr>
#undef	SDSYM
#undef	SDSETPIXEL
#undef	VFPUTPIXEL
#endif

#if defined(SUPPORT_16BPP)
#define	SDSYM(sym)				sdraw16##sym
#define	SDSETPIXEL(ptr, pal)	*(UINT16 *)(ptr) = np2_pal16[(pal)]
#define	VFPUTPIXEL(ptr, x, y)	VFPUTPIXEL_16(ptr, x, y)
#include	<vram/sdraw.mcr>
#include	<vram/sdrawex.mcr>
#undef	SDSYM
#undef	SDSETPIXEL
#undef	VFPUTPIXEL
#endif

#if defined(SUPPORT_24BPP)
#define	SDSYM(sym)				sdraw24##sym
#define	SDSETPIXEL(ptr, pal)	(ptr)[RGB24_R] = np2_pal32[(pal)].p.r;	\
								(ptr)[RGB24_G] = np2_pal32[(pal)].p.g;	\
								(ptr)[RGB24_B] = np2_pal32[(pal)].p.b
#define	VFPUTPIXEL(ptr, x, y)	VFPUTPIXEL_24(ptr, x, y)
#include	<vram/sdraw.mcr>
#include	<vram/sdrawex.mcr>
#undef	SDSYM
#undef	SDSETPIXEL
#undef	VFPUTPIXEL
#endif

#if defined(SUPPORT_32BPP)
#define	SDSYM(sym)				sdraw32##sym
#define	SDSETPIXEL(ptr, pal)	*(UINT32 *)(ptr) = np2_pal32[(pal)].d
#define	VFPUTPIXEL(ptr, x, y)	VFPUTPIXEL_32(ptr, x, y)
#include	<vram/sdraw.mcr>
#include	<vram/sdrawex.mcr>
#undef	SDSYM
#undef	SDSETPIXEL
#undef	VFPUTPIXEL
#endif


// ----

static const SDRAWFN *tbl[] = {
#if defined(SUPPORT_8BPP)
			sdraw8p,
#else
			NULL,
#endif
#if defined(SUPPORT_16BPP)
			sdraw16p,
#else
			NULL,
#endif
#if defined(SUPPORT_24BPP)
			sdraw24p,
#else
			NULL,
#endif
#if defined(SUPPORT_32BPP)
			sdraw32p,
#else
			NULL,
#endif

#if defined(SUPPORT_NORMALDISP)
#if defined(SUPPORT_8BPP)
			sdraw8n,
#else
			NULL,
#endif
#if defined(SUPPORT_16BPP)
			sdraw16n,
#else
			NULL,
#endif
#if defined(SUPPORT_24BPP)
			sdraw24n,
#else
			NULL,
#endif
#if defined(SUPPORT_32BPP)
			sdraw32n,
#else
			NULL,
#endif
#endif
};

#if (defined(SUPPORT_32BPP) || defined(SUPPORT_16BPP)) && defined(__aarch64__) && defined(__clang__)
#define SD_PACKED_NEON
#include <arm_neon.h>

/* Deinterleave sixteen palette entries. The same table lookups
 * preserve the packed bytes of RGB16 or RGB32, including padding. */
static inline uint8x16x4_t sd_colors(const UINT8 *src, int bytes) {
	if (bytes == 2) {
		uint8x16x2_t c = vld2q_u8(src);
		uint8x16x4_t v = {0};
		v.val[0] = c.val[0];
		v.val[1] = c.val[1];
		return v;
	}
	return vld4q_u8(src);
}

static inline void sd_pixels(UINT8 *dst, uint8x16_t indices, const uint8x16x4_t *pal, int bytes) {
	if (bytes == 2) {
		uint8x16x2_t out;
		out.val[0] = vqtbl1q_u8(pal->val[0], indices);
		out.val[1] = vqtbl1q_u8(pal->val[1], indices);
		vst2q_u8(dst, out);
	} else {
		uint8x16x4_t out;
#pragma clang loop unroll(full)
		for (int c = 0; c < 4; c++) {
			out.val[c] = vqtbl1q_u8(pal->val[c], indices);
		}
		vst4q_u8(dst, out);
	}
}

/* The normal decoder repeats each of eight text colours across
 * sixteen graphics entries. Check all packed bytes on every palette
 * change. Keep exact indexed lookup if even one entry differs. */
static inline BOOL sd_uniform_text(const UINT8 *palette, int bytes) {
	for (int i = 0; i < 8; ++i) {
		const UINT8 *row = palette + bytes * (NP2PAL_TEXT2 + i * 16);
		if (memcmp(row, row + bytes, 15 * bytes)) return FALSE;
	}
	return TRUE;
}

static inline void sd_overlay(UINT8 *dst, uint8x16_t key, const uint8x16x4_t *graphics,
                              const uint8x16x4_t *text, int bytes) {
	/* TBL chooses the text colour by row. TBX replaces indices
	 * 0..15 with the exact graphics colour, keeping other lanes. */
	uint8x16_t high = key >> 4;
	uint8x16x4_t out;
#pragma clang loop unroll(full)
	for (int i = 0; i < 4; ++i) {
		if (i < bytes) {
			uint8x16_t fg = vqtbl1q_u8(text->val[i], high);
			out.val[i] = vqtbx1q_u8(fg, graphics->val[i], key);
		}
	}
	if (bytes == 2) {
		uint8x16x2_t pair = {{out.val[0], out.val[1]}};
		vst2q_u8(dst, pair);
	} else {
		vst4q_u8(dst, out);
	}
}

enum { SD_TEXT = 1, SD_GRAPHICS = 2, SD_BOTH = 3, SD_INTERLEAVE = 4 };

static inline __attribute__((always_inline)) void sd_draw_span(
	SDRAW s, int maxy, int mode, const UINT8 *palette, int bytes) {
	int both = (mode & 3) == SD_BOTH;
	int interleave = mode & SD_INTERLEAVE;
	int x;
	UINT8 text_colors[16 * 4] = {0};
	const UINT8 *text;
	uint8x16x4_t graphics, characters, odd;

#if defined(SUPPORT_VIDEOFILTER)
	if (bVFEnable) {
		tbl[bytes - 1][mode](s, maxy);
		return;
	}
#endif
	/* Re-read at every raster boundary. No palette state survives a call. */
	graphics = sd_colors(palette + bytes * NP2PAL_GRPH, bytes);
	odd = sd_colors(palette + bytes * NP2PAL_TEXT, bytes);
	for (int i = 0; i <= 8; i++) {
		memcpy(text_colors + bytes * i, palette + bytes * (NP2PAL_GRPH + i * 16), bytes);
	}
	characters = sd_colors(text_colors, bytes);
	BOOL uniform = both && sd_uniform_text(palette, bytes);
	do {
		if (s->dirty[s->y]) {
			for (x = 0; x < s->width; x += 16) {
				uint8x16_t key, overlay;
				UINT8 *dst = s->dst + bytes * x;
				memcpy(&key, s->src + x, 16);
				if (both) {
					memcpy(&overlay, s->src2 + x, 16);
					/* Saturation sends large sums to the exact scalar
					 * lookup below, instead of wrapping their index. */
					key = vqaddq_u8(key, overlay);
				}
				if (vmaxvq_u8(key) < 16) {
					sd_pixels(dst, key, &graphics, bytes);
				} else if (!vmaxvq_u8(key & 15) && vmaxvq_u8(key) <= 128) {
					sd_pixels(dst, key >> 4, &characters, bytes);
				} else if (uniform && vmaxvq_u8(key) < 9 * 16) {
					sd_overlay(dst, key, &graphics, &characters, bytes);
				} else {
					/* Mixed blocks retain the original summed indices. */
					int i;
					for (i = 0; i < 16; i++) {
						int index = s->src[x + i] + (both ? s->src2[x + i] : 0);
						memcpy(dst + bytes * i, palette + bytes * (NP2PAL_GRPH + index), bytes);
					}
				}
			}
		}
		s->src += SURFACE_WIDTH;
		if (both) s->src2 += SURFACE_WIDTH;
		s->dst += s->yalign;
		s->y++;
		if (interleave) {
			if (s->dirty[s->y]) {
				text = both ? s->src2 : s->src;
				for (x = 0; x < s->width; x += 16) {
					uint8x16_t key = vdupq_n_u8(0);
					if ((mode & 3) != SD_GRAPHICS) {
						memcpy(&key, text + x, 16);
					}
					sd_pixels(s->dst + bytes * x, key >> 4, &odd, bytes);
				}
			}
			s->src += SURFACE_WIDTH;
			if (both) s->src2 += SURFACE_WIDTH;
			s->dst += s->yalign;
			s->y++;
		}
	} while (s->y < maxy);
}

static void sd_draw(SDRAW s, int y, int mode) {
#if defined(SUPPORT_16BPP)
	if (s->xalign == 2) {
		sd_draw_span(s, y, mode, (const UINT8 *)np2_pal16, 2);
		return;
	}
#endif
#if defined(SUPPORT_32BPP)
	sd_draw_span(s, y, mode, (const UINT8 *)np2_pal32, 4);
#endif
}

static void SCRNCALL sd_one(SDRAW s, int y)  { sd_draw(s, y, SD_TEXT); }
static void SCRNCALL sd_both(SDRAW s, int y) { sd_draw(s, y, SD_BOTH); }
static void SCRNCALL sd_ti(SDRAW s, int y)   { sd_draw(s, y, SD_TEXT | SD_INTERLEAVE); }
static void SCRNCALL sd_gi(SDRAW s, int y)   { sd_draw(s, y, SD_GRAPHICS | SD_INTERLEAVE); }
static void SCRNCALL sd_2i(SDRAW s, int y)   { sd_draw(s, y, SD_BOTH | SD_INTERLEAVE); }

#if defined(SUPPORT_16BPP)
static const SDRAWFN sd_packed16[] = {
	sdraw16p_0, sd_one, sd_one, sd_both,
	sdraw16p_0, sd_ti, sd_gi, sd_2i,
	sdraw16p_0, sd_ti, sdraw16p_gie, sdraw16p_2ie,
#if defined(SUPPORT_CRT15KHZ)
	sdraw16p_0, sdraw16p_1d, sdraw16p_1d, sdraw16p_2d,
#endif
};
#endif
#if defined(SUPPORT_32BPP)
static const SDRAWFN sd_packed32[] = {
	sdraw32p_0, sd_one, sd_one, sd_both,
	sdraw32p_0, sd_ti, sd_gi, sd_2i,
	sdraw32p_0, sd_ti, sdraw32p_gie, sdraw32p_2ie,
#if defined(SUPPORT_CRT15KHZ)
	sdraw32p_0, sdraw32p_1d, sdraw32p_1d, sdraw32p_2d,
#endif
};
#endif
#endif

const SDRAWFN *sdraw_getproctbl(const SCRNSURF *surf) {

	int		proc;

	proc = ((surf->bpp >> 3) - 1) & 3;
#if defined(SUPPORT_NORMALDISP)
	if (surf->extend) {
		proc += 4;
	}
#endif
#if defined(SD_PACKED_NEON) && defined(SUPPORT_16BPP)
	if (proc == 1 && surf->bpp == 16 && surf->xalign == 2 && !(surf->width & 15)) {
		return sd_packed16;
	}
#endif
#if defined(SD_PACKED_NEON) && defined(SUPPORT_32BPP)
	if (proc == 3 && surf->bpp == 32 && surf->xalign == 4 && !(surf->width & 15)) {
		return sd_packed32;
	}
#endif
	return(tbl[proc]);
}


// ---- PC-9821

#if defined(SUPPORT_PC9821)

#if defined(SUPPORT_32BPP) && defined(__aarch64__) && defined(__clang__)
/* 256-colour mode has byte-sized indices. Expand contiguous pixels
 * without a per-pixel stride or a text test on clear overlay spans. */
static void sd_extended(SDRAW s, int maxy, BOOL both) {
#if defined(SUPPORT_VIDEOFILTER)
	if (bVFEnable) {
		sdraw32pex[both ? 3 : 2](s, maxy);
		return;
	}
#endif
	do {
		if (s->dirty[s->y]) {
			for (int x = 0; x < s->width; x += 8) {
				UINT64 overlay = 0;
				if (both) memcpy(&overlay, s->src2 + x, 8);
				if (!overlay) {
#pragma clang loop unroll(full)
					for (int i = 0; i < 8; i++) {
						int col = s->src[x + i] + NP2PAL_GRPHEX;
						memcpy(s->dst + (x + i) * 4, &np2_pal32[col], 4);
					}
				} else {
					for (int i = 0; i < 8; i++) {
						int text = s->src2[x + i];
						int col = text ? (text >> 4) + NP2PAL_TEXTEX
						               : s->src[x + i] + NP2PAL_GRPHEX;
						memcpy(s->dst + (x + i) * 4, &np2_pal32[col], 4);
					}
				}
			}
		}
		s->src += SURFACE_WIDTH;
		if (both) s->src2 += SURFACE_WIDTH;
		s->dst += s->yalign;
	} while (++s->y < maxy);
}

static void SCRNCALL sd_exg(SDRAW s, int y) { sd_extended(s, y, FALSE); }
static void SCRNCALL sd_ex2(SDRAW s, int y) { sd_extended(s, y, TRUE); }

static const SDRAWFN sd_extended32[] = {
	sdraw32pex_0, sdraw32pex_t, sd_exg, sd_ex2,
};
#endif

static const SDRAWFN *tblex[] = {
			NULL,
#if defined(SUPPORT_16BPP)
			sdraw16pex,
#else
			NULL,
#endif
#if defined(SUPPORT_24BPP)
			sdraw24pex,
#else
			NULL,
#endif
#if defined(SUPPORT_32BPP)
			sdraw32pex,
#else
			NULL,
#endif

#if defined(SUPPORT_NORMALDISP)
			NULL,
#if defined(SUPPORT_16BPP)
			sdraw16nex,
#else
			NULL,
#endif
#if defined(SUPPORT_24BPP)
			sdraw24nex,
#else
			NULL,
#endif
#if defined(SUPPORT_32BPP)
			sdraw32nex,
#else
			NULL,
#endif
#endif
};

const SDRAWFN *sdraw_getproctblex(const SCRNSURF *surf) {

	int		proc;

	proc = ((surf->bpp >> 3) - 1) & 3;
#if defined(SUPPORT_NORMALDISP)
	if (surf->extend) {
		proc += 4;
	}
#endif
#if defined(SUPPORT_32BPP) && defined(__aarch64__) && defined(__clang__)
	if (proc == 3 && surf->bpp == 32 && surf->xalign == 4 && !(surf->width & 7)) {
		return sd_extended32;
	}
#endif
	return(tblex[proc]);
}
#endif

#endif

