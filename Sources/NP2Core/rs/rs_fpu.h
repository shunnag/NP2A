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

// The entire store must be ordinary, writable RAM before using 9002.
void rs_x87_store_ram(unsigned char *p, unsigned bytes, unsigned integer, unsigned pop);
int rs_x87_compare(unsigned left, unsigned right, unsigned quiet);

#ifdef __cplusplus
}
#endif
#endif
