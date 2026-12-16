/*
 * NP2A port layer: joystick. The frontend reports the pad state through
 * np2a_joystick_set() (np2a_misc.c).
 */

#ifndef NP2A_JOYMNG_H
#define NP2A_JOYMNG_H

#include <compiler.h>

#define JOY_NAXIS		2
#define JOY_NBUTTON		4
#define JOY_AXIS_INVALID	0xff
#define JOY_BUTTON_INVALID	0xff
#define JOY_NAXIS_MAX		(JOY_AXIS_INVALID - 1)
#define JOY_NBUTTON_MAX		(JOY_BUTTON_INVALID - 1)

enum {
	JOY_UP_BIT		= (1 << 0),
	JOY_DOWN_BIT		= (1 << 1),
	JOY_LEFT_BIT		= (1 << 2),
	JOY_RIGHT_BIT		= (1 << 3),
	JOY_RAPIDBTN1_BIT	= (1 << 4),
	JOY_RAPIDBTN2_BIT	= (1 << 5),
	JOY_BTN1_BIT		= (1 << 6),
	JOY_BTN2_BIT		= (1 << 7)
};

#ifdef __cplusplus
extern "C" {
#endif

REG8 joymng_getstat(void);
REG8 joymng_available(void);
void joymng_initialize(void);
void joymng_deinitialize(void);
void joymng_sync(void);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_JOYMNG_H */
