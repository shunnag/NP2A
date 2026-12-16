/*
 * NP2A port layer: sound manager. See np2a_soundmng.c for how samples move
 * from the core to the host audio thread.
 */

#ifndef NP2A_SOUNDMNG_H
#define NP2A_SOUNDMNG_H

#include <compiler.h>

enum {
	SOUND_PCMSEEK,
	SOUND_PCMSEEK1,
	SOUND_RELAY1,
	SOUND_MAXPCM
};

#ifdef __cplusplus
extern "C" {
#endif

UINT soundmng_create(UINT rate, UINT ms);
void soundmng_destroy(void);
void soundmng_reset(void);
void soundmng_play(void);
void soundmng_stop(void);
void soundmng_sync(void);
void soundmng_setreverse(BOOL reverse);

BRESULT soundmng_pcmplay(UINT num, BOOL loop);
void soundmng_pcmstop(UINT num);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_SOUNDMNG_H */
