// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_PARALLEL_H
#define NP2A_RS_PARALLEL_H
#include "machine.h"
#include "block.h"
#include "apic.h"

// The scheduler owns all machine state. A batch either advances every
// running CPU through private work, or leaves all guest state unchanged.
enum { RS_QUANTUM = 1024 };
extern const RSBlock *rs_backedge[RS_CPUS];
int32_t rs_batch(I386STAT *cpu[], int32_t ahead[], unsigned count, int32_t window);
void rs_batch_start(void);
#endif
