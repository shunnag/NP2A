/*
 * NP2A port layer: font manager (CoreText). Used by the core to synthesise
 * the PC-98 character generator when no font ROM is present.
 */

#pragma once

#include <compiler.h>

enum {
	FDAT_BOLD		= 0x01,
	FDAT_PROPORTIONAL	= 0x02,
	FDAT_ALIAS		= 0x04,
	FDAT_ANSI		= 0x08
};

enum {
	FDAT_DEPTH		= 255,
	FDAT_DEPTHBIT		= 8
};

/*
 * A glyph: this header followed by width * height bytes of coverage
 * (0 = background, FDAT_DEPTH = ink), rows top to bottom with a stride of
 * width bytes.
 */
typedef struct {
	int width;
	int height;
	int pitch;
} _FNTDAT, *FNTDAT;

#ifdef __cplusplus
extern "C" {
#endif

BRESULT fontmng_init(void);
void fontmng_term(void);
void fontmng_setdeffontname(const char *name);

void *fontmng_create(int size, UINT type, const char *fontface);
void fontmng_destroy(void *hdl);

BRESULT fontmng_getsize(void *hdl, const char *string, POINT_T *pt);
BRESULT fontmng_getdrawsize(void *hdl, const char *string, POINT_T *pt);
FNTDAT fontmng_get(void *hdl, const char *string);

#ifdef __cplusplus
}
#endif
