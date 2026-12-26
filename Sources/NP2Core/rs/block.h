// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_BLOCK_H
#define NP2A_RS_BLOCK_H
#include "isa.h"
#include "host.h"

// Decoded blocks contain values, not pointers to guest memory. No block
// crosses a mapping or IP wrap, and no device call can return into one.
enum { RS_MAX_OPS = 24, RS_MAX_BYTES = 112, RS_MAX_MEMORY = 8 };
// Optional leaf in a linked x87 block. Masks are relative to entry TOP.
// Architectural state changes only at the success edge.
typedef struct {
    RSNative run;
    uint16_t clocks, written;
    uint8_t precision, required, empty, live, access, last, data, top, ip;
    uint8_t status_tail;
    bool popped, arithmetic, clears_c1, compare;
} RSX87Plan;
typedef struct {
    RSNative native;
    uint32_t generation;
    uint16_t minimum, bytes;
    uint8_t count, size, writer, loop;
    uint8_t nmem, memory[RS_MAX_MEMORY];
    bool video, conditional, requires_if, locked, reads_flags, emms;
    uint8_t chain_ram; // required access mask (rs_access)
    uint8_t path; // RSPath for linked fragments, zero for loop traces
    uint8_t bank, vector_inputs, vector_outputs, extensions;
    bool saturates, promoted, stationary, cursor, xmm, floating, checked;
    uint8_t escape, escape_pc; // index and byte offset of an early Jcc, zero if absent
    uint16_t region_slot; // index only, rechecked on every linked entry
    uint16_t visits; // linked entries, reset when code or plan changes
    bool strided; // every varying address advances by a proven constant
    uint8_t aligned_steps; // memory operands whose low four address bits cannot change
    uint16_t prefix; // least cycles before the final instruction (no escape)
    bool transfer; // register-only XMM / GPR operations use the direct SSE context
    uint8_t other_precision;
    uint8_t slot_misses; // consecutive failed entry probes in a user region
    uint8_t region_precision; // one additional x87 precision requested at run time
    uint16_t slot_hint; // 1 + register index, then its low 12 bits at a failed probe
    RSX87Plan stack;
    RSNative alternate; // second precision, with the same checked commit plan
} RSPlan;
typedef struct {
    // The tag and all instruction bytes fit in the first 128 bytes.
    // Keep the variable-length IR last so a short victim costs less.
    _Alignas(128) uint32_t tag;
    uint8_t mode, size, count, heat;
    uint8_t original[RS_MAX_BYTES];
    RSPlan plan;
    bool padding; // byte 90h requires a live BIOS hook check at entry
    uint16_t next_slot; // previous direct slot, a prefetch hint only
    uint32_t return_hint; // last observed linear indirect target, never trusted by generated code
    RSOp op[RS_MAX_OPS];
} RSBlock;

// The hook windows are defined by _NOP and ia32_bioscall. Block size
// is positive and bounded by RS_MAX_BYTES. Unsigned differences handle
// address wrap and spans ending on either side of an entry point.
static inline bool rs_rom_padding(uint32_t linear, unsigned size)
{
    return !(linear - 0xc8000u < 0x10000 || 0xc8000u - linear < size ||
             linear - 0xf8000u < 0x8000  || 0xf8000u - linear < size);
}
static inline bool rs_pci_padding(uint32_t pc, unsigned size, uint32_t entry)
{
    return !entry || entry - (pc + 1) >= size;
}
#endif
