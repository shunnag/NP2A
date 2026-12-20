// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_WORKERS_H
#define NP2A_RS_WORKERS_H
#include <stdbool.h>
#include <stddef.h>

// One producer, synchronous fan-out, no captured ownership. Returning
// false means no function ran. A caller can retry with dispatch_apply.
bool rs_workers(unsigned count, void *context, void (*run)(void *, size_t));
void rs_workers_stop(void);
#endif
