// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_NPJOY_H
#define NP2A_RS_NPJOY_H
#include <stdint.h>

extern uint8_t rs_joy_requested;
void rs_joy_bind(void);
// One atomic sample from the controller, independent of sound-board mapping.
uint8_t rs_joy_sample(uint16_t *x, uint16_t *y);
#endif
