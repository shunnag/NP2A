// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c. D0..D7 or Q0..Q7 are the guest bank. V16..V18
// are caller-saved scratch. AFP traces save and restore FPCR and FPSR.
#ifndef NP2A_RS_ARM64_PACKED_H
#define NP2A_RS_ARM64_PACKED_H

static inline void vector_transfer(Emit *e, bool store, unsigned width, unsigned reg,
                                   unsigned base, unsigned off)
{
    uint32_t op = width == 4 ? 0xbd000000 : width == 8 ? 0xfd000000 : 0x3d800000;
    put(e, op | (!store << 22) | ((off / width) << 10) | (base << 5) | reg);
}

// Direct bit moves never round, signal FP exceptions or consume NZCV.
// Fold the upper half of each pair alongside the lower half with USRA.
// When doubling lane width, only the newly packed low bits are live.
static void vector_gpr(Emit *e, const RSOp *op)
{
    unsigned src = op->src << 5, dst = op->dst + 1;
    switch (op->cc) {
    case RSV_LOAD32:
        put(e, 0x1e270000 | ((op->src + 1) << 5) | op->dst); // FMOV Sd,Wn clears bits 32..127
        break;
    case RSV_STORE32:
        put(e, 0x1e260000 | src | dst); // FMOV Wd,Sn
        break;
    case RSV_MOVMSK:
        if (op->extra) {
            put(e, 0x6f410410 | src); // USHR V16.2D,Vn.2D,#63
        } else {
            put(e, 0x6f210410 | src); // USHR V16.4S,Vn.4S,#31
            put(e, 0x6f611610);       // USRA V16.2D,V16.2D,#31
        }
        put(e, 0x0ea12a10);           // XTN V16.2S,V16.2D
        put(e, op->extra ? 0x7f611610 : 0x7f621610); // USRA D16,D16,#31 or #30
        put(e, 0x1e260200 | dst);     // FMOV Wd,S16
        break;
    case RSV_BYTE_MASK:
        put(e, 0x6f090410 | src);     // USHR V16.16B,Vn.16B,#7
        put(e, 0x6f191610);           // USRA V16.8H,V16.8H,#7
        put(e, 0x6f321610);           // USRA V16.4S,V16.4S,#14
        put(e, 0x6f641610);           // USRA V16.2D,V16.2D,#28
        put(e, 0x6e034610);           // INS V16.B[1],V16.B[8]
        put(e, 0x0e023e00 | dst);     // UMOV Wd,V16.H[0]
        break;
    default:
        e->failed = true;
    }
}

static void vector_bank(Emit *e, const RSPlan *p, bool store)
{
    if (p->floating) {
        // Only keep the stable control register between leaves. A
        // public helper may alter FPSR, even without an explicit FP
        // operation, so guest status never lives through C dispatch.
        if (store) {
            put(e, 0xd53b4420 | r);
            access_reg(e, true, 4, r, frame, SLOT(guest_fpsr));
        }
        unsigned bypass = 0;
        if (e->path == RS_USER) {
            access_reg(e, false, 4, r, frame, SLOT(fp_scope));
            bypass = put(e, 0x37000000 | (1 << 19) | r); // TBNZ Wr,#1
        }
        if (!store) {
            put(e, 0xd53b4400 | r); // MRS FPCR
            access_reg(e, true, 4, r, frame, SLOT(host_fpcr));
            put(e, 0xd53b4420 | r); // MRS FPSR
            access_reg(e, true, 4, r, frame, SLOT(host_fpsr));
            access_reg(e, false, 4, r, frame, SLOT(guest_fpcr));
            put(e, 0xd51b4400 | r);
        } else {
            access_reg(e, false, 4, r, frame, SLOT(host_fpcr));
            put(e, 0xd51b4400 | r);
            access_reg(e, false, 4, r, frame, SLOT(host_fpsr));
            put(e, 0xd51b4420 | r);
        }
        if (e->path == RS_USER) bind(e, bypass, e->n);
        if (!store) {
            access_reg(e, false, 4, r, frame, SLOT(guest_fpsr));
            put(e, 0xd51b4420 | r);
        }
    } else if (p->saturates) {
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

// Legacy 0F 38 forms. V17/V18 and V27/V28 are scratch. The two source
// numbers can be identical and V19..V26 may contain promoted RAM.
static void vector38(Emit *e, unsigned sub, unsigned d, unsigned s, uint32_t q, uint32_t lane)
{
    uint32_t shape = q | lane;
    switch (sub) {
    case 0: // PSHUFB. Bit 7 must zero a byte; the middle bits are ignored.
        put(e, q ? 0x4f04e5f1 : 0x0f04e4f1); // MOVI v17, #0x8f / #0x87
        op2(e, q | 0x0e201c00, 17, s, 17);
        op2(e, q | 0x0e000000, d, d, 17);
        break;
    case 1: case 2:
        op2(e, shape | 0x0e20bc00, d, d, s);
        break;
    case 3: case 5: case 6: case 7:
        op2(e, shape | 0x0e001800, 17, d, s); // UZP1/2 before saturating
        op2(e, shape | 0x0e005800, 18, d, s);
        op2(e, shape | (sub == 3 ? 0x0e200c00 : sub == 7 ? 0x0e202c00 : 0x2e208400), d, 17, 18);
        break;
    case 4: // PMADDUBSW. Widen unsigned and signed halves separately.
        put(e, 0x2f08a411 | (d << 5)); // UXTL
        put(e, 0x0f08a412 | (s << 5)); // SXTL
        op2(e, 0x4e609c00, 17, 17, 18);
        if (q) {
            put(e, 0x6f08a41b | (d << 5));
            put(e, 0x4f08a41c | (s << 5));
            op2(e, 0x4e609c00, 27, 27, 28);
        }
        op2(e, 0x4e401800, 18, 17, q ? 27 : 17);
        op2(e, 0x4e405800, 17, 17, q ? 27 : 17);
        op2(e, q | 0x0e600c00, d, 18, 17);
        break;
    case 8: case 9: case 10:
        put(e, shape | 0x0e20a811 | (s << 5)); // CMLT, CMEQ zero
        put(e, shape | 0x0e209812 | (s << 5));
        op2(e, q | 0x2e201c00, d, d, 17);
        op2(e, shape | 0x2e208400, d, d, 17);
        op2(e, q | 0x0e601c00, d, d, 18);
        break;
    case 11: // PMULHRSW wraps (-32768)^2, unlike SQRDMULH.
        op2(e, 0x0e60c000, 17, d, s);
        if (q) op2(e, 0x4e60c000, 18, d, s);
        put(e, 0x0f118c00 | (17 << 5) | d);
        if (q) put(e, 0x4f118c00 | (18 << 5) | d);
        break;
    case 0x1c: case 0x1d: case 0x1e:
        put(e, shape | 0x0e20b800 | (s << 5) | d);
        break;
    case 0x28:
        op2(e, 0x4e801800, 17, d, d);
        op2(e, 0x4e801800, 18, s, s);
        op2(e, 0x0ea0c000, d, 17, 18);
        break;
    case 0x29: op2(e, 0x6ee08c00, d, d, s); break;
    case 0x2b: // Narrow to a scratch first in case d == s.
        put(e, 0x2e612811 | (d << 5));
        put(e, 0x6e612811 | (s << 5));
        op2(e, 0x4ea01c00, d, 17, 17);
        break;
    case 0x37: op2(e, 0x4ee03400, d, d, s); break;
    case 0x38: case 0x39: case 0x3a: case 0x3b:
    case 0x3c: case 0x3d: case 0x3e: case 0x3f:
        op2(e, shape | (sub < 0x3c ? 0x0e206c00 : 0x0e206400) |
               ((sub & 2) ? 0x20000000 : 0), d, d, s);
        break;
    case 0x40: op2(e, 0x4ea09c00, d, d, s); break;
    case 0x41: // PHMINPOSUW. The first matching lane wins ties.
        put(e, 0x6e71a811 | (s << 5)); // UMINV h17
        put(e, 0x4e020632);            // DUP v18.8h, v17.h[0]
        op2(e, 0x6e608c00, 18, s, 18);
        put(e, 0x0f088652);            // SHRN v18.8b, v18.8h, #8
        put(e, 0x9e660240 | a);        // FMOV x12, d18
        put(e, 0xdac0018c);            // RBIT, CLZ, LSR #3
        put(e, 0xdac0118c);
        put(e, 0x53037d8c);
        put(e, 0x4e061d91);            // INS v17.h[1], w12
        op2(e, 0x4ea01c00, d, 17, 17);
        break;
    default: e->failed = true; break;
    }
}

static void mask_lanes(Emit *e, unsigned d, bool pd, unsigned keep)
{
    unsigned size = pd ? 8 : 4;
    if (!(keep & (pd ? 3 : 15))) {
        put(e, 0x4f00e400 | d); // MOVI #0
        return;
    }
    for (unsigned i = 0; i < 16 / size; i++)
        if (!(keep & (1u << i))) // INS vD.{s,d}[i], {w,x}zr
            put(e, 0x4e001fe0 | (((2*i + 1) * size) << 16) | d);
}

static void vector_media(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    unsigned code = o->extra + (o->cc == RSV_MEDIA3A ? 0x100 : 0), imm = o->imm;
    if (rs_media_masked(code)) {
        // Compare the original XMM0 lanes, including when d or s is XMM0.
        unsigned size = code == 0x10 ? 0 : code == 0x14 ? 2 : 3;
        put(e, 0x4e20a811 | (size << 22));    // CMLT V17, V0, #0
        op2(e, 0x6ea01c00, d, s, 17);        // BIT
    } else if (code == 0x2a) {
        op2(e, 0x4ea01c00, d, s, s);
    } else if (code == 0x121) {
        unsigned to = (imm >> 4) & 3, from = imm >> 6;
        put(e, 0x6e040400 | (to << 19) | (from << 13) | (s << 5) | d);
        mask_lanes(e, d, false, ~imm);
    } else if (rs_media_short(code)) {
        // Widen only the low half, repeating for byte-to-dword etc.
        unsigned lane = (code & 7) < 3 ? 1 : (code & 7) < 5 ? 2 : 4;
        unsigned out = (code & 7) == 0 ? 2 : (code & 7) == 1 || (code & 7) == 3 ? 4 : 8;
        while (lane < out) {
            put(e, ((code & 0x10) ? 0x2f00a400 : 0x0f00a400) | (lane << 19) | (s << 5) | d);
            lane *= 2;
            s = d;
        }
    } else if (code == 0x142) {
        // Window j of D compared with one broadcast byte from S.
        // Widen on the first difference, then accumulate three more.
        // V27 keeps both inputs live until all four windows are read.
        for (unsigned j = 0; j < 4; j++) {
            unsigned a = (imm & 4) + j, b = (imm & 3) * 4 + j;
            if (a) op2(e, 0x6e000000 | (a << 11), 17, d, d);
            put(e, 0x0e010400 | (b << 17) | (s << 5) | 18);
            op2(e, j ? 0x2e205000 : 0x2e207000, 27, a ? 17 : d, 18);
        }
        op2(e, 0x4ea01c00, d, 27, 27);
    } else { // BLENDPS, BLENDPD, PBLENDW. No run-time control load.
        unsigned bytes = code == 0x10e ? 2 : code == 0x10c ? 4 : 8;
        unsigned lanes = 16 / bytes;
        if (s == d) return;
        if ((imm & ((1u << lanes)-1)) == (1u << lanes)-1) {
            op2(e, 0x4ea01c00, d, s, s);
            return;
        }
        for (unsigned i = 0; i < lanes; i++)
            if (imm & (1u << i)) put(e, 0x6e000400 | ((2*i+1)*bytes << 16) |
                                      (i*bytes << 11) | (s << 5) | d);
    }
}

static void vector_horizontal(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    uint32_t prec = o->extra ? (1u << 22) : 0;
    uint32_t evens = 0x4e801800 | prec, odds = 0x4e805800 | prec; // UZP1, UZP2
    switch (o->cc) {
    case RSF_HADD:
        op2(e, 0x6e20d400 | prec, d, d, s); // FADDP
        break;
    case RSF_HSUB:
        op2(e, evens, 17, d, s);
        op2(e, odds, 18, d, s);
        op2(e, 0x4ea0d400 | prec, d, 17, 18);
        break;
    case RSF_ADDSUB:
        // Only compute the selected operations. Combining full-width
        // ADD and SUB with a select leaks exceptions from unused lanes.
        op2(e, evens, 17, d, d);
        op2(e, evens, 18, s, s);
        op2(e, 0x4ea0d400 | prec, 17, 17, 18);
        op2(e, odds, 18, d, d);
        op2(e, odds, d, s, s);
        op2(e, 0x4e20d400 | prec, d, 18, d);
        op2(e, 0x4e803800 | prec, d, 17, d); // ZIP1
        break;
    case RSF_DOT: {
        unsigned all = o->extra ? 3 : 15, inputs = (o->imm >> 4) & all;
        if (!inputs) { mask_lanes(e, d, o->extra, 0); return; }
        if (inputs != all) {
            if (s != d) {
                op2(e, 0x4ea01c00, 17, s, s);
                s = 17;
                mask_lanes(e, s, o->extra, inputs);
            }
            mask_lanes(e, d, o->extra, inputs);
        }
        op2(e, 0x6e20dc00 | prec, d, d, s); // FMUL, no contraction
        op2(e, 0x6e20d400 | prec, d, d, d);
        if (!o->extra) op2(e, 0x6e20d400, d, d, d);
        break;
    }
    default: e->failed = true; return;
    }
    // Detect NaNs before the output mask can hide them.
    if (e->checked) put(e, 0x6ea0c800 | prec | (d << 5) | 18);
    if (o->cc == RSF_DOT) mask_lanes(e, d, o->extra, o->imm);
}

// RCP and RSQRT ignore MXCSR rounding, flush tiny inputs and
// outputs, and leave the sticky flags alone. Match rs_recip_soft's
// division and double-precision square root exactly. In particular,
// negative nonzero roots produce the negative indefinite NaN. FZ
// is selected only for this leaf sequence, also inside an AFP chain.
static void vector_recip(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    put(e, 0xd53b4400 | a); // MRS FPCR
    put(e, 0xd53b4420 | b); // MRS FPSR
    imm(e, r, 1u << 24);
    put(e, 0xd51b4400 | r);
    if (o->cc == RSF_RSQRT) {
        put(e, 0x0e617811 | (s << 5)); // FCVTL V17.2D,Vn.2S
        put(e, 0x4e617812 | (s << 5)); // FCVTL2 V18.2D,Vn.4S
        put(e, 0x6ee1fa31);            // FSQRT V17.2D,V17.2D
        put(e, 0x6ee1fa52);
        put(e, 0x6f03f61b);            // FMOV V27.2D,#1
        put(e, 0x6e71ff71);            // FDIV V17.2D,V27.2D,V17.2D
        put(e, 0x6e72ff72);
        put(e, 0x0e616a31);            // FCVTN V17.2S,V17.2D
        put(e, 0x4e616a51);            // FCVTN2 V17.4S,V18.2D
        put(e, 0x6f210412 | (s << 5)); // USHR V18.4S,Vn.4S,#31
        put(e, 0x6f3f5651);            // SLI V17.4S,V18.4S,#31
    } else {
        put(e, 0x4f03f611); // FMOV V17.4S,#1
        op2(e, 0x6e20fc00, 17, 17, s);
    }
    put(e, 0xd51b4400 | a);
    put(e, 0xd51b4420 | b);
    if (o->rep) put(e, 0x6e040400 | (17 << 5) | d);
    else op2(e, 0x4ea01c00, d, 17, 17);
}

// Legacy CMPPS/CMPPD/CMPSS/CMPSD. AH supplies x86 input and flag
// handling. Only LT/LE and their complements signal on quiet NaNs.
// For unordered, run the quiet compare on the original pair for flags,
// then detect either NaN from its magnitude without extra FP exceptions.
static void vector_compare(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    uint32_t pred = o->imm & 3;
    uint32_t shape = (o->extra ? 1u << 22 : 0) | (o->rep ? 1u << 28 : 0);
    if (pred == 1 || pred == 2) {
        op2(e, (pred == 1 ? 0x6ea0e400 : 0x6e20e400) | shape, 17, s, d);
    } else {
        op2(e, 0x4e20e400 | shape, 17, d, s);
        if (pred == 3) {
            uint32_t shl = o->extra ? 0x4f415400 : 0x4f215400;
            put(e, shl | (d << 5) | 18);
            put(e, shl | (s << 5) | 27);
            if (o->extra) {
                put(e, 0xd2fffc0c); // MOV X12,#0xffe0000000000000
                put(e, 0x4e080d9c); // DUP V28.2D,X12
            } else put(e, 0x4f0767fc); // MOVI V28.4S,#255,LSL #24
            uint32_t hi = o->extra ? 0x6ee03400 : 0x6ea03400;
            op2(e, hi, 18, 18, 28);
            op2(e, hi, 27, 27, 28);
            op2(e, 0x4ea01c00, 17, 18, 27);
        }
    }
    if (o->imm & 4) put(e, 0x6e205a31); // NOT V17.16B,V17.16B
    if (o->rep) put(e, (o->extra ? 0x6e080400 : 0x6e040400) | (17 << 5) | d);
    else op2(e, 0x4ea01c00, d, 17, 17);
}

static void vector_float(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    bool scalar = o->rep != 0;
    unsigned dest = scalar ? 17 : d;
    uint32_t prec = o->extra ? (1u << 22) : 0;
    if (e->checked && (o->cc == RSF_MIN || o->cc == RSF_MAX)) {
        // Ordered strict comparison and bit-select choose the right
        // source on signed-zero ties. FCMGT signals invalid on NaNs.
        unsigned left = o->cc == RSF_MIN ? s : d;
        unsigned right = o->cc == RSF_MIN ? d : s;
        op2(e, (scalar ? 0x7ea0e400 : 0x6ea0e400) | prec, 18, left, right);
        op2(e, 0x6e601c00, 18, d, s);
        if (scalar) put(e, (o->extra ? 0x6e080400 : 0x6e040400) | (18 << 5) | d);
        else op2(e, 0x4ea01c00, d, 18, 18);
        return;
    }
    switch (o->cc) {
    case RSV_COMPARE: vector_compare(e, o, d, s); return;
    case RSF_RCP: case RSF_RSQRT: vector_recip(e, o, d, s); return;
    case RSV_LOW64:  put(e, 0x6e084400 | (s << 5) | d); return; // INS D[0], D[1]
    case RSV_HIGH64: put(e, 0x6e180400 | (s << 5) | d); return; // INS D[1], D[0]
    case RSV_ANDPS:  op2(e, 0x4e201c00, d, d, s); return;
    case RSV_ANDNPS: op2(e, 0x4e601c00, d, s, d); return;
    case RSV_ORPS:   op2(e, 0x4ea01c00, d, d, s); return;
    case RSV_XORPS:  op2(e, 0x6e201c00, d, d, s); return;
    case RSV_ALIGNED: case RSV_UNALIGNED:
        if (!scalar) { op2(e, 0x4ea01c00, d, s, s); return; }
        dest = s;
        break;
    case RSF_SQRT:
        put(e, (scalar ? 0x1e21c000 : 0x6ea1f800) | prec | (s << 5) | dest);
        break;
    default: {
        uint32_t word;
        switch (o->cc) {
        case RSF_ADD: word = scalar ? 0x1e202800 : 0x4e20d400; break;
        case RSF_MUL: word = scalar ? 0x1e200800 : 0x6e20dc00; break;
        case RSF_SUB: word = scalar ? 0x1e203800 : 0x4ea0d400; break;
        case RSF_MIN: word = scalar ? 0x1e205800 : 0x4ea0f400; break;
        case RSF_DIV: word = scalar ? 0x1e201800 : 0x6e20fc00; break;
        case RSF_MAX: word = scalar ? 0x1e204800 : 0x4e20f400; break;
        default: e->failed = true; return;
        }
        op2(e, word | prec, dest, d, s);
        break;
    }
    }
    // A signaling comparison makes even quiet NaN propagation
    // observable via IOC. A scalar form never inspects inactive lanes.
    if (e->checked && rs_fp_arithmetic(o->cc))
        put(e, (scalar ? 0x7ea0c800 : 0x6ea0c800) | prec | (dest << 5) | 18);
    // Legacy scalar forms leave the high lanes as they were.
    if (scalar) put(e, (o->extra ? 0x6e080400 : 0x6e040400) | (dest << 5) | d);
}

static void vector_shuffle(Emit *e, const RSOp *o, unsigned d, unsigned s, uint32_t q)
{
    unsigned cc = o->cc, control = o->imm;
    if (cc == RSV_ALIGNR) {
        // EXT uses a concatenation in low-to-high order. Beyond the
        // first register the second half of the window must be zero.
        if (control < o->width) {
            op2(e, q | 0x2e000000 | (control << 11), d, s, d);
        } else if (control >= 2u * o->width) {
            put(e, q | 0x0f00e400 | d);
        } else if (control > o->width) {
            put(e, q | 0x0f00e411);
            op2(e, q | 0x2e000000 | ((control-o->width) << 11), d, d, 17);
        }
        return;
    }
    bool pair = cc == RSV_SHUFPS || cc == RSV_SHUFPD;
    unsigned bytes = cc == RSV_SHUFPD ? 8 : cc >= RSV_SHUFD ? 4 : 2;
    unsigned base = cc == RSV_SHUFHW ? 4 : 0;
    unsigned bits = bytes == 8 ? 1 : 2, count = 1u << bits;
    if ((!pair || s == d) && (bytes == 8 ? (control & 3) == 2 : control == 0xe4)) {
        if (d != s) op2(e, q | 0x0ea01c00, d, s, s);
        return;
    }
    if ((!pair || s == d) && o->width == bytes*count &&
        (bytes == 8 ? (control & 1) == ((control >> 1) & 1) : control == (control & 3) * 85)) {
        unsigned from = control & (count-1);
        put(e, q | 0x0e000400 | ((2*from+1)*bytes << 16) | (s << 5) | d); // DUP
        return;
    }
    // Seed from the unmodified source so unchanged lanes cost nothing,
    // including the other half of PSHUFLW and PSHUFHW. V17 keeps the
    // original low elements live even when d is the only source.
    op2(e, q | 0x0ea01c00, 17, s, s);
    for (unsigned i = 0; i < count; i++) {
        unsigned reg = pair && i < count/2 ? d : s;
        unsigned from = base + ((control >> (i*bits)) & (count-1)), to = base+i;
        if (reg != s || from != to)
            put(e, 0x6e000400 | ((2*to+1)*bytes << 16) | (from*bytes << 11) | (reg << 5) | 17);
    }
    op2(e, q | 0x0ea01c00, d, 17, 17);
}

// AFP with all exceptions masked. SCVTF and FRINTX use the guest
// rounding mode. The truncating form must not pre-round. FCVTZS
// saturates outside the signed range and returns zero for NaN, while
// x86 returns INT32_MIN for either error. Test the unrounded magnitude
// as integer bits, preserving every FP exception generated by ARM.
// No representable single lies between INT32_MAX and 2^31. Selecting
// INT32_MIN for exactly -2^31 is harmless and raises no extra invalid.
static void vector_convert32(Emit *e, const RSOp *o, unsigned d, unsigned s)
{
    if (!o->extra && !o->rep) {
        put(e, 0x4e21d800 | (s << 5) | d); // SCVTF Vd.4S,Vn.4S
        return;
    }
    put(e, 0x4f215411 | (s << 5)); // SHL V17.4S,Vn.4S,#1 (discard sign)
    put(e, 0x4f0467d2);            // MOVI V18.4S,#0x9e,LSL #24
    put(e, 0x6eb23e31);            // CMHS V17.4S,V17.4S,V18.4S
    if (!o->rep) {
        put(e, 0x6e219810 | (s << 5)); // FRINTX V16.4S,Vn.4S
        s = 16;
    }
    put(e, 0x4ea1b800 | (s << 5) | d); // FCVTZS Vd.4S,Vn.4S
    put(e, 0x4f046412);                // MOVI V18.4S,#0x80,LSL #24
    put(e, 0x6eb11e40 | d);            // BIT Vd.16B,V18.16B,V17.16B
}

static void vector_op(Emit *e, const RSOp *o, unsigned pointer)
{
    unsigned d = o->dst, s = o->src, width = o->width;
    if (width == 8 && (o->cc == RSV_LOW64 || o->cc == RSV_HIGH64)) {
        // LD1/ST1 {Vt.D}[lane] transfers exactly one doubleword. Unlike
        // LDR D it preserves the other half of the destination.
        uint32_t high = o->cc == RSV_HIGH64 ? 0x40000000u : 0;
        put(e, high | (pointer << 5) | (d == RS_MEM ? 0x0d008400 | s : 0x0d408400 | d));
        return;
    }
    if (d == RS_MEM) {
        vector_transfer(e, true, width, s, pointer, 0);
        return;
    }
    if (s == RS_MEM) {
        // MOVSS/MOVSD from memory clear the rest of the register. The
        // register forms below merge a lane and preserve the high bits.
        if (o->cc == RSV_MOVE || (o->cc == RSV_UNALIGNED && o->rep)) {
            vector_transfer(e, false, width, d, pointer, 0);
            return;
        }
        s = 16;
        vector_transfer(e, false, width, s, pointer, 0);
    }
    if (rs_xmm_encoding(o->cc)) {
        if (o->cc == RSV_MEDIA38 || o->cc == RSV_MEDIA3A) vector_media(e, o, d, s);
        else if (rs_fp_horizontal_op(o->cc)) vector_horizontal(e, o, d, s);
        else if (o->cc == RSV_CONVERT32) vector_convert32(e, o, d, s);
        else vector_float(e, o, d, s);
        return;
    }
    uint32_t q = width == 16 ? 0x40000000 : 0;
    uint32_t size = (uint32_t)o->extra << 22;
    if (rs_vector_shift(o->cc)) {
        // Group 12/13/14 always uses one register as both operands.
        // Use the scalar D form for a single MMX qword. An oversized
        // logical shift in either direction becomes USHR by its width.
        unsigned count = o->imm, bits = 8u << o->extra;
        if (!count) return;
        bool left = o->cc == RSV_LSLI && count < bits;
        if (count > bits) count = bits;
        unsigned literal = left ? bits + count : 2 * bits - count;
        uint32_t op = left ? 0x0f005400 : o->cc == RSV_ASRI ? 0x0f000400 : 0x2f000400;
        if (!q && bits == 64) op |= 0x50000000;
        put(e, op | q | (literal << 16) | (d << 5) | d);
        return;
    }
    if (rs_shuffle(o->cc)) {
        vector_shuffle(e, o, d, s, q);
        return;
    }
    if (o->cc >= RSV_MAP38) {
        vector38(e, o->cc & 0x7f, d, s, q, size);
        return;
    }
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
