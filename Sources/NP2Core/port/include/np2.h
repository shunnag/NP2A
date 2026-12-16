/*
 * NP2A port layer: port-wide configuration and globals referenced by the core.
 */

#ifndef NP2A_NP2_H
#define NP2A_NP2_H

#include <compiler.h>

/*
 * Port-side settings (the counterpart of other ports' NP2OSCFG). Kept small;
 * fields are added as the frontend needs them.
 */
typedef struct {
	UINT8	KEYBOARD;	/* host keyboard layout (unused for now) */
	UINT8	resume;		/* save/restore state on terminate/initialise */
	UINT8	readonly;	/* do not write the INI file */
} NP2OSCFG;

#ifdef __cplusplus
extern "C" {
#endif

extern NP2OSCFG np2oscfg;

/* path of the INI file; the WAB code stores its window settings there too */
extern char modulefile[MAX_PATH];

#ifdef __cplusplus
}
#endif

#endif /* NP2A_NP2_H */
