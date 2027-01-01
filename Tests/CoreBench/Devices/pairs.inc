/* Appended after lock.inc to the test copy of i286c/v30patch.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define CHECK_PAIR(test) do { if (!(test)) { \
    fprintf(stderr, "word pair check %d: %s\n", __LINE__, #test); return 0; \
} } while (0)

__attribute__((visibility("default"))) int check_i286_pairs(void)
{
    I286STAT saved = i286core.s;
    UINT8 ranges[4][68], ivt[56];
    for (unsigned i = 0; i < 4; ++i) memcpy(ranges[i], mem + ((i+1)<<16) - 4, 68);
    memcpy(ivt, mem, sizeof ivt);
    for (unsigned v = 5; v <= 13; ++v) {
        STOREINTELWORD(mem + v*4, 0x200 + v);
        STOREINTELWORD(mem + v*4 + 2, 0x6000);
    }

    /* Last override wins. A fault on the segment word must not
     * change AX even when the first word was in bounds. */
    for (unsigned nec = 0; nec < 2; ++nec)
    for (unsigned op = 0xc4; op <= 0xc5; ++op)
    for (unsigned ad = 0xfffc; ad <= 0xffff; ++ad) {
        UINT8 code[] = {0x26, 0x36, (UINT8)op, 6, (UINT8)ad, 0xff};
        lock_case(code, sizeof code);
        CPU_TYPE = nec ? CPUTYPE_V30 : 0;
        for (unsigned i = 0; i < 4; ++i)
            mem[SS_BASE + ((ad + i) & 0xffff)] = (UINT8)(0x31 + i);
        if (nec) v30c_step();
        else i286c_step();
        if (!nec && (ad & 1)) {
            CHECK_PAIR(I286_CS == 0x6000 && I286_IP == 0x20d);
            CHECK_PAIR(I286_SP == 58 && LOADINTELWORD(mem + SS_BASE + 58) == 0);
            CHECK_PAIR(I286_AX == 0x57b3 && I286_ES == 0x4000 && I286_DS == 0x2000);
        }
        else {
            CHECK_PAIR(I286_SP == 64 && I286_IP == sizeof code && I286_AX == 0x3231);
            CHECK_PAIR(I286_ES == (op == 0xc4 ? 0x3433 : 0x4000));
            CHECK_PAIR(I286_DS == (op == 0xc5 ? 0x3433 : 0x2000));
        }
        CHECK_PAIR(SS_FIX == SS_BASE && DS_FIX == DS_BASE && !I286_PREFIX);
        CHECK_PAIR(ES_BASE == (UINT32)I286_ES * 16 && DS_BASE == (UINT32)I286_DS * 16);
    }

    /* Signed endpoints, just outside each endpoint and a reversed
     * interval. The second word wraps to SS:0000 for both CPUs. */
    for (unsigned nec = 0; nec < 2; ++nec)
    for (int x = -4; x <= 4; ++x) {
        static const UINT8 code[] = {0x36, 0x62, 6, 0xfe, 0xff};
        lock_case(code, sizeof code);
        CPU_TYPE = nec ? CPUTYPE_V30 : 0;
        I286_AX = (UINT16)x;
        STOREINTELWORD(mem + SS_BASE + 0xfffe, (UINT16)(x ? -3 : 3));
        STOREINTELWORD(mem + SS_BASE, (UINT16)(x ? 3 : -3));
        if (nec) v30c_step();
        else i286c_step();
        if (x == -4 || !x || x == 4) {
            CHECK_PAIR(I286_CS == 0x6000 && I286_IP == 0x205 && I286_SP == 58);
            CHECK_PAIR(LOADINTELWORD(mem + SS_BASE + 58) == (nec ? sizeof code : 0));
        }
        else CHECK_PAIR(I286_SP == 64 && I286_IP == sizeof code);
    }
    static const UINT8 ops[] = {0x62, 0xc4, 0xc5};
    for (unsigned i = 0; i < sizeof ops; ++i) {
        UINT8 code[] = {0xf0, 0x26, ops[i], 0xc0};
        lock_case(code, sizeof code);
        i286c_step();
        CHECK_PAIR(I286_CS == 0x6000 && I286_IP == 0x206 && I286_SP == 58);
        CHECK_PAIR(LOADINTELWORD(mem + SS_BASE + 58) == 0);
    }

    memcpy(mem, ivt, sizeof ivt);
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16) - 4, ranges[i], 68);
    i286core.s = saved;
    return 1;
}
#undef CHECK_PAIR
