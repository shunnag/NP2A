// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_WORKERS_H
#define NP2A_RS_WORKERS_H
#include <stdbool.h>
#include <stddef.h>

// One producer, synchronous fan-out, no captured ownership. Returning
// false means no function ran. A caller can retry with dispatch_apply.
bool rs_workers(unsigned count, void *context, void (*run)(void *, size_t));
// Advisory only. The producer may reuse a majority of awake helpers
// for a short group. Never grants ownership of a job or its storage.
bool rs_workers_ready(unsigned count);
void rs_workers_stop(void);
#endif
