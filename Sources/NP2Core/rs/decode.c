// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "isa.h"
#include "packed.h"
#include <string.h>

typedef struct {
    const uint8_t *p;
    unsigned pos, end;
} Stream;

static inline uint32_t take(Stream *s, unsigned n)
{
    unsigned start = s->pos;
    s->pos += n;
    if (s->pos > s->end) return 0;
    const uint8_t *p = s->p + start;
    if (n == 1) return p[0];
    uint32_t value = p[0] | ((uint32_t)p[1] << 8);
    if (n == 4) value |= ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return value;
}

bool rs_prefix(RSOp *op, uint8_t b, unsigned defaults)
{
    switch (b) {
    case 0x26: case 0x2e: case 0x36: case 0x3e:
        op->seg = (b >> 3) & 3;
        op->mode |= RS_OVERRIDE;
        break;
    case 0x64: case 0x65:
        op->seg = b - 0x60;
        op->mode |= RS_OVERRIDE;
        break;
    case 0x66: op->mode = (op->mode & ~RS_OP32) | (~defaults & RS_OP32); break;
    case 0x67: op->mode = (op->mode & ~RS_AS32) | (~defaults & RS_AS32); break;
    case 0xf0: op->mode |= RS_LOCK; break;
    case 0xf2: case 0xf3: op->rep = b; break;
    default: return false;
    }
    return true;
}

static inline void default_segment(RSOp *op, unsigned seg)
{
    if (!(op->mode & RS_OVERRIDE)) op->seg = seg;
}

// Decode mod:r/m in both address sizes. Only the base selects SS, never
// the index. SIB with base 5 and mod 0 omits the base, even with an index.
static inline unsigned rm(Stream *s, RSOp *op, unsigned m)
{
    unsigned mod = m >> 6, r = m & 7;
    if (mod == 3) return r;
    if (op->mode & RS_AS32) {
        if (r == 4) {
            unsigned sib = take(s, 1);
            unsigned index = (sib >> 3) & 7;
            if (index != RS_SP) {
                op->index = index;
                op->scale = sib >> 6;
            } else if (op->mode & RS_386) {
                op->scale = sib >> 6;
            }
            r = sib & 7;
        }
        if (!mod && r == RS_BP) mod = 2;
        else op->base = r;
    } else if (!mod && r == 6) {
        mod = 2;
    } else {
        static const uint8_t base[] = { RS_BX, RS_BX, RS_BP, RS_BP, RS_SI, RS_DI, RS_BP, RS_BX };
        op->base = base[r];
        if (r < 4) op->index = RS_SI + (r & 1);
    }
    default_segment(op, (op->base == RS_BP || op->base == RS_SP) ? RS_SS : RS_DS);
    // On the 386, a non-unit scale with SIB.index=4 scales
    // a present base. Resolve SS/DS before moving it into the
    // scaled term, and never multiply a displacement alone.
    if (op->index == RS_NONE && op->scale) {
        op->index = op->base;
        op->base = RS_NONE;
    }
    if (mod == 1) op->disp = rs_sext(take(s, 1), 1);
    if (mod == 2) op->disp = take(s, op->mode & RS_AS32 ? 4 : 2);
    return RS_MEM;
}

static inline void operands(Stream *s, RSOp *op, unsigned m, bool reverse)
{
    unsigned reg = (m >> 3) & 7, other = rm(s, op, m);
    op->dst = reverse ? reg : other;
    op->src = reverse ? other : reg;
}

static inline void relative(Stream *s, RSOp *op, unsigned bytes)
{
    op->imm = rs_sext(take(s, bytes), bytes);
}

// Optional issue cost for 32-bit RS-CPU blocks. An integer or vector
// pipeline can accept a fresh simple operation each cycle. Neither
// elapsed host time nor the identity of the caller enters this model.
// Preserve separate device, string, locked and boundary accounting.
uint8_t rs_issue_cost(const RSOp *o)
{
    unsigned k = o->kind;
    if (!o->cycles || rs_locked(o)) return o->cycles;
    if (k == RS_X87) {
        if (o->extra == RS_FP_CONTROL) return 3;
        if (o->opcode == 0xd9 && o->imm >= 0xf0)
            return o->imm == 0xfa ? 16 : o->imm == 0xfc ? 3 : o->cycles;
        if (!(o->opcode & 1) && ((o->imm >> 3) & 7) >= 6) return 16;
        return 1;
    }
    if (k == RS_IMUL) return 2;
    if (k <= RS_SAR) return rs_stores(o) && k != RS_MOV ? 2 : 1;
    if (k == RS_PACK || k == RS_XMM_DIRECT || k == RS_SIGN) return 1;
    if (k == RS_PUSH || k == RS_POP) return o->extra ? o->cycles : rs_memory(o) ? 2 : 1;
    if (k == RS_CALL || k == RS_RET || k == RS_INDIRECT) return 2;
    if (k >= RS_JMP && k <= RS_JCXZ) return 1;
    return o->cycles;
}

unsigned rs_decode(RSOp *out, const uint8_t *bytes, size_t avail, unsigned defaults)
{
    Stream s = {bytes, 0, avail < 15 ? (unsigned)avail : 15};
    RSOp x = { .kind = RS_SERVICE, .mode = defaults, .seg = RS_NO_SEG,
               .base = RS_NONE, .index = RS_NONE, .cycles = 2,
               .dst = RS_NONE, .src = RS_NONE };
    unsigned b, m, group;
    do {
        if (s.pos == s.end) return 0;
        b = take(&s, 1);
    } while (rs_prefix(&x, b, defaults));
    x.opcode = b;
    x.head = s.pos;
    unsigned wide = x.mode & RS_OP32 ? 4 : 2;
    unsigned address = x.mode & RS_AS32 ? 4 : 2;
    x.width = wide;
    // Preserve exactly what must be fetched by a machine-specific assist.
    RSOp service = x;
    service.len = x.head;
    if (x.mode & RS_LOCK) {
        bool rmw = (b <= 0x31 && (b & 7) <= 1) || b == 0x80 || b == 0x81 ||
                   b == 0x83 || (b & 0xfe) == 0x86 || (b & 0xfe) == 0xf6 || b >= 0xfe;
        if (!rmw || x.rep) goto assist;
    }
    if (b < 0x40 && (b & 7) <= 5) {
        x.width = (b & 1) ? wide : 1;
        x.kind = b >> 3;
        if (b & 4) {
            x.dst = RS_AX;
            x.src = RS_IMM;
            x.imm = take(&s, x.width);
            if (x.kind == RS_AND || x.kind == RS_XOR || x.kind == RS_OR) x.cycles = 3;
        } else {
            operands(&s, &x, take(&s, 1), b & 2);
            if (rs_memory(&x)) x.cycles = x.kind == RS_CMP ? 5 : 7;
        }
    } else if (b == 0x0f) {
        unsigned second = take(&s, 1);
        if ((defaults & RS_386) && (!rs_386_secondary(second) || second == 0x01))
            goto assist;
        if ((second == 0x20 || second == 0x22) && !x.rep) {
            // MOV CR ignores Mod and the operand size. Keep writes
            // changing PE/PG, CR4 and invalid indices on the helper.
            m = take(&s, 1);
            x.extra = (m >> 3) & 7;
            if (x.extra != 2 && x.extra != 3 && !(second == 0x20 && x.extra == 0)) goto assist;
            x.cycles = 11;
            x.width = 4;
            if (second == 0x20) { x.kind = RS_READ_CR; x.dst = m & 7; }
            else { x.kind = RS_WRITE_CR; x.src = m & 7; }
        } else if (second == 0x01 && !x.rep) {
            m = take(&s, 1);
            if (m >= 0xc0 || (m & 0x38) != 0x38) goto assist;
            x.kind = RS_INVLPG;
            x.cycles = 11;
            (void)rm(&s, &x, m);
        } else if (second == 0x18 && !x.rep && !((defaults ^ x.mode) & RS_OP32)) {
            // PREFETCHNTA/T0/T1/T2 are hints. Decode the complete memory
            // addressing syntax, but never translate or load the operand.
            // Leave reserved forms and the 386 profile with their handler.
            m = take(&s, 1);
            if (m >= 0xc0 || (m & 0x20)) goto assist;
            (void)rm(&s, &x, m);
            x.base = x.index = RS_NONE;
            x.kind = RS_NOP;
        } else if (second == 0x1f && !x.rep) {
            // Long alignment NOP. Consume the SIB and displacement,
            // but never access the addressed operand. Keep 90h on the
            // machine path: the PC-98 BIOS can use it as a hook.
            m = take(&s, 1);
            if (m & 0x38) goto assist;
            (void)rm(&s, &x, m);
            x.base = x.index = RS_NONE;
            x.kind = RS_NOP;
        } else if (second == 0x77 && x.head == 1 && defaults == (RS_OP32 | RS_AS32)) {
            x.kind = RS_EMMS; // complete 0F 77 only, without an operand prefix
            x.cycles = 2;
        } else if (second == 0x31) {
            x.kind = RS_COUNTER;
            x.cycles = 12;
        } else if (second >= 0x80 && second < 0x90) {
            x.kind = RS_JCC;
            x.cc = second & 15;
            relative(&s, &x, wide);
        } else if (second >= 0x40 && second < 0x50) {
            x.kind = RS_CMOV;
            x.cc = second & 15;
            operands(&s, &x, take(&s, 1), true);
            if (rs_memory(&x)) x.cycles = 5;
        } else if (second >= 0x90 && second < 0xa0) {
            x.kind = RS_SET;
            x.width = 1;
            x.cc = second & 15;
            x.dst = rm(&s, &x, take(&s, 1));
            x.cycles = x.dst == RS_MEM ? 3 : 2;
        } else if (second >= 0xc8 && second <= 0xcf && wide == 4) {
            x.kind = RS_BSWAP;
            x.dst = x.src = second & 7;
        } else if ((second & 0xf6) == 0xb6) {
            x.kind = second & 8 ? RS_MOVSX : RS_MOVZX;
            x.extra = (second & 1) + 1;
            operands(&s, &x, take(&s, 1), true);
            if (rs_memory(&x)) x.cycles = 5;
        } else if ((second & 0xf6) == 0xa0) {
            x.kind = second & 1 ? RS_POP : RS_PUSH;
            x.extra = (second & 8 ? RS_GS : RS_FS) + 1;
            x.cycles = second & 1 ? 5 : 3;
        } else if (second == 0xb4 || second == 0xb5) {
            m = take(&s, 1);
            if (m >= 0xc0) goto assist;
            x.kind = RS_LFAR;
            x.extra = second == 0xb4 ? RS_FS : RS_GS;
            operands(&s, &x, m, true);
            x.cycles = 0;
        } else if (second == 0xaf) {
            x.kind = RS_IMUL;
            operands(&s, &x, take(&s, 1), true);
            x.cycles = rs_memory(&x) ? 27 : 21;
        } else if (second == 0x38 || second == 0x3a) {
            unsigned sub = (second == 0x3a ? 0x100u : 0) | take(&s, 1);
            m = take(&s, 1);
            if (!(sub == 0x10f && rs_packed(&x, sub, defaults)) &&
                !rs_decode_media(&x, sub, defaults, m) &&
                !(second == 0x38 ? rs_packed38(&x, sub, defaults)
                                 : rs_decode_horizontal(&x, sub, (x.mode ^ defaults) & RS_OP32)))
                goto assist;
            operands(&s, &x, m, true);
            if (second == 0x3a) x.imm = take(&s, 1);
        } else if (second == 0x7c || second == 0x7d || second == 0xd0) {
            if (!rs_decode_horizontal(&x, second, (x.mode ^ defaults) & RS_OP32)) goto assist;
            operands(&s, &x, take(&s, 1), true);
        } else if (rs_packed(&x, second, defaults)) {
            operands(&s, &x, take(&s, 1), second != 0x7f);
            if (rs_shuffle(x.cc)) x.imm = take(&s, 1);
        } else if (!x.rep && second >= 0x71 && second <= 0x73) {
            // Group 12/13/14 act on r/m, not the ModRM opcode digit.
            // Keep PSLLDQ/PSRLDQ and reserved forms on their own handlers.
            m = take(&s, 1);
            unsigned group = (m >> 3) & 7;
            if (m < 0xc0 || (group != 2 && group != 4 && group != 6) ||
                (group == 4 && second == 0x73)) goto assist;
            x.kind = RS_PACK;
            x.cc = group == 2 ? RSV_LSRI : group == 4 ? RSV_ASRI : RSV_LSLI;
            x.width = (x.mode ^ defaults) & RS_OP32 ? 16 : 8;
            x.src = x.dst = m & 7;
            x.extra = second - 0x70; // log2 lane size in bytes
            x.imm = take(&s, 1);
        } else if (!x.rep && second == 0xd7) {
            m = take(&s, 1);
            if (m < 0xc0) goto assist;
            x.kind = RS_XMM_DIRECT;
            x.cc = RSV_BYTE_MASK;
            x.width = (x.mode ^ defaults) & RS_OP32 ? 16 : 8;
            x.src = m & 7;
            x.dst = (m >> 3) & 7;
        } else if (!x.rep && (second == 0x6e || second == 0x7e)) {
            // MOVD is a four-byte transfer between two different register
            // banks. F3 0F 7E (MOVQ) must not take the DWORD path.
            x.kind = RS_XMM_DIRECT;
            x.width = 4;
            x.cc = second == 0x6e ? RSV_LOAD32 : RSV_STORE32;
            x.extra = !!((x.mode ^ defaults) & RS_OP32);
            operands(&s, &x, take(&s, 1), second == 0x6e);
        } else if (second == 0x5b && (!x.rep ||
                   (x.rep == 0xf3 && !((x.mode ^ defaults) & RS_OP32)))) {
            // CVTDQ2PS, CVTPS2DQ and CVTTPS2DQ all use four lanes.
            x.kind = RS_XMM_DIRECT;
            x.width = 16;
            x.cc = RSV_CONVERT32;
            x.extra = !!((x.mode ^ defaults) & RS_OP32);
            operands(&s, &x, take(&s, 1), true);
        } else if (second == 0x2b && !x.rep) {
            // MOVNTPS/PD uses an aligned memory destination. A normal
            // synchronous RAM store also satisfies this ordering.
            m = take(&s, 1);
            if (m >= 0xc0) goto assist;
            x.kind = RS_PACK;
            x.width = 16;
            x.cc = RSV_ALIGNED;
            x.extra = !!((x.mode ^ defaults) & RS_OP32);
            operands(&s, &x, m, false);
        } else if (!x.rep && (rs_half_move(second) || second == 0x50)) {
            m = take(&s, 1);
            x.extra = !!((x.mode ^ defaults) & RS_OP32);
            x.kind = RS_XMM_DIRECT;
            if (second == 0x50) {
                if (m < 0xc0) goto assist;
                x.cc = RSV_MOVMSK;
                x.width = 4;
            } else {
                if (m >= 0xc0 && ((second & 1) || x.extra)) goto assist;
                x.cc = second & 4 ? RSV_HIGH64 : RSV_LOW64;
                // Memory touches one lane, registers still use the XMM bank.
                x.kind = RS_PACK;
                x.width = m >= 0xc0 ? 16 : 8;
            }
            operands(&s, &x, m, !(second & 1));
        } else if (rs_decode_xmm(&x, second, defaults)) {
            m = take(&s, 1);
            // Keep the bus operand short even when a trace uses XMM registers.
            if (x.rep && m < 0xc0) x.width = x.extra ? 8 : 4;
            operands(&s, &x, m, second != 0x11 && second != 0x29);
            if (second == 0xc2) x.imm = take(&s, 1);
        } else goto assist;
    } else if (b >= 0x40 && b < 0x50) {
        x.kind = b & 8 ? RS_DEC : RS_INC;
        x.dst = b & 7;
    } else if (b >= 0x50 && b < 0x60) {
        x.kind = b & 8 ? RS_POP : RS_PUSH;
        x.dst = x.src = b & 7;
        x.cycles = b & 8 ? 5 : 3;
    } else if (b >= 0x70 && b <= 0x7f) {
        x.kind = RS_JCC;
        x.cc = b & 15;
        relative(&s, &x, 1);
    } else if (rs_is_port(b)) {
        x.kind = RS_IO;
        x.width = b & 1 ? wide : 1;
        if ((b & 0xfc) == 0xe4) x.imm = take(&s, 1);
        x.cycles = 0; // individual bus transactions debit the active slice
    } else if (rs_is_string(b)) {
        x.kind = RS_STRING;
        x.width = b & 1 ? wide : 1;
        x.cycles = 0; // per element, plus REP startup
        // A single LODS/STOS advances one implicit register, has no
        // REP restart state, and can share the guarded MOV lowering.
        if (!x.rep && ((b & 0xfe) == 0xac || ((b & 0xfe) == 0xaa && !(x.mode & RS_OVERRIDE)))) {
            bool read = (b & 0xfe) == 0xac;
            x.kind = RS_CURSOR;
            x.cycles = read ? 5 : 3;
            x.base = read ? RS_SI : RS_DI;
            x.src = read ? RS_MEM : RS_AX;
            x.dst = read ? RS_AX : RS_MEM;
            default_segment(&x, read ? RS_DS : RS_ES);
        }
    } else if (b >= 0xb0 && b < 0xc0) {
        x.kind = RS_MOV;
        x.dst = b & 7;
        x.src = RS_IMM;
        x.width = b & 8 ? wide : 1;
        x.imm = take(&s, x.width);
    } else if (b >= 0x91 && b <= 0x97) {
        x.kind = RS_XCHG;
        x.dst = b & 7;
        x.src = RS_AX;
        x.cycles = 3;
    } else switch (b) {
    case 0x06: case 0x0e: case 0x16: case 0x1e: case 0x07: case 0x1f:
        x.kind = b & 1 ? RS_POP : RS_PUSH;
        x.extra = (b >> 3) + 1;
        x.cycles = b & 1 ? 5 : 3;
        break;
    case 0x9c: case 0x9d:
        x.kind = b == 0x9c ? RS_PUSH : RS_POPF;
        x.extra = RS_STACK_FLAGS;
        x.cycles = 3;
        break;
    case 0x9a: case 0xea:
        x.kind = RS_FRAME;
        x.cycles = b == 0x9a ? 13 : 11;
        x.imm = take(&s, wide);
        x.disp = take(&s, 2);
        break;
    case 0xca: case 0xcb:
        x.kind = RS_FRAME;
        x.cycles = 15;
        if (b == 0xca) x.imm = take(&s, 2);
        break;
    case 0xcd:
        x.kind = RS_INT;
        x.imm = take(&s, 1);
        x.cycles = 37 + 20; // INT imm8 and real-mode interrupt delivery
        break;
    case 0xcf:
        x.kind = RS_IRET;
        x.cycles = 22;
        break;
    case 0xfa: case 0xfb:
    case 0xf5: case 0xf8: case 0xf9: case 0xfc: case 0xfd: case 0x9e: case 0x9f:
        x.kind = RS_FLAG;
        break;
    case 0x60: case 0x61:
        x.kind = RS_FRAME;
        x.cycles = b & 1 ? 19 : 17;
        break;
    case 0x8f:
        m = take(&s, 1);
        if (m & 0x38) goto assist;
        x.kind = RS_FRAME;
        x.dst = rm(&s, &x, m);
        x.cycles = 5;
        break;
    case 0xc8: case 0xc9:
        x.kind = RS_FRAME;
        x.cycles = 4;
        if (b == 0xc8) {
            x.imm = take(&s, 2);
            x.extra = take(&s, 1) & 31;
            x.cycles = x.extra == 0 ? 11 : x.extra == 1 ? 15 : 12 + (x.extra - 1) * 4;
        }
        break;
    case 0x69: case 0x6b:
        x.kind = RS_IMUL;
        operands(&s, &x, take(&s, 1), true);
        x.imm = b == 0x69 ? take(&s, wide) : rs_sext(take(&s, 1), 1);
        x.cycles = rs_memory(&x) ? 24 : 21;
        break;
    case 0x68: case 0x6a:
        x.kind = RS_PUSH;
        x.src = RS_IMM;
        x.cycles = 3;
        x.imm = b & 2 ? rs_sext(take(&s, 1), 1) : take(&s, wide);
        break;
    case 0x80: case 0x81: case 0x83:
        x.width = b & 1 ? wide : 1;
        m = take(&s, 1);
        x.kind = (m >> 3) & 7;
        x.dst = rm(&s, &x, m);
        x.src = RS_IMM;
        x.imm = (b == 0x83) ? rs_sext(take(&s, 1), 1) & rs_mask(wide) : take(&s, x.width);
        if (rs_memory(&x)) x.cycles = 7;
        break;
    case 0x84: case 0x85: case 0x86: case 0x87:
        x.width = b & 1 ? wide : 1;
        x.kind = b & 2 ? RS_XCHG : RS_TEST;
        operands(&s, &x, take(&s, 1), false);
        if (x.kind == RS_XCHG) x.cycles = rs_memory(&x) ? 5 : 3;
        else if (rs_memory(&x)) x.cycles = 7;
        break;
    case 0x88: case 0x89: case 0x8a: case 0x8b:
        x.width = b & 1 ? wide : 1;
        x.kind = RS_MOV;
        operands(&s, &x, take(&s, 1), b & 2);
        if (rs_memory(&x)) x.cycles = x.dst == RS_MEM ? 3 : 5;
        break;
    case 0x8c: case 0x8e:
        m = take(&s, 1);
        x.extra = (m >> 3) & 7;
        if (x.extra >= RS_NO_SEG) goto assist;
        if (b == 0x8c) {
            x.kind = RS_SSEG;
            x.dst = rm(&s, &x, m);
            if (x.dst == RS_MEM) { x.width = 2; x.cycles = 3; }
        } else {
            // A memory load of SS can call a device before its shadow.
            if (x.extra == RS_CS || (x.extra == RS_SS && m < 0xc0)) goto assist;
            x.kind = RS_LSEG;
            x.src = rm(&s, &x, m);
            x.width = 2;
            if (x.src == RS_MEM) x.cycles = 5;
        }
        break;
    case 0xc4: case 0xc5:
        m = take(&s, 1);
        if (m >= 0xc0) goto assist; // VEX, never LES/LDS
        x.kind = RS_LFAR;
        x.extra = b == 0xc4 ? RS_ES : RS_DS;
        operands(&s, &x, m, true);
        x.cycles = 0;
        break;
    case 0x8d:
        x.kind = RS_LEA;
        operands(&s, &x, take(&s, 1), true);
        if (x.src != RS_MEM) goto assist;
        x.src = RS_NONE;
        break;
    case 0x99:
        x.kind = RS_SIGN;
        x.dst = RS_DX;
        x.src = RS_AX;
        break;
    case 0x98:
        x.kind = RS_MOVSX;
        x.extra = wide / 2;
        x.dst = x.src = RS_AX;
        break;
    case 0xa0: case 0xa1: case 0xa2: case 0xa3:
        x.kind = RS_MOV;
        x.width = b & 1 ? wide : 1;
        x.dst = b & 2 ? RS_MEM : RS_AX;
        x.src = b & 2 ? RS_AX : RS_MEM;
        x.cycles = b & 2 ? 3 : 5;
        x.disp = take(&s, address);
        default_segment(&x, RS_DS);
        break;
    case 0xa8: case 0xa9:
        x.kind = RS_TEST;
        x.width = b & 1 ? wide : 1;
        x.dst = RS_AX;
        x.src = RS_IMM;
        x.imm = take(&s, x.width);
        x.cycles = 3;
        break;
    case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3:
        x.width = b & 1 ? wide : 1;
        m = take(&s, 1);
        x.kind = RS_ROL + ((m >> 3) & 7);
        x.dst = rm(&s, &x, m);
        if (b & 2) {
            x.src = RS_CX;
            x.cycles = rs_memory(&x) ? 8 : 5;
        } else {
            x.src = RS_IMM;
            x.imm = (b & 16) ? 1 : take(&s, 1) & 31;
            x.cycles = (b & 16) ? (rs_memory(&x) ? 7 : 2)
                                 : (rs_memory(&x) ? 8 : 5) + x.imm;
        }
        break;
    case 0xc2: case 0xc3:
        x.kind = RS_RET;
        x.cycles = 11;
        if (b == 0xc2) x.imm = take(&s, 2);
        break;
    case 0xc6: case 0xc7:
        x.width = b & 1 ? wide : 1;
        m = take(&s, 1);
        if (m & 0x38) goto assist;
        x.kind = RS_MOV;
        x.dst = rm(&s, &x, m);
        x.src = RS_IMM;
        x.imm = take(&s, x.width);
        if (rs_memory(&x)) x.cycles = 7;
        break;
    case 0x9b: // WAIT has its own exception and single-step boundary.
        x.kind = RS_X87;
        x.extra = RS_FP_WAIT;
        break;
    case 0xd8: case 0xd9: case 0xda: case 0xdb:
    case 0xdc: case 0xdd: case 0xde: case 0xdf:
        m = take(&s, 1);
        group = (m >> 3) & 7;
        x.kind = RS_X87;
        x.imm = m;
        x.cycles = 6;
        if (m < 0xc0) {
            // Even escapes combine a real or signed integer with ST(0).
            // Odd escapes transfer one value. Keep environment, BCD and
            // truncating forms on the machine's faulting path.
            static const uint8_t width[] = { 4, 4, 8, 2 };
            x.width = width[(b >> 1) & 3];
            if (b == 0xd9 && (group == 5 || group == 7)) {
                x.width = 2;
                x.extra = RS_FP_CONTROL;
                if (group == 5) x.src = rm(&s, &x, m);
                else x.dst = rm(&s, &x, m);
            } else if (b & 1) {
                if ((b & 2) && (group == 5 || group == 7))
                    x.width = b == 0xdb ? 10 : 8;
                else if (group != 0 && group != 2 && group != 3) goto assist;
                if (group == 0 || group == 5) x.src = rm(&s, &x, m);
                else x.dst = rm(&s, &x, m);
            } else {
                if (group >= 6) x.cycles += 30;
                x.src = rm(&s, &x, m);
            }
        } else if (b == 0xd9) {
            if (m >= 0xd0 && m != 0xe0 && m != 0xe1 && m != 0xe4 && m != 0xe8 &&
                m != 0xee && m != 0xf2 && m != 0xf3 && m != 0xfa && m != 0xfb &&
                m != 0xfc && m != 0xfe && m != 0xff) goto assist;
            if (group == 7) x.cycles += 50;
        } else if (b == 0xdd) {
            if (group < 2 || group > 5) goto assist;
        } else if (b == 0xdf && m == 0xe0) {
            x.dst = RS_AX; // FNSTSW AX observes the stack pointer
            x.width = 2;
        } else if (b == 0xda) {
            if (m != 0xe9) goto assist; // FUCOMPP
        } else {
            if (b != 0xd8 && b != 0xdc && b != 0xde) goto assist;
            if (b == 0xde && (group == 2 || (group == 3 && m != 0xd9))) goto assist;
            if (b == 0xd8 && group >= 6) x.cycles += 30;
        }
        break;
    case 0xe0: case 0xe1: case 0xe2: case 0xe3:
        x.kind = b == 0xe3 ? RS_JCXZ : RS_LOOP;
        x.cc = b & 3;
        x.cycles = 4;
        relative(&s, &x, 1);
        break;
    case 0xe8: case 0xe9: case 0xeb:
        x.kind = b == 0xe8 ? RS_CALL : RS_JMP;
        x.cycles = 7;
        relative(&s, &x, b == 0xeb ? 1 : wide);
        break;
    case 0xf6: case 0xf7: case 0xfe: case 0xff:
        x.width = b & 1 ? wide : 1;
        m = take(&s, 1);
        group = (m >> 3) & 7;
        x.dst = rm(&s, &x, m);
        if (b == 0xff && (group == 3 || group == 5)) {
            if (x.dst != RS_MEM) goto assist;
            x.kind = RS_FRAME;
            x.extra = group;
            x.src = RS_MEM;
            x.dst = RS_NONE;
            x.cycles = group == 3 ? 16 : 11;
            break;
        }
        if (b == 0xff && (group == 2 || group == 6)) {
            x.kind = RS_FRAME;
            x.extra = group;
            x.src = x.dst;
            x.dst = RS_NONE;
            x.cycles = group == 2 ? (rs_memory(&x) ? 11 : 7) : (rs_memory(&x) ? 5 : 2);
            break;
        }
        if (b == 0xff && group == 4) {
            x.kind = RS_INDIRECT;
            x.src = x.dst;
            x.dst = RS_NONE;
            x.cycles = x.src == RS_MEM ? 11 : 7;
            break;
        }
        if (b & 8) {
            if (group > 1) goto assist;
            x.kind = group ? RS_DEC : RS_INC;
        } else if (group <= 1) {
            x.kind = RS_TEST;
            x.src = RS_IMM;
            x.imm = take(&s, x.width);
        } else if (group < 4) {
            x.kind = group == 2 ? RS_NOT : RS_NEG;
        } else {
            x.kind = RS_WIDE;
            x.extra = group;
            x.src = x.dst;
            x.dst = RS_NONE;
            x.cycles = group >= 6 ? (rs_memory(&x) ? 25 : 17) :
                       (x.width == 1 ? 13 : 21) + (rs_memory(&x) ? 3 : 0);
            break;
        }
        if (rs_memory(&x)) x.cycles = x.kind == RS_TEST ? 6 : x.kind == RS_NEG ? 7 : 5;
        break;
    default: goto assist;
    }
    if (s.pos > s.end) goto assist;
    if (x.mode & RS_LOCK) {
        if (x.dst != RS_MEM || (x.kind > RS_XOR && x.kind != RS_XCHG &&
            (x.kind < RS_INC || x.kind > RS_NOT))) goto assist;
    }
    x.len = s.pos;
    *out = x;
    return x.len;
assist:
    *out = service;
    return service.len;
}
