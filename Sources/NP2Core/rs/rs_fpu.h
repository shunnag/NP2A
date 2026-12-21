// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_FPU_H
#define NP2A_RS_FPU_H

#ifdef __cplusplus
extern "C" {
#endif

// Synchronise the arithmetic library with the active CPU's x87 control word.
void rs_x87_select(void);

// Use NP2kai's own host conversions and stack effects (patch 0101).
void rs_x87_trig(unsigned modrm);

#ifdef __cplusplus
}
#endif
#endif
