/* Appended after lock.inc to the test copy of i286c/v30patch.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define CHECK_WORD(test) do { if (!(test)) { \
    fprintf(stderr, "word boundary check %d: %s\n", __LINE__, #test); return 0; \
} } while (0)

static int word_frame(unsigned vector, unsigned sp)
{
    return I286_CS == 0x6000 && I286_IP == 0x200 + vector && I286_SP == sp &&
           LOADINTELWORD(mem + SS_BASE + sp) == 0 &&
           LOADINTELWORD(mem + SS_BASE + sp + 2) == 0x1000 &&
           !I286_PREFIX && DS_FIX == DS_BASE && SS_FIX == SS_BASE;
}

__attribute__((visibility("default"))) int check_i286_words(void)
{
    I286STAT saved = i286core.s;
    UINT8 ranges[5][144], ivt[56];
    for (unsigned i = 0; i < 5; ++i) memcpy(ranges[i], mem + ((i+1)<<16) - 64, 144);
    memcpy(ivt, mem, sizeof ivt);
    for (unsigned v = 6; v <= 13; ++v) {
        STOREINTELWORD(mem + v*4, 0x200 + v);
        STOREINTELWORD(mem + v*4 + 2, 0x6000);
    }
    for (unsigned nec = 0; nec < 2; ++nec) {
        for (unsigned r = 0; r < 8; ++r) {
            for (unsigned w = 0; w < 2; ++w) {
                UINT8 code[] = {0x26, (UINT8)(0xc6 + w), (UINT8)(0xc0 + r), 0xb5, 0x5d};
                lock_case(code, sizeof code - !w);
                CPU_TYPE = nec ? CPUTYPE_V30 : 0;
                UINT16 expect[8];
                for (unsigned k = 0; k < 8; ++k) expect[k] = *REG16_B20(0xc0 + k);
                if (w) expect[r] = 0x5db5;
                else if (r < 4) expect[r] = (expect[r] & 0xff00) | 0xb5;
                else expect[r-4] = (expect[r-4] & 0xff) | 0xb500;
                if (nec) v30c_step();
                else i286c_step();
                CHECK_WORD(I286_IP == sizeof code - !w);
                for (unsigned k = 0; k < 8; ++k) CHECK_WORD(*REG16_B20(0xc0 + k) == expect[k]);
            }
            UINT8 pop[] = {0x8f, (UINT8)(0xc0 + r)};
            lock_case(pop, sizeof pop);
            CPU_TYPE = nec ? CPUTYPE_V30 : 0;
            UINT16 old = *REG16_B20(0xc0 + r);
            STOREINTELWORD(mem + SS_BASE + 64, 0xa65e);
            if (nec) v30c_step();
            else i286c_step();
            CHECK_WORD(I286_IP == 2 && I286_SP == (r == 4 && !nec ? 0xa65e : 66));
            CHECK_WORD(*REG16_B20(0xc0 + r) == (nec ? (r == 4 ? 66 : old) : 0xa65e));
        }
        const UINT8 pop_ax[] = {0x58};
        lock_case(pop_ax, sizeof pop_ax);
        CPU_TYPE = nec ? CPUTYPE_V30 : 0;
        STOREINTELWORD(mem + SS_BASE + 64, 0xa65e);
        if (nec) v30c_step();
        else i286c_step();
        CHECK_WORD(I286_AX == 0xa65e && I286_SP == 66 && I286_IP == 1);
    }

    static const UINT8 invalid[][4] = {
        {0x36,0x26,0x8c,0xe2}, {0x26,0x3e,0x8d,0xc2},
        {0x36,0x26,0x8e,0x0f}, {0x26,0x3e,0x8f,0x0f},
        {0x3e,0x26,0xc6,0xc9}, {0x36,0x3e,0xc7,0x8f},
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        lock_case(invalid[i], sizeof invalid[i]);
        i286c_step();
        CHECK_WORD(word_frame(6, 58) && I286_AX == 0x57b3 && I286_ES == 0x4000);
    }
    /* A valid POP consumes its source before a destination #GP. */
    const UINT8 pop_limit[] = {0x26,0x8f,0x06,0xff,0xff};
    lock_case(pop_limit, sizeof pop_limit);
    STOREINTELWORD(mem + SS_BASE + 64, 0x2310);
    STOREINTELWORD(mem + ES_BASE + 0xffff, 0xabcd);
    i286c_step();
    CHECK_WORD(word_frame(13, 60) && LOADINTELWORD(mem + ES_BASE + 0xffff) == 0xabcd);
    /* Check the offset independently from the low physical word. */
    for (unsigned i = 0; i < 3; ++i) {
        const UINT8 code[] = {0x26,0x36,0x89,0x46,0xff};
        lock_case(code, sizeof code);
        I286_SS = 0x3001;
        SS_FIX = SS_BASE = 0x30010;
        I286_BP = i == 0 ? 0xfff0 : i == 1 ? 0xffff : 0;
        UINT32 addr = SS_BASE + (UINT16)(I286_BP - 1);
        STOREINTELWORD(mem + addr, 0xbeef);
        i286c_step();
        if (i == 2) CHECK_WORD(word_frame(13, 58) && LOADINTELWORD(mem + addr) == 0xbeef);
        else CHECK_WORD(I286_IP == sizeof code && LOADINTELWORD(mem + addr) == 0x57b3);
    }
    const UINT8 mov[] = {0x26,0x26,0x26,0x26,0x26,0xc7,0x06,0x08,0x00,0x34,0x12};
    for (unsigned skip = 0; skip <= 1; ++skip) {
        lock_case(mov + skip, sizeof mov - skip);
        i286c_step();
        if (skip) CHECK_WORD(I286_IP == 10 && LOADINTELWORD(mem + ES_BASE + 8) == 0x1234);
        else CHECK_WORD(word_frame(13, 58) && LOADINTELWORD(mem + ES_BASE + 8) == 0);
    }
    /* Exercise whole runs as well as the one-element vector budgets. */
    static const UINT8 opcodes[] = {0xa5,0xa7,0xab,0xad,0xaf};
    for (unsigned op = 0; op < sizeof opcodes; ++op)
    for (unsigned rev = 0; rev < 2; ++rev)
    for (unsigned count = 0; count <= 16; count += 16) {
        UINT8 code[] = {0x3e,0xf3,opcodes[op]};
        lock_case(code, sizeof code);
        I286_REMCLOCK = 1000;
        I286_CX = count;
        I286_DI = I286_SI = 0xffff;
        if (rev) I286_FLAG |= D_FLAG;
        STOREINTELWORD(mem + ES_BASE + 0xffff, 0xabcd);
        STOREINTELWORD(mem + DS_BASE + 0xffff, 0x4123);
        i286c_step();
        CHECK_WORD(LOADINTELWORD(mem + ES_BASE + 0xffff) == 0xabcd && I286_AX == 0x57b3);
        if (!count) {
            CHECK_WORD(I286_IP == 3 && !I286_CX && I286_DI == 0xffff && I286_SI == 0xffff);
            continue;
        }
        UINT16 next = rev ? 0xfffd : 1;
        CHECK_WORD(word_frame(13, 58) && I286_CX == count - (op == 1 ? 0 : op == 2 ? 2 : 1));
        CHECK_WORD(I286_DI == (op == 0 || op == 3 ? 0xffff : next));
        CHECK_WORD(I286_SI == (op == 0 || op == 3 ? next : 0xffff));
    }
    /* Last valid equality supplies the flags when the final CMPSW faults. */
    const UINT8 cmps[] = {0xf3,0xa7};
    lock_case(cmps, sizeof cmps);
    I286_REMCLOCK = 1000;
    I286_CX = 16;
    I286_SI = 0;
    I286_DI = 0xffe1;
    memset(mem + ES_BASE + I286_DI, 0, 30);
    i286c_step();
    CHECK_WORD(word_frame(13, 58) && I286_CX == 1 && I286_SI == 30 && I286_DI == 1);
    CHECK_WORD(LOADINTELWORD(mem + SS_BASE + 62) & Z_FLAG);
    /* Plain SCASW/LOOPE also batches matching words. Twelve valid
     * comparisons must set ZF before the thirteenth faults. */
    const UINT8 loop[] = {0xaf,0xe1,0xfd,0xeb,0xfe};
    lock_case(loop, sizeof loop);
    I286_REMCLOCK = 181;
    I286_CX = 30;
    I286_DI = 0xffe7;
    I286_AX = 0x4141;
    memset(mem + ES_BASE + I286_DI, 0x41, 24);
    i286c();
    CHECK_WORD(word_frame(13, 58) && I286_CX == 18 && I286_DI == 1);
    CHECK_WORD(LOADINTELWORD(mem + SS_BASE + 62) == 0x46);
    const UINT8 stos[] = {0xf3,0xab};
    lock_case(stos, sizeof stos);
    I286_REMCLOCK = 1000;
    I286_CX = 2;
    I286_DI = 0xfffd;
    STOREINTELWORD(mem + ES_BASE + 0xffff, 0x521a);
    i286c_step();
    CHECK_WORD(word_frame(13, 58) && I286_CX == 0xffff && I286_DI == 1);
    CHECK_WORD(LOADINTELWORD(mem + ES_BASE + 0xfffd) == 0x57b3);
    CHECK_WORD(LOADINTELWORD(mem + ES_BASE + 0xffff) == 0x521a);
    memcpy(mem, ivt, sizeof ivt);
    for (unsigned i = 0; i < 5; ++i) memcpy(mem + ((i+1)<<16) - 64, ranges[i], 144);
    i286core.s = saved;
    return 1;
}
#undef CHECK_WORD
