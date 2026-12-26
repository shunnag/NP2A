// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// An instruction has no pointers into guest RAM. Displacements are relative
// to the instruction end, so a block can run at different CS bases.
#ifndef NP2A_RS_ISA_H
#define NP2A_RS_ISA_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum RSKind {
    // Group 1 uses the architectural encoding.
    RS_ADD, RS_OR, RS_ADC, RS_SBB, RS_AND, RS_SUB, RS_XOR, RS_CMP,
    RS_TEST, RS_INC, RS_DEC, RS_NEG, RS_NOT, RS_MOV, RS_MOVZX, RS_MOVSX,
    RS_LEA, RS_XCHG, RS_BSWAP, RS_CMOV, RS_SET, RS_NOP, RS_IMUL,
    // Group 2, with /6 treated as SHL.
    RS_ROL, RS_ROR, RS_RCL, RS_RCR, RS_SHL, RS_SHR, RS_SAL, RS_SAR,
    RS_WIDE, RS_SIGN, RS_COUNTER,
    RS_PUSH, RS_POP, RS_LSEG, RS_SSEG, RS_LFAR, RS_FLAG, RS_X87, RS_PACK, RS_XMM_DIRECT, RS_CURSOR,
    RS_READ_CR, RS_CALL, RS_RET, RS_POPF, RS_JMP, RS_JCC, RS_LOOP, RS_JCXZ, RS_INDIRECT,
    RS_FRAME, RS_INT, RS_IRET, RS_INVLPG, RS_WRITE_CR, RS_EMMS, RS_STRING, RS_IO, RS_SERVICE
};
enum {
    RS_AX, RS_CX, RS_DX, RS_BX, RS_SP, RS_BP, RS_SI, RS_DI,
    RS_MEM, RS_IMM, RS_NONE
};
enum { RS_ES, RS_CS, RS_SS, RS_DS, RS_FS, RS_GS, RS_NO_SEG };
// For a stack operand, extra is zero for GPRs, 1..6 for ES..GS or 7 for PUSHF.
enum { RS_STACK_FLAGS = 7 };
enum { RS_OP32 = 1, RS_AS32 = 2, RS_OVERRIDE = 4, RS_LOCK = 8, RS_386 = 16 };

// The same filter runs on a cache miss and on a split bus fetch.
// Do not accept later extensions (including CPUID, CMOV, RDTSC,
// BSWAP and multi-byte NOP) just because an interpreter has them.
static inline bool rs_386_secondary(unsigned b)
{
    switch (b) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x06:
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x26:
    case 0xa0: case 0xa1: case 0xa3: case 0xa4: case 0xa5:
    case 0xa8: case 0xa9: case 0xab: case 0xac: case 0xad: case 0xaf:
    case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
    case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf:
        return true;
    default:
        return b >= 0x80 && b <= 0x9f;
    }
}
enum { RS_CF = 1, RS_PF = 4, RS_AF = 16, RS_ZF = 64, RS_SF = 128 };

// RS_X87 uses extra only for operations that do not record FIP/FDP.
enum { RS_FP_CONTROL = 1, RS_FP_WAIT };

typedef struct RSOp {
    uint32_t imm, disp;
    uint8_t kind, width, dst, src; // AH..BH use registers 4..7 only for width 1
    uint8_t base, index, scale, seg;
    uint8_t len, head, opcode, mode;
    uint8_t cycles, cc, rep, extra;
} RSOp;

static inline unsigned rs_mask(unsigned w) { return UINT32_MAX >> (32 - 8 * w); }
static inline unsigned rs_sign(unsigned w) { return 1u << (8 * w - 1); }
static inline uint32_t rs_sext(uint32_t x, unsigned w)
{
    unsigned bit = rs_sign(w);
    return ((x & rs_mask(w)) ^ bit) - bit;
}
static inline bool rs_is_port(unsigned b)
{
    return (b & 0xf4) == 0xe4 || (b & 0xfc) == 0x6c;
}
static inline bool rs_is_string(unsigned b)
{
    return (b >= 0xa4 && b <= 0xa7) || (b >= 0xaa && b <= 0xaf);
}
// Flat data uses DS or SS. FS has a separate user guard. Real and
// virtual-8086 paths guard all six segments together and use this
// mask solely to distinguish memory operations from register code.
enum { RS_DATA_R = 1, RS_DATA_W = 2, RS_STACK_SHIFT = 2, RS_ALL_DATA = 15 };
static inline unsigned rs_access(unsigned seg, bool store)
{
    return (store ? RS_DATA_W : RS_DATA_R) << (seg == RS_SS ? RS_STACK_SHIFT : 0);
}
static inline bool rs_memory(const RSOp *op) { return op->src == RS_MEM || op->dst == RS_MEM; }
// XCHG with a memory operand implicitly locks the bus. A rejected
// encoding has no decoded operands and still goes through #UD checks.
static inline bool rs_locked(const RSOp *op)
{
    return op->dst == RS_MEM && ((op->mode & RS_LOCK) || op->kind == RS_XCHG);
}
static inline bool rs_stores(const RSOp *op)
{
    return op->dst == RS_MEM && op->kind != RS_CMP && op->kind != RS_TEST;
}
static inline bool rs_is_shift(unsigned k) { return k >= RS_ROL && k <= RS_SAR; }
static inline unsigned rs_src_width(const RSOp *op)
{
    return (op->kind == RS_MOVZX || op->kind == RS_MOVSX) ? op->extra : op->width;
}
static inline unsigned rs_ip_mask(unsigned mode) { return (mode & RS_OP32) ? UINT32_MAX : UINT16_MAX; }
static inline unsigned rs_branch_cost(const RSOp *op)
{
    // A one-cycle conditional also issues in a single cycle when
    // taken. Legacy branches always have base costs of at least two.
    if (op->cycles == 1 && op->kind >= RS_JMP && op->kind <= RS_JCXZ) return 1;
    return op->kind == RS_JCC ? 7 : op->kind == RS_JMP ? 7 : 8;
}

// Return 0 if even the first opcode is not available in the validated
// span. RS_SERVICE means only the prefix and primary opcode were consumed.
// Neither case allows the decoder to pull in the next page speculatively.
unsigned rs_decode(RSOp *out, const uint8_t *bytes, size_t avail, unsigned defaults);
uint8_t rs_issue_cost(const RSOp *);
bool rs_prefix(RSOp *op, uint8_t byte, unsigned defaults);

#endif
