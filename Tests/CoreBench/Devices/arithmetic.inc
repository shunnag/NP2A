/* Appended to the test copy of i286c/v30patch.c after lock.inc.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define CHECK_ARITH(test) do { if (!(test)) { \
    fprintf(stderr, "arithmetic check %d: %s\n", __LINE__, #test); return 0; \
} } while (0)

static void arith_step(unsigned nec, const UINT8 code[3], UINT32 dividend, unsigned word, int divisor)
{
    lock_case(code, 3);
    CPU_TYPE = nec ? CPUTYPE_V30 : 0;
    I286_AX = (UINT16)dividend;
    I286_DX = word ? (UINT16)(dividend >> 16) : 0xbeef;
    I286_BX = (UINT16)divisor;
    if (nec) v30c_step();
    else i286c_step();
}

static int divide_frame(unsigned nec)
{
    return I286_CS == 0x6000 && I286_IP == 0x200 && I286_SP == 58 &&
           LOADINTELWORD(mem + SS_BASE + 58) == (nec ? 3 : 0) &&
           LOADINTELWORD(mem + SS_BASE + 60) == 0x1000 &&
           (LOADINTELWORD(mem + SS_BASE + 62) & 0xf002) == (nec ? 0xf002 : 2);
}

__attribute__((visibility("default"))) int check_i286_arithmetic(void)
{
    I286STAT saved = i286core.s;
    UINT8 ranges[4][64], ivt[4];
    for (unsigned i = 0; i < 4; ++i) memcpy(ranges[i], mem + ((i+1)<<16), 64);
    memcpy(ivt, mem, sizeof ivt);
    STOREINTELWORD(mem, 0x200);
    STOREINTELWORD(mem + 2, 0x6000);
    for (unsigned nec = 0; nec < 2; ++nec) {
        for (unsigned w = 0; w < 2; ++w) {
            const UINT8 divide[] = {0x26, (UINT8)(0xf6 + w), 0xfb}; /* IDIV BL/BX */
            const int edge = w ? 32768 : 128;
            const int quotients[] = {-edge-1, -edge, 1-edge, -1, 0, 1, edge-1, edge, edge+1};
            const int wide[] = {-32768,-32767,-257,-129,-128,-3,-2,-1,0,1,2,3,127,128,255,256,32766,32767};
            const unsigned count = w ? sizeof wide / sizeof wide[0] : 256;
            for (unsigned j = 0; j < count; ++j) {
                int den = w ? wide[j] : (int)j - 128;
                for (unsigned k = 0; k < sizeof quotients / sizeof quotients[0]; ++k) {
                    int q = quotients[k];
                    UINT32 bits = (UINT32)(q * den);
                    arith_step(nec, divide, bits, w, den);
                    if (!den || q < -edge + (int)nec || q >= edge) {
                        CHECK_ARITH(divide_frame(nec));
                        CHECK_ARITH(I286_AX == (UINT16)bits);
                        CHECK_ARITH(I286_DX == (w ? (UINT16)(bits >> 16) : 0xbeef));
                    } else {
                        CHECK_ARITH(I286_CS == 0x1000 && I286_IP == 3 && I286_SP == 64);
                        CHECK_ARITH(I286_AX == (w ? (UINT16)q : (UINT8)q));
                        CHECK_ARITH(I286_DX == (w ? 0 : 0xbeef));
                    }
                }
            }
            /* Reject host signed overflow without executing INT_MIN / -1. */
            arith_step(nec, divide, w ? 0x80000000U : 0x8000, w, -1);
            CHECK_ARITH(divide_frame(nec));
            CHECK_ARITH(I286_AX == (w ? 0 : 0x8000) && I286_DX == (w ? 0x8000 : 0xbeef));
        }
        const UINT8 product[] = {0x26,0xf7,0xe3}; /* MUL BX */
        arith_step(nec, product, 0xffff, 1, 0xffff);
        CHECK_ARITH(I286_AX == 1 && I286_DX == 0xfffe && I286_OV && (I286_FLAG & C_FLAG));
        const UINT8 aam[] = {0x26,0xd4,6}, zero[] = {0x26,0xd4,0}, aad[] = {0x26,0xd5,6};
        arith_step(nec, aam, 30, 0, 0);
        CHECK_ARITH(I286_AX == 0x500 && (I286_FLAG & Z_FLAG));
        arith_step(nec, zero, 0x9334, 0, 0);
        CHECK_ARITH(divide_frame(nec) && I286_AX == 0x9334);
        arith_step(nec, aad, 0x503, 0, 0);
        CHECK_ARITH(I286_AX == (nec ? 53 : 33));
        /* Normal division would overflow. The recorded 286 loses a
         * high trial bit and accepts the most negative byte instead. */
        const UINT8 special[] = {0x26,0xf6,0xfb};
        arith_step(nec, special, 0x63b9, 0, -71);
        if (nec) CHECK_ARITH(divide_frame(1) && I286_AX == 0x63b9);
        else CHECK_ARITH(I286_AX == 0x3980 && I286_IP == 3 && I286_SP == 64);
    }
    memcpy(mem, ivt, sizeof ivt);
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), ranges[i], 64);
    i286core.s = saved;
    return 1;
}
#undef CHECK_ARITH
