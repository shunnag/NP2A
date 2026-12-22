/* Appended only to the temporary build of rs/x87.c. Compare decoded,
 * masked loops with the ordinary sequence, including the operand slot,
 * the final SoftFloat environment and every byte of aliased storage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#define XCHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: case %u: %s\n", __FILE__, __LINE__, id, #expr); return 0; \
} } while (0)

static uint32_t x87_sample(void)
{
    static uint32_t word = 0x98212000;
    word ^= word << 13;
    word ^= word >> 17;
    word ^= word << 5;
    return word;
}

static uint64_t x87_operand(void)
{
    // Binary64 signed zero, subnormal, infinity, signaling and quiet NaN
    // plus a mixture of ordinary values and exponent extremes.
    static const uint64_t edges[] = {
        0, 1, UINT64_C(0x7ff0000000000000), UINT64_C(0x7ff0000000000021),
        UINT64_C(0x7ff800000000005a), UINT64_C(0x3ff0000000000000),
        UINT64_C(0x0010000000000000), UINT64_C(0x7fefffffffffffff)
    };
    uint32_t a = x87_sample(), b = x87_sample();
    if (a & 1) return edges[(a >> 1) & 7] | ((uint64_t)(b >> 31) << 63);
    return (uint64_t)a << 32 | b;
}

__attribute__((visibility("default"))) int rs_x87_loop_check(void)
{
    static const uint8_t groups[] = {0, 1, 4, 5, 6, 7};
    static const uint8_t width[] = {4, 4, 8, 2};
    enum { trials = 32768 };
    for (unsigned id = 0; id < trials; ++id) {
        RSOp ops[RS_MAX_OPS] = {0};
        int stride[RS_MAX_OPS] = {0};
        uint8_t bytes[256], before[256], expected[256], *p[RS_MAX_OPS] = {0};
        for (unsigned j = 0; j < sizeof(bytes); j += 8) {
            uint64_t q = x87_operand();
            memcpy(bytes + j, &q, 8);
        }
        memcpy(before, bytes, sizeof(bytes));
        bool ram = (id >> 4) & 1;
        unsigned runs = 2 + x87_sample() % 15;
        unsigned n = 1 + x87_sample() % 5;
        if (ram) {
            bool reduce = (id >> 5) & 1;
            n += 2;
            for (unsigned j = 0; j < n; ++j) {
                unsigned fmt = x87_sample() % 4;
                unsigned group = j ? groups[x87_sample() % 6] : 0;
                bool output = j + 1 == n;
                ops[j] = (RSOp){
                    .kind = RS_X87, .width = width[fmt], .dst = output ? RS_MEM : RS_NONE,
                    .src = output ? RS_NONE : RS_MEM, .opcode = 0xd8 + 2 * fmt + (!j || output),
                    .imm = (output ? 3 : group) << 3
                };
                p[j] = bytes + (j ? 128 + 16 * j : 64);
                if ((id & 0x180) == 0x180) stride[j] = (int)(x87_sample() % 5) - 2;
                if (output && reduce) {
                    ops[j] = (RSOp){.kind = RS_X87, .opcode = 0xde,
                                    .imm = 0xc1 + (group << 3) + x87_sample() % 7};
                    p[j] = NULL;
                } else if (output) {
                    // Initial, intermediate, partial or disjoint feedback.
                    p[j] = (id & 0x40) ? p[0] : p[1] + (id >> 7) % 12;
                }
            }
        } else {
            unsigned dst = (id & 0x20) ? 0 : x87_sample() % 8;
            for (unsigned j = 0; j < n; ++j) {
                unsigned op = dst ? 0xdc : 0xd8;
                unsigned i = dst ? dst : x87_sample() % 8;
                ops[j] = (RSOp){.kind = RS_X87, .opcode = op,
                                .imm = 0xc0 + (groups[x87_sample() % 6] << 3) + i};
            }
        }
        FPU_CTRLWORD = 0x7f | ((id & 15) << 8);
        FPU_STATUSWORD = x87_sample() & 0x473f;
        FPU_STAT_TOP = x87_sample() & 7;
        for (unsigned j = 0; j < 9; ++j) {
            FPU_STAT.tag[j] = x87_sample() % 4;
            FPU_STAT.reg[j].d = np2a_f80_from_f64(x87_operand());
        }
        FPU_STAT.mmxenable = id & 1;
        rs_x87_select();
        softfloat_exceptionFlags = softfloat_flag_inexact;
        FPU_STAT_S initial = FPU_STAT;
        unsigned status = FPU_STATUSWORD, rounding = softfloat_roundingMode;
        for (unsigned iteration = 0; iteration < runs; ++iteration) {
            for (unsigned j = 0; j < n; ++j) {
                if (p[j]) memory(ops + j, p[j] + stride[j] * (int)iteration);
                else compute(ops + j);
            }
        }
        FPU_STAT_S reference = FPU_STAT;
        unsigned fsw = FPU_STATUSWORD, flags = softfloat_exceptionFlags;
        XCHECK(extF80_roundingPrecision == 80 && softfloat_roundingMode == rounding);
        memcpy(expected, bytes, sizeof(bytes));
        FPU_STAT = initial;
        FPU_STATUSWORD = status;
        softfloat_exceptionFlags = softfloat_flag_inexact;
        memcpy(bytes, before, sizeof(bytes));
        XCHECK(ram ? temporary_loop(ops, n, p, stride, runs) : accumulator_loop(ops, n, runs));
        XCHECK(FPU_STATUSWORD == fsw && softfloat_exceptionFlags == flags);
        XCHECK(extF80_roundingPrecision == 80 && softfloat_roundingMode == rounding);
        XCHECK(FPU_STAT_TOP == reference.top && FPU_STAT.mmxenable == reference.mmxenable);
        for (unsigned j = 0; j < 9; ++j) {
            XCHECK(FPU_STAT.tag[j] == reference.tag[j]);
            XCHECK(!memcmp(FPU_STAT.reg[j].b, reference.reg[j].b, 10));
        }
        XCHECK(!memcmp(bytes, expected, sizeof(bytes)));
    }
    printf("RS x87: %d masked register and RAM loops match individual instructions\n", trials);
    return 1;
}
