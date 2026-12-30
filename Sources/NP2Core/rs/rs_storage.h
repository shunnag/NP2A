// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_STORAGE_H
#define NP2A_RS_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

extern uint8_t rs_stor_requested;
extern bool rs_stor_active;

struct TagStatFlagHandle;
void rs_stor_reset(void);
void rs_stor_bind(void);
bool rs_stor_save(struct TagStatFlagHandle *file);
bool rs_stor_load(struct TagStatFlagHandle *file, unsigned size, bool restore);
#endif
