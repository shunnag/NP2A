/* Appended only to the test copy of i286c/v30patch.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include <string.h>

#define CHECK_F0(test) do { if (!(test)) { \
    fprintf(stderr, "LOCK check %d: %s\n", __LINE__, #test); return 0; \
} } while (0)

static void lock_case(const UINT8 *code, size_t length)
{
    CPU_TYPE = 0;
    I286_MSW = 0;
    I286_PREFIX = I286_TRAP = I286_OV = 0;
    I286_FLAG = 2;
    I286_IP = 0;
    I286_REMCLOCK = 100;
    I286_CS = 0x1000; CS_BASE = 0x10000;
    I286_DS = 0x2000; DS_FIX = DS_BASE = 0x20000;
    I286_SS = 0x3000; SS_FIX = SS_BASE = 0x30000;
    I286_ES = 0x4000; ES_BASE = 0x40000;
    I286_SP = 64;
    I286_AX = 0x57b3;
    I286_BP = I286_DI = I286_BX = 8;
    I286_CX = 3;
    memcpy(mem + CS_BASE, code, length);
    memset(mem + DS_BASE, 0, 64);
    memset(mem + SS_BASE, 0, 64);
    memset(mem + ES_BASE, 0, 64);
}

__attribute__((visibility("default"))) int check_i286_lock(void)
{
    /* Last check before shutdown of a disposable test machine. */
    I286STAT saved = i286core.s;
    UINT8 saved_range[4][64], ivt[4];
    memcpy(ivt, mem + 24, 4);
    for (unsigned i = 0; i < 4; ++i) memcpy(saved_range[i], mem + ((i+1)<<16), 64);
    static const UINT8 forms[][7] = {
        {0x26,0xf0,0x89,0x46,0x00,0x89,0x07}, /* ES: MOV [BP+0],AX then MOV [BX],AX */
        {0xf0,0x26,0x89,0x46,0x00,0x89,0x07},
    };
    for (unsigned i = 0; i < 2; ++i) {
        lock_case(forms[i], sizeof forms[i]);
        I286_REMCLOCK = 1;
        i286c_step();
        CHECK_F0(I286_IP == 5 && !I286_PREFIX && DS_FIX == DS_BASE && SS_FIX == SS_BASE);
        CHECK_F0(LOADINTELWORD(mem+ES_BASE+8) == 0x57b3);
        CHECK_F0(!LOADINTELWORD(mem+SS_BASE+8) && !LOADINTELWORD(mem+DS_BASE+8));
        i286c_step();
        CHECK_F0(I286_IP == 7 && LOADINTELWORD(mem+DS_BASE+8) == 0x57b3);
    }

    /* A budget exhausted after one element must restart at the first
     * prefix. The second slice consumes both remaining stores. */
    static const UINT8 repeat[][3] = {{0xf2,0xf0,0xaa}, {0xf3,0xf0,0xaa}, {0xf0,0xf3,0xaa}};
    for (unsigned i = 0; i < 3; ++i) {
        lock_case(repeat[i], 3);
        I286_REMCLOCK = 9;
        i286c_step();
        CHECK_F0(!I286_IP && !I286_PREFIX && I286_DI == 9 && I286_CX == 2);
        CHECK_F0(!I286_REMCLOCK && mem[ES_BASE+8] == 0xb3 && !mem[ES_BASE+9]);
        I286_REMCLOCK = 100;
        i286c_step();
        CHECK_F0(I286_IP == 3 && !I286_CX && I286_DI == 11 && !I286_PREFIX);
        CHECK_F0(LOADINTELWORD(mem+ES_BASE+9) == 0xb3b3 && !mem[ES_BASE+11]);
    }

    /* SCAS distinguishes the two repeat tables. */
    for (unsigned i = 0; i < 2; ++i) {
        UINT8 scan[] = {i ? 0xf3 : 0xf2, 0xf0, 0xae};
        lock_case(scan, sizeof scan);
        mem[ES_BASE+8] = mem[ES_BASE+9] = I286_AL;
        i286c_step();
        CHECK_F0(I286_IP == 3 && I286_DI == (i ? 11 : 9) && I286_CX == (i ? 0 : 2));
    }

    static const UINT8 many[] = {0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0x40};
    lock_case(many+1, sizeof many-1);
    i286c_step();
    CHECK_F0(I286_IP == 8 && I286_AX == 0x57b4 && !I286_PREFIX);
    lock_case(many, sizeof many);
    STOREINTELWORD(mem+24, 0x1234);
    STOREINTELWORD(mem+26, 0x5000);
    i286c_step();
    CHECK_F0(I286_IP == 0x1234 && I286_CS == 0x5000 && I286_AX == 0x57b3 && !I286_PREFIX);
    memcpy(mem+24, ivt, 4);

    static const UINT8 f1[] = {0xf1,0x40};
    lock_case(f1, sizeof f1);
    i286c_step();
    CHECK_F0(I286_IP == 1 && I286_AX == 0x57b3 && I286_REMCLOCK == 98);
    v30cinit();
    const I286OP *tables[] = {v30op, v30op_repne, v30op_repe};
    for (unsigned i = 0; i < 3; ++i) {
        lock_case(f1+1, 1);
        CPU_TYPE = CPUTYPE_V30;
        tables[i][0xf0]();
        CHECK_F0(!I286_IP && !I286_PREFIX && I286_AX == 0x57b3 && I286_REMCLOCK == 98);
    }
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), saved_range[i], 64);
    i286core.s = saved;
    return 1;
}
#undef CHECK_F0
