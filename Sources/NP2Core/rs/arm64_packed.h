// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c. D0..D7 or Q0..Q7 are the guest bank. V16..V18
// are caller-saved scratch. No Arm FP rounding mode is assumed or set.
#ifndef NP2A_RS_ARM64_PACKED_H
#define NP2A_RS_ARM64_PACKED_H

static inline void vector_transfer(Emit *e, bool store, unsigned width, unsigned reg,
                                   unsigned base, unsigned off)
{
    uint32_t op = width == 8 ? 0xfd000000 : 0x3d800000;
    put(e, op | (!store << 22) | ((off / width) << 10) | (base << 5) | reg);
}

static void vector_bank(Emit *e, const RSPlan *p, bool store)
{
    if (p->saturates) {
        // SQADD, UQADD, SQSUB and UQSUB can set the host's sticky QC.
        if (store) {
            access_reg(e, false, 4, r, frame, SLOT(host_fpsr));
            put(e, 0xd51b4420 | r); // MSR FPSR, x14
        } else {
            put(e, 0xd53b4420 | r); // MRS x14, FPSR
            access_reg(e, true, 4, r, frame, SLOT(host_fpsr));
        }
    }
    unsigned set = store ? p->vector_outputs : p->vector_inputs;
    for (unsigned i = 0; i < 8; ++i)
        if (set & (1u << i)) vector_transfer(e, store, p->bank, i, frame, SLOT(vectors) + 16 * i);
}

static void vector_op(Emit *e, const RSOp *o, unsigned pointer)
{
    unsigned d = o->dst, s = o->src, width = o->width;
    if (d == RS_MEM) {
        vector_transfer(e, true, width, s, pointer, 0);
        return;
    }
    if (s == RS_MEM) {
        if (o->cc == RSV_MOVE) {
            vector_transfer(e, false, width, d, pointer, 0);
            return;
        }
        s = 16;
        vector_transfer(e, false, width, s, pointer, 0);
    }
    uint32_t q = width == 16 ? 0x40000000 : 0;
    uint32_t size = (uint32_t)o->extra << 22;
    uint32_t word;
    switch (o->cc) {
    case RSV_MOVE: op2(e, q | 0x0ea01c00, d, s, s); return;
    case RSV_ANDN: op2(e, q | 0x0e601c00, d, s, d); return; // BIC reverses operands
    case RSV_AND: word = 0x0e201c00; break;
    case RSV_OR: word = 0x0ea01c00; break;
    case RSV_XOR: word = 0x2e201c00; break;
    case RSV_ADD: case RSV_SUB:
        word = (o->cc == RSV_ADD ? 0x0e208400 : 0x2e208400) | size;
        if (!q && o->extra == 3) word |= 0x50000000; // scalar ADD/SUB D
        break;
    case RSV_SADD: word = 0x0e200c00 | size; break;
    case RSV_UADD: word = 0x2e200c00 | size; break;
    case RSV_SSUB: word = 0x0e202c00 | size; break;
    case RSV_USUB: word = 0x2e202c00 | size; break;
    case RSV_EQ: word = 0x2e208c00 | size; break;
    case RSV_GT: word = 0x0e203400 | size; break;
    case RSV_AVG: word = 0x2e201400 | size; break;
    case RSV_UMIN: word = 0x2e206c00; break;
    case RSV_UMAX: word = 0x2e206400; break;
    case RSV_SMIN: word = 0x0e606c00; break;
    case RSV_SMAX: word = 0x0e606400; break;
    case RSV_MUL: word = 0x0e609c00; break;
    case RSV_ZIPL: word = 0x0e003800 | size; break;
    case RSV_ZIPH: word = 0x0e007800 | size; break;
    case RSV_MULH: case RSV_MULHU: case RSV_MADD:
        // Widen first, then select the high halves or pairwise add.
        // Read both halves before clobbering an aliased destination.
        word = o->cc == RSV_MULHU ? 0x2e60c000 : 0x0e60c000;
        op2(e, word, 17, d, s);
        if (q) op2(e, q | word, 18, d, s);
        op2(e, o->cc == RSV_MADD ? 0x4ea0bc00 : 0x4e405800, d, 17, q ? 18 : 17);
        return;
    default: e->failed = true; return;
    }
    op2(e, q | word, d, d, s);
}
#endif
