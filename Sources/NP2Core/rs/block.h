// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_BLOCK_H
#define NP2A_RS_BLOCK_H
#include "isa.h"
#include "host.h"

// Decoded blocks contain values, not pointers to guest memory. No block
// crosses a page or an IP wrap, and no device call can return into one.
enum { RS_MAX_OPS = 24, RS_MAX_BYTES = 112 };
typedef struct {
    uint32_t tag;
    uint8_t mode, size, count, heat;
    uint8_t original[RS_MAX_BYTES];
    RSOp op[RS_MAX_OPS];
} RSBlock;
#endif
