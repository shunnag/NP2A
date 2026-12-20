/* NP2Kai glue for madscient/ymfm-fix. Copyright (c) 2026 shunnag. MIT. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct np2_ymfm np2_ymfm;
enum np2_ymfm_model {
	NP2_YM2203, NP2_YM2608, NP2_YMF288, NP2_YM3438
};

/* Only synthesis crosses this boundary. NP2 owns the I/O ports, events,
 * IRQs, ADPCM memory, external rhythm samples and final clipping. */
enum { NP2_FM_CENTER, NP2_FM_LEFT, NP2_FM_RIGHT };
typedef struct {
	uint8_t fm, ssg;             /* 0..128 */
	uint8_t stereo, extended;    /* board mode, independent of register 29h */
	uint8_t vr_left, vr_right;   /* Speak Board crossfeed */
	uint8_t speak_board;         /* SSG mixer profile, regardless of VR */
	uint8_t split;               /* fixed FM/SSG routing on YM2203 boards */
} np2_ymfm_mix;

np2_ymfm *np2_ymfm_create(enum np2_ymfm_model model, uint32_t rate);
void np2_ymfm_destroy(np2_ymfm *chip);
void np2_ymfm_write(np2_ymfm *chip, uint16_t reg, uint8_t value);
void np2_ymfm_timer_a(np2_ymfm *chip);
void np2_ymfm_render(np2_ymfm *chip, int32_t *stereo, uint32_t count, const np2_ymfm_mix *mix);

/* The view returned by save lasts until the next save/load or destruction. */
uint32_t np2_ymfm_save(np2_ymfm *chip, const uint8_t **data);
int np2_ymfm_load(np2_ymfm *chip, const uint8_t *data, uint32_t size);
extern int np2_ymfm_needs_fmgen;
void np2_ymfm_restore_registers(np2_ymfm *chip, const uint8_t *reg, const uint8_t *keys, int reverse);
enum { NP2_YMFM_STATE_MAX = 32768 };

#ifdef __cplusplus
}
#endif
