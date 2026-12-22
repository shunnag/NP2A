/*
 * Interface to the optional portable scanout in wab/cirrus_vga.c.
 * All pointers are borrowed for the duration of the synchronous call.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#ifndef NP2A_CIRRUS_SCANOUT_H
#define NP2A_CIRRUS_SCANOUT_H

#define SUPPORT_CIRRUS_SCANOUT

typedef struct {
	int width, height, depth, pitch;   /* pitch in bytes, including padding */
	UINT32 start, size;               /* byte offset, addressable VRAM bytes */
	const UINT8 *vram, *palette;       /* 256 RGB triples, six bits per channel */
	int cursor_x, cursor_y, cursor_size;
	UINT32 cursor_bank, cursor_limit;
	const UINT8 *cursor_palette;       /* hidden DAC, entries 0 and 15 */
	const UINT8 *arrow;                /* optional 16 x 32 fallback */
} CIRRUS_SCANOUT;

#ifdef __cplusplus
extern "C" {
#endif
void cirrus_scanout(const CIRRUS_SCANOUT *frame);
void np2a_cirrus_invalidate(void);
#ifdef __cplusplus
}
#endif
#endif
