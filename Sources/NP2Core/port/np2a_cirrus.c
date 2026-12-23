/*
 * Packed Cirrus scanout. Compare visible bytes, including any CRTC
 * panning, on every refresh. The device's write hint alone misses some
 * updates during Windows 2000 mode switches. Never skip device work.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#define NP2A_PORT_SOURCE 1
#include <compiler.h>

#if defined(SUPPORT_CIRRUS_SCANOUT)
#include <pccore.h>
#include <scrnmng.h>
#include <wab/wab.h>
#include <wab/cirrus_vga_extern.h>

/* The hardware cursor uses two one-bit planes. At 32x32 they follow
   one another. At 64x64 the planes are interleaved by row. */
typedef struct {
	int x, y, width, height;
	UINT32 color[2];
	UINT8 bits[1024];
} Cursor;

static struct {
	int depth;
	UINT8 palette[768];
	UINT32 colors[256];
	Cursor cursor;
} previous;

void np2a_cirrus_invalidate(void)
{
	previous.depth = 0;
}

static inline UINT32 expand6(UINT32 c)
{
	c &= 63;
	return (c << 2) | (c >> 4);
}

static inline UINT32 rgb(const UINT8 *entry)
{
	return (expand6(entry[0]) << 16) | (expand6(entry[1]) << 8) | expand6(entry[2]);
}

static void snapshot_cursor(Cursor *cursor, const CIRRUS_SCANOUT *frame)
{
	int w = frame->arrow ? 16 : frame->cursor_size;
	int h = frame->arrow ? 32 : w;
	if ((w != 32 && w != 64 && !frame->arrow) ||
	    frame->cursor_x <= -w || frame->cursor_x >= frame->width ||
	    frame->cursor_y <= -h || frame->cursor_y >= frame->height) return;
	if (frame->arrow) {
		memcpy(cursor->bits, frame->arrow, 16 * 32);
	} else {
		if (!frame->cursor_palette || frame->cursor_limit < 16384 ||
		    frame->cursor_limit > frame->size) return;
		UINT32 bank = frame->cursor_bank & (w == 64 ? 0x3c : 0x3f);
		UINT32 offset = frame->cursor_limit - 16384 + bank * 256;
		memcpy(cursor->bits, frame->vram + offset, w == 64 ? 1024 : 256);
		cursor->color[0] = rgb(frame->cursor_palette);
		cursor->color[1] = rgb(frame->cursor_palette + 15 * 3);
	}
	cursor->width = w;
	cursor->height = h;
	cursor->x = frame->cursor_x;
	cursor->y = frame->cursor_y;
}

static inline int covers(const Cursor *cursor, int y)
{
	return (unsigned)(y - cursor->y) < (unsigned)cursor->height;
}

static void draw_cursor(UINT32 *line, int width, int y, const Cursor *cursor)
{
	int start = MAX(0, -cursor->x);
	int end = MIN(cursor->width, width - cursor->x);
	int row = y - cursor->y;
	if (cursor->width == 16) {
		for (int x = start; x < end; ++x) {
			UINT8 value = cursor->bits[row * 16 + x];
			if (value) line[cursor->x + x] = value == 1 ? 0 : 0xffffff;
		}
		return;
	}
	const UINT8 *low = cursor->bits + row * (cursor->width == 64 ? 16 : 4);
	const UINT8 *high = low + (cursor->width == 64 ? 8 : 128);
	for (int x = start; x < end; ++x) {
		UINT8 mask = 0x80 >> (x & 7);
		UINT32 *pixel = &line[cursor->x + x];
		int select = (low[x >> 3] & mask) != 0;
		if (high[x >> 3] & mask) *pixel = cursor->color[select];
		else if (select) *pixel ^= 0xffffff;
	}
}

static inline UINT32 expand5(UINT32 c)
{
	return (c << 3) | (c >> 2);
}

/* Rows in the shadow are tightly packed, little endian. No unaligned
   guest address is ever dereferenced as a wider integer. */
static void convert(UINT32 *dst, const UINT8 *src, int width, int depth)
{
	switch (depth) {
	case 8:
		for (int x = 0; x < width; ++x) dst[x] = previous.colors[src[x]];
		break;
	case 15:
	case 16:
		for (int x = 0; x < width; ++x) {
			UINT16 p;
			memcpy(&p, src + x * 2, sizeof(p));
			UINT32 red = expand5((p >> (depth - 5)) & 31);
			UINT32 green = depth == 15 ? expand5((p >> 5) & 31) : expand6(p >> 5);
			dst[x] = (red << 16) | (green << 8) | expand5(p & 31);
		}
		break;
	case 24:
		for (int x = 0; x < width; ++x, src += 3)
			dst[x] = src[0] | ((UINT32)src[1] << 8) | ((UINT32)src[2] << 16);
		break;
	case 32:
		memcpy(dst, src, (size_t)width * 4);
		break;
	}
}

void cirrus_scanout(const CIRRUS_SCANOUT *frame)
{
	/* The upstream WAB allocation can hold WAB_MAX_WIDTH * WAB_MAX_HEIGHT
	   32-bit pixels. Reuse it as a shadow of the visible, unconverted VRAM. */
	UINT8 *shadow = (UINT8 *)np2wabwnd.pBuffer;
	int width = frame->width, height = frame->height, depth = frame->depth;
	if (!shadow || !frame->vram || width < 1 || width > WAB_MAX_WIDTH ||
	    height < 1 || height > WAB_MAX_HEIGHT || frame->pitch <= 0 ||
	    (depth != 8 && depth != 15 && depth != 16 && depth != 24 && depth != 32) ||
	    (depth == 8 && !frame->palette) ||
	    frame->size < CIRRUS_VRAM_SIZE_1MB || frame->size > CIRRUS_VRAM_SIZE ||
	    (frame->size & (frame->size - 1))) return;
	np2wab.realWidth = width;
	np2wab.realHeight = height;
	if (np2wab.wndWidth != width || np2wab.wndHeight != height)
		np2wab_setScreenSizeMT(width, height);
	scrnmng_setsize(0, 0, width, height);
	const SCRNSURF *surface = scrnmng_surflock();
	if (!surface || surface->width != width || surface->height != height) return;

	int repaint = depth != previous.depth;
	if (depth == 8 && (repaint || memcmp(frame->palette, previous.palette, 768))) {
		memcpy(previous.palette, frame->palette, 768);
		for (int i = 0; i < 256; ++i) previous.colors[i] = rgb(frame->palette + i * 3);
		repaint = 1;
	}
	np2wab.paletteChanged = 0;
	Cursor cursor = {0};
	snapshot_cursor(&cursor, frame);
	int moved = memcmp(&cursor, &previous.cursor, sizeof(cursor)) != 0;
	int changed = 0;
	UINT32 stride = (depth + 7) / 8;
	UINT32 bytes = (UINT32)width * stride;
	UINT32 offset = frame->start;
	for (int y = 0; y < height; ++y, shadow += bytes, offset += frame->pitch) {
		UINT32 pos = offset & (frame->size - 1);
		UINT32 first = MIN(bytes, frame->size - pos);
		const UINT8 *row = frame->vram + pos;
		int under_cursor = covers(&cursor, y);
		UINT32 *dst = (UINT32 *)(surface->ptr + y * surface->yalign);
		if (repaint || memcmp(shadow, row, first) ||
		    (first < bytes && memcmp(shadow + first, frame->vram, bytes - first))) {
			memcpy(shadow, row, first);
			if (first < bytes) memcpy(shadow + first, frame->vram, bytes - first);
			convert(dst, shadow, width, depth);
		} else {
			if (!moved) continue;
			/* VRAM is unchanged. Restore just the old cursor span,
			   including inverted pixels, before drawing the new one.
			   The two spans can overlap even if only the mask changed. */
			const Cursor *old = &previous.cursor;
			if (covers(old, y)) {
				int left = MAX(0, old->x);
				int right = MIN(width, old->x + old->width);
				convert(dst + left, shadow + left * stride, right - left, depth);
			} else if (!under_cursor) continue;
		}
		if (under_cursor) draw_cursor(dst, width, y, &cursor);
		changed = 1;
	}
	/* As in the GDC path, unlocking marks a completed write. A read-only
	   comparison must not trigger another framebuffer upload. */
	if (changed) scrnmng_surfunlock(surface);
	previous.depth = depth;
	previous.cursor = cursor;
}
#endif
