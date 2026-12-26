// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// SSE arithmetic uses raw IEEE encodings. The caller stages destinations
// until it has checked the returned status against the guest's masks.
#ifndef NP2A_RS_FLOATING_H
#define NP2A_RS_FLOATING_H
#include <stdint.h>
#include <stdbool.h>

typedef union {
    uint8_t byte[16];
    uint32_t d[4];
    uint64_t q[2];
} RSFloat;

enum {
    RSF_IE = 1, RSF_DE = 2, RSF_ZE = 4, RSF_OE = 8, RSF_UE = 16, RSF_PE = 32,
    RSF_DAZ = 64, RSF_MASKS = 0x1f80, RSF_FTZ = 0x8000,
    RSF_SQRT = 0x51, RSF_RSQRT = 0x52, RSF_RCP = 0x53, RSF_ADD = 0x58, RSF_MUL = 0x59,
    RSF_SUB = 0x5c, RSF_MIN = 0x5d, RSF_DIV = 0x5e, RSF_MAX = 0x5f,
    // Internal tags. Never classify raw 0F opcodes using these values.
    RSF_HADD = 0x70, RSF_HSUB, RSF_ADDSUB, RSF_DOT
};

static inline bool rs_fp_arithmetic(unsigned op)
{
    return op == RSF_SQRT || op == RSF_ADD || op == RSF_MUL ||
           (op >= RSF_SUB && op <= RSF_MAX);
}

static inline bool rs_fp_horizontal_op(unsigned cc)
{
    return cc >= RSF_HADD && cc <= RSF_DOT;
}

// Arm RMode encodes up/down in the opposite order from MXCSR.
// AH selects alternate NaN, denormal, min/max, rounding and flag rules.
// FIZ controls inputs independently of FZ when AH is set.
static inline uint32_t rs_fp_control(uint32_t csr)
{
    return 2 | ((csr >> 6) & 1) | ((csr & RSF_FTZ) << 9) |
           ((csr & 0x2000u) << 10) | ((csr & 0x4000u) << 8);
}

// Baseline AArch64 uses FZ as a detector. Input denormals, tiny
// results and invalid operations require a clean retry in SoftFloat.
// The emitter also signals invalid on quiet NaN results. Only the
// direction of rounding is shared with the AFP control word.
enum { RSF_RETRY = 0x89 };
static inline uint32_t rs_fp_jit_control(uint32_t csr, bool checked)
{
    uint32_t control = rs_fp_control(csr);
    return checked ? (1u << 24) | (control & (3u << 22)) : control;
}

static inline uint32_t rs_fp_status(uint32_t fpsr)
{
    return (fpsr & 1) | ((fpsr & 0x1e) << 1) | ((fpsr & 0x80) >> 6);
}

static inline uint32_t rs_fp_prioritize(uint32_t flags, uint32_t csr)
{
    // An unmasked pre-computation exception anywhere in a vector
    // suppresses post-computation exceptions for the whole instruction.
    return (flags & ~(csr >> 7) & 7) ? flags & 7 : flags;
}

// Predicates 0..7 correspond to the legacy CMP immediate. 8 and 9
// return the status flags for UCOMI and COMI in the first word.
enum { RSF_QUIET = 8, RSF_SIGNAL = 9 };
uint32_t rs_fp_compare(RSFloat *, const RSFloat *, unsigned width,
                       bool scalar, unsigned predicate, uint32_t csr);
// A zero format denotes a signed 32-bit integer. Equal floating
// formats denote ROUND. rc has the low four bits of ROUND's immediate.
enum { RSF_I32 = 0, RSF_F32 = 4, RSF_F64 = 8, RSF_CURRENT = 4 };
typedef struct { uint8_t from, to, lanes, rc; } RSConversion;
uint32_t rs_fp_packed32(RSFloat *, const RSFloat *, RSConversion, uint32_t csr);
uint32_t rs_fp_convert(RSFloat *, const RSFloat *, RSConversion, uint32_t csr);

#if defined(__APPLE__) && defined(__aarch64__)
// A sequence of register writes. Each source is read after preceding
// steps, so aliasing both a source and a destination is allowed.
enum { RSF_STEP_MUL, RSF_STEP_ADD, RSF_STEP_SUB, RSF_STEP_MOVE, RSF_STEP_MIN, RSF_STEP_MAX };
typedef struct { void *to; const void *from; uint64_t op; } RSFStep;
uint32_t rs_fp_arm_series(const RSFStep *, unsigned count, uint32_t csr);
#endif
bool rs_fp_available(void);
void rs_recip_soft(RSFloat *, const RSFloat *, bool root, bool scalar);
void rs_recip_arm(RSFloat *, const RSFloat *, bool root, bool scalar);
uint32_t rs_fp_soft(RSFloat *dst, const RSFloat *src, unsigned op,
                    unsigned width, bool scalar, uint32_t csr);
uint32_t rs_fp_horizontal(RSFloat *dst, const RSFloat *src, unsigned op,
                          unsigned width, unsigned mask, uint32_t csr);
uint32_t rs_fp_arm(RSFloat *dst, const RSFloat *src, unsigned op,
                   unsigned width, bool scalar, uint32_t csr);
#endif
