// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_BLOCK_H
#define NP2A_RS_BLOCK_H
#include "isa.h"
#include "host.h"

// Decoded blocks contain values, not pointers to guest memory. No block
// crosses a mapping or IP wrap, and no device call can return into one.
enum { RS_MAX_OPS = 24, RS_MAX_BYTES = 112, RS_MAX_MEMORY = 8 };
typedef struct {
    RSNative native;
    uint32_t generation;
    uint16_t minimum, bytes;
    uint8_t count, size, writer, loop;
    uint8_t nmem, memory[RS_MAX_MEMORY];
    bool video, conditional, requires_if, locked;
    uint8_t path; // RSPath for linked fragments, zero for loop traces
    uint8_t bank, vector_inputs, vector_outputs, extensions;
    bool saturates, promoted, cursor, xmm, floating, checked;
    uint8_t escape, escape_pc; // index and byte offset of an early Jcc, zero if absent
} RSPlan;
typedef struct {
    uint32_t tag;
    uint8_t mode, size, count, heat;
    RSPlan plan;
    uint8_t original[RS_MAX_BYTES];
    RSOp op[RS_MAX_OPS];
} RSBlock;
#endif
