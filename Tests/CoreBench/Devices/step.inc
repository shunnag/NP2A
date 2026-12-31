/* Appended after lock.inc to the test copy of i286c/v30patch.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define CHECK_STEP(test) do { if (!(test)) { \
    fprintf(stderr, "i286 step %u/%s line %d: %s\n", explicit_step, name, __LINE__, #test); \
    return 0; \
} } while (0)

static void dispatch_step(unsigned explicit_step)
{
    I286_BASECLOCK = I286_REMCLOCK = 1;
    if (explicit_step) i286c_step();
    else i286c();
}

__attribute__((visibility("default"))) int check_i286_steps(void)
{
    /* Interrupt entry saves IP, CS and flags on the *current* stack.
     * Use a different SS and SP so a premature trap cannot look correct. */
    static const struct {
        const char *name;
        UINT8 code[8];
        unsigned after_ss, ret_ip, sp;
    } cases[] = {
        {"NOP / INC",        {0x90,0x40},                    0,1,50},
        {"NOP / HLT",        {0x90,0xf4},                    0,1,50},
        {"HLT / HLT",        {0xf4,0xf4},                    0,1,50},
        {"POP SS / MOV SP",  {0x17,0xbc,0x30,0,0x40},        1,4,42},
        {"MOV SS / MOV SP",  {0x8e,0xd0,0xbc,0x30,0,0x40},   2,5,42},
        {"CS:MOV SS",        {0x2e,0x8e,0xd0,0xbc,0x30,0},   3,6,42},
        {"MOV SS / NOP",     {0x8e,0xd0,0x90,0x40},          2,3,50},
        {"MOV DS",           {0x8e,0xd8,0x90,0x40},          0,2,50},
        {"CLI",              {0xfa,0x40},                    0,1,50},
        {"STI",              {0xfb,0x40},                    0,1,50},
        {"POPF clears TF",   {0x9d,0x40},                    0,1,52},
        {"IRET clears TF",   {0xcf,0x40},                    0,1,56},
        {"MOV SS / #UD",     {0x8e,0xd0,0x0f,0xff},          2,2,50},
        {"MOV SS,[8] / INC", {0x8e,0x16,8,0,0x40,0x90},      4,5,50},
        {"MOV SS / ES:MOV",  {0x8e,0xd0,0x26,0x89,0x07},     2,5,50},
        {"POP SS / HLT",     {0x17,0xf4,0x40},               1,2,52},
        {"INT 6",            {0xcd,6,0x40},                  0,2,50},
    };
    I286STAT saved = i286core.s;
    UINT8 ranges[4][64], ivt1[4], ivt6[4];
    for (unsigned i = 0; i < 4; ++i) memcpy(ranges[i], mem + ((i+1)<<16), 64);
    memcpy(ivt1, mem + 4, 4);
    memcpy(ivt6, mem + 24, 4);
    STOREINTELWORD(mem + 4, 0x234);
    STOREINTELWORD(mem + 6, 0x6170);
    STOREINTELWORD(mem + 24, 0x456);
    STOREINTELWORD(mem + 26, 0x6270);

    for (unsigned explicit_step = 0; explicit_step < 2; ++explicit_step) {
        for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
            const char *name = cases[i].name;
            const UINT8 *code = cases[i].code;
            const int fault = code[0] == 0xcd || code[2] == 0x0f;
            const int clear = code[0] == 0x9d || code[0] == 0xcf;
            lock_case(code, sizeof cases[i].code);
            I286_FLAG = code[0] == 0xfa ? 0x302 : 0x102;
            I286_TRAP = 1;
            I286_AX = 0x4000;
            STOREINTELWORD(mem + DS_BASE + 8, 0x4000);
            I286_SP = 56;
            STOREINTELWORD(mem + SS_BASE + 56, code[0] == 0xcf ? 1 : clear ? 2 : 0x4000);
            STOREINTELWORD(mem + SS_BASE + 58, 0x1000);
            STOREINTELWORD(mem + SS_BASE + 60, 2);
            dispatch_step(explicit_step);
            if (explicit_step && cases[i].after_ss) {
                CHECK_STEP(I286_CS == 0x1000 && I286_IP == cases[i].after_ss);
                CHECK_STEP(I286_TRAP && I286_SS == 0x4000 && !I286_PREFIX);
                dispatch_step(explicit_step);
            }
            CHECK_STEP(I286_IP == (fault ? 0x456 : 0x234));
            CHECK_STEP(I286_CS == (fault ? 0x6270 : 0x6170));
            CHECK_STEP(!I286_TRAP && !(I286_FLAG & 0x300) && !I286_PREFIX);
            CHECK_STEP(DS_FIX == DS_BASE && SS_FIX == SS_BASE);
            CHECK_STEP(SS_BASE == (cases[i].after_ss ? 0x40000 : 0x30000));
            CHECK_STEP(I286_SP == cases[i].sp);
            const UINT8 *frame = mem + SS_BASE + I286_SP;
            CHECK_STEP(LOADINTELWORD(frame) == cases[i].ret_ip);
            CHECK_STEP(LOADINTELWORD(frame + 2) == 0x1000);
            CHECK_STEP((LOADINTELWORD(frame + 4) & 0x300) ==
                       (clear ? 0 : code[0] == 0xfb ? 0x300 : 0x100));
            CHECK_STEP(I286_AX == (code[1] == 0x16 ? 0x4001 : 0x4000));
            if (code[2] == 0x26) CHECK_STEP(LOADINTELWORD(mem + ES_BASE + 8) == 0x4000);
        }
        const char *name = "unarmed HLT / IRQ";
        static const UINT8 halt[] = {0xf4,0xf4};
        lock_case(halt, sizeof halt);
        dispatch_step(explicit_step);
        CHECK_STEP(I286_IP == 0 && I286_SP == 64 && I286_REMCLOCK < 0);
        i286c_interrupt(1);
        CHECK_STEP(I286_IP == 0x234 && I286_SP == 58);
        CHECK_STEP(LOADINTELWORD(mem + SS_BASE + 58) == 1);

        name = "POPF sets TF with IF clear";
        static const UINT8 arm[] = {0x9d,0x90,0xf4};
        lock_case(arm, sizeof arm);
        I286_SP = 56;
        STOREINTELWORD(mem + SS_BASE + 56, 0x102);
        dispatch_step(explicit_step);
        CHECK_STEP(I286_TRAP && I286_IP == 1 && I286_SP == 58);
        dispatch_step(explicit_step);
        CHECK_STEP(!I286_TRAP && I286_IP == 0x234 && I286_SP == 52);
        CHECK_STEP(LOADINTELWORD(mem + SS_BASE + 52) == 2);
    }
    memcpy(mem + 4, ivt1, 4);
    memcpy(mem + 24, ivt6, 4);
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), ranges[i], 64);
    i286core.s = saved;
    return 1;
}
#undef CHECK_STEP
