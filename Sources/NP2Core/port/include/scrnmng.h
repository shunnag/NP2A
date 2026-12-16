/*
 * NP2A port layer: screen manager. The core draws into a 32-bit surface owned
 * by the port; the facade exposes it as the framebuffer.
 */

#ifndef NP2A_SCRNMNG_H
#define NP2A_SCRNMNG_H

#include <compiler.h>

#include <embed/vramhdl.h>
#include <vram/scrndraw.h>

enum {
	RGB24_B	= 2,
	RGB24_G	= 1,
	RGB24_R	= 0
};

typedef struct {
	UINT8	*ptr;
	int	xalign;
	int	yalign;
	int	width;
	int	height;
	UINT	bpp;
	int	extend;
} SCRNSURF;

typedef struct {
	BOOL	enable;
	int	width;
	int	height;
	int	bpp;
	int	flag;
} SCRNMNG;

enum {
	SCRNMODE_FULLSCREEN	= 0x01,
	SCRNMODE_HIGHCOLOR	= 0x02,
	SCRNMODE_ROTATE		= 0x10,
	SCRNMODE_ROTATEDIR	= 0x20,
	SCRNMODE_ROTATELEFT	= (SCRNMODE_ROTATE + 0),
	SCRNMODE_ROTATERIGHT	= (SCRNMODE_ROTATE + SCRNMODE_ROTATEDIR),
	SCRNMODE_ROTATEMASK	= 0x30
};

enum {
	SCRNFLAG_FULLSCREEN	= 0x01,
	SCRNFLAG_HAVEEXTEND	= 0x02,
	SCRNFLAG_ENABLE		= 0x80
};

#ifdef __cplusplus
extern "C" {
#endif

extern SCRNMNG scrnmng;

void scrnmng_initialize(void);
BRESULT scrnmng_create(UINT8 mode);
void scrnmng_destroy(void);

void scrnmng_getsize(int *pw, int *ph);
void scrnmng_setwidth(int posx, int width);
void scrnmng_setheight(int posy, int height);
void scrnmng_setsize(int posx, int posy, int width, int height);
const SCRNSURF *scrnmng_surflock(void);
void scrnmng_surfunlock(const SCRNSURF *surf);
void scrnmng_update(void);
void scrnmng_updatecursor(void);
void scrnmng_blthdc(void);
void scrnmng_bltwab(void);
void scrnmng_updatefsres(void);

#define scrnmng_setextend(e)
#define scrnmng_isfullscreen()	(0)
#define scrnmng_haveextend()	(0)
#define scrnmng_getbpp()	(32)
#define scrnmng_allflash()
#define scrnmng_palchanged()

RGB16 scrnmng_makepal16(RGB32 pal32);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_SCRNMNG_H */
