/*
 * NP2A port layer: screen manager. The core renders into a 32-bit surface
 * owned by the port (memory order B, G, R, X, which is upstream's RGB32 on a
 * little-endian host). The facade hands that surface out as the framebuffer.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <pccore.h>
#include <scrnmng.h>
#if defined(NP2A_RS)
#include <rs_display.h>
#include <rs_voodoo2.h>
#endif

SCRNMNG scrnmng;

static SCRNSURF s_surf;
static UINT8 *s_pixels;
static size_t s_capacity;	/* bytes allocated at s_pixels */
static BOOL s_dirty;
static BOOL s_size_changed;

static void invalidate_scanout(void)
{
#if defined(SUPPORT_CIRRUS_SCANOUT)
	np2a_cirrus_invalidate();
#endif
}

#define NP2A_SCRN_BPP	32

static BRESULT ensure_capacity(int width, int height)
{
	size_t need;

	if ((width <= 0) || (height <= 0)) {
		return FAILURE;
	}
	need = (size_t)width * (size_t)height * (NP2A_SCRN_BPP / 8);
	if (need > s_capacity) {
		UINT8 *p = (UINT8 *)realloc(s_pixels, need);
		if (p == NULL) {
			return FAILURE;
		}
		memset(p + s_capacity, 0, need - s_capacity);
		s_pixels = p;
		s_capacity = need;
	}
	return SUCCESS;
}

void scrnmng_initialize(void)
{
	memset(&scrnmng, 0, sizeof(scrnmng));
	scrnmng.width = 640;
	scrnmng.height = 400;
	scrnmng.bpp = NP2A_SCRN_BPP;
}

BRESULT scrnmng_create(UINT8 mode)
{
	(void)mode;
	if (ensure_capacity(MAX(scrnmng.width, 640), MAX(scrnmng.height, 480)) != SUCCESS) {
		return FAILURE;
	}
	memset(s_pixels, 0, s_capacity);
	invalidate_scanout();
	scrnmng.bpp = NP2A_SCRN_BPP;
	scrnmng.flag = SCRNFLAG_ENABLE;
	scrnmng.enable = TRUE;
	s_dirty = TRUE;
	s_size_changed = TRUE;
	return SUCCESS;
}

void scrnmng_destroy(void)
{
	scrnmng.enable = FALSE;
	scrnmng.flag = 0;
	free(s_pixels);
	s_pixels = NULL;
	s_capacity = 0;
}

void scrnmng_getsize(int *pw, int *ph)
{
	*pw = scrnmng.width;
	*ph = scrnmng.height;
}

static void resize(int width, int height)
{
	if ((width <= 0) || (height <= 0)) {
		return;
	}
	if ((width == scrnmng.width) && (height == scrnmng.height)) {
		return;
	}
	if (ensure_capacity(width, height) != SUCCESS) {
		return;
	}
	scrnmng.width = width;
	scrnmng.height = height;
	invalidate_scanout();
	memset(s_pixels, 0, (size_t)width * (size_t)height * (NP2A_SCRN_BPP / 8));
	s_size_changed = TRUE;
	s_dirty = TRUE;
}

void scrnmng_setwidth(int posx, int width)
{
	(void)posx;
	resize(width, scrnmng.height);
}

void scrnmng_setheight(int posy, int height)
{
	(void)posy;
	resize(scrnmng.width, height);
}

void scrnmng_setsize(int posx, int posy, int width, int height)
{
	(void)posx;
	(void)posy;
	resize(width, height);
}

const SCRNSURF *scrnmng_surflock(void)
{
	if ((!scrnmng.enable) || (s_pixels == NULL)) {
		return NULL;
	}
	s_surf.ptr = s_pixels;
	s_surf.xalign = NP2A_SCRN_BPP / 8;
	s_surf.yalign = scrnmng.width * (NP2A_SCRN_BPP / 8);
	s_surf.width = scrnmng.width;
	s_surf.height = scrnmng.height;
	s_surf.bpp = NP2A_SCRN_BPP;
	s_surf.extend = 0;
	return &s_surf;
}

void scrnmng_surfunlock(const SCRNSURF *surf)
{
	(void)surf;
	invalidate_scanout();
	s_dirty = TRUE;
}

void scrnmng_update(void)
{
	s_dirty = TRUE;
}

void scrnmng_updatecursor(void)
{
}

/* Cirrus presents directly into the port surface. There is no GDI
   intermediate image to copy from either of these legacy callbacks. */
void scrnmng_blthdc(void)
{
}

void scrnmng_bltwab(void)
{
}

void scrnmng_updatefsres(void)
{
}

RGB16 scrnmng_makepal16(RGB32 pal32)
{
	return (RGB16)(((pal32.p.r >> 3) << 11) | ((pal32.p.g >> 2) << 5) | (pal32.p.b >> 3));
}

/* ---- facade side -------------------------------------------------------- */

void np2a_scrn_init(void)
{
	invalidate_scanout();
#if defined(NP2A_RS)
	rs_nd2.dirty = rs_nd2.resized = true;
	rs_v2_invalidate();
#endif
	s_dirty = TRUE;
	s_size_changed = TRUE;
}

void np2a_scrn_term(void)
{
#if defined(NP2A_RS)
	nd2_destroy(&rs_nd2);
	rs_v2_destroy();
#endif
}

void np2a_scrn_get(np2a_framebuffer *fb)
{
#if defined(NP2A_RS)
	int output = rs_v2_display(fb);
	if (output > 0) return;
	if (output < 0) {
		s_dirty = s_size_changed = TRUE;
		rs_nd2.dirty = rs_nd2.resized = true;
	}
	unsigned width, height;
	if (nd2_geometry(&rs_nd2, &width, &height)) {
		fb->pixels = (const void *)nd2_scanout(&rs_nd2);
		fb->width = width;
		fb->height = height;
		fb->bytes_per_row = width * 4;
		fb->format = NP2A_PIXEL_FORMAT_BGRX8888;
		fb->dirty = rs_nd2.dirty;
		fb->size_changed = rs_nd2.resized;
		rs_nd2.dirty = rs_nd2.resized = false;
		return;
	}
	if (rs_nd2.resized) {
		s_dirty = s_size_changed = TRUE;
		rs_nd2.resized = false;
	}
#endif
	fb->pixels = s_pixels;
	fb->width = scrnmng.width;
	fb->height = scrnmng.height;
	fb->bytes_per_row = scrnmng.width * (NP2A_SCRN_BPP / 8);
	fb->format = NP2A_PIXEL_FORMAT_BGRX8888;
	fb->dirty = s_dirty ? true : false;
	fb->size_changed = s_size_changed ? true : false;
	s_dirty = FALSE;
	s_size_changed = FALSE;
}
