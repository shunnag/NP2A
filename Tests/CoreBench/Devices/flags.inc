/* Appended after lock.inc to the temporary i286c/v30patch.c only.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define CHECK_FLAGS(test) do { if (!(test)) { \
    fprintf(stderr, "FLAGS %04x line %d: %s\n", value, __LINE__, #test); \
    return 0; \
} } while (0)

__attribute__((visibility("default"))) int check_i286_flags(void)
{
    I286STAT saved = i286core.s;
    UINT8 ranges[4][64], ivt1[4];
    for (unsigned i = 0; i < 4; ++i) memcpy(ranges[i], mem + ((i+1)<<16), 64);
    memcpy(ivt1, mem + 4, 4);
    STOREINTELWORD(mem + 4, 0x234);
    STOREINTELWORD(mem + 6, 0x6170);

    unsigned value;
    static const UINT8 ah[] = {0x9e,0x9f,0x9c}; /* SAHF, LAHF, PUSHF */
    for (value = 0; value < 256; ++value) {
        lock_case(ah, sizeof ah);
        /* Step entry takes OF from FLAGS before splitting the latch. */
        I286_FLAG = 0xc02;
        I286_AH = value;
        i286c_step();
        I286_AH = 0;
        i286c_step();
        CHECK_FLAGS(I286_AH == ((value & 0xd5) | 2));
        i286c_step();
        CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 62) == (0xc02 | (value & 0xd5)));
    }

    /* Check every FLAGS word through a guest readback. Setting TF arms
     * the following PUSHF, whose own result precedes the interrupt frame. */
    static const UINT8 reload[][2] = {{0x9d,0x9c}, {0xcf,0x9c}};
    for (unsigned i = 0; i < 2; ++i) {
        for (value = 0; value < 65536; ++value) {
            const UINT16 expected = (value & 0xfd5) | 2;
            lock_case(reload[i], sizeof reload[i]);
            I286_SP = i ? 56 : 60;
            STOREINTELWORD(mem + SS_BASE + 56, 1);
            STOREINTELWORD(mem + SS_BASE + 58, 0x1000);
            STOREINTELWORD(mem + SS_BASE + 60, value);
            i286c_step();
            CHECK_FLAGS(I286_IP == 1 && I286_SP == 62);
            CHECK_FLAGS(!!I286_TRAP == !!(value & 0x100));
            i286c_step();
            CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 60) == expected);
            if (value & 0x100) {
                CHECK_FLAGS(I286_IP == 0x234 && I286_CS == 0x6170 && I286_SP == 54);
                CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 54) == 2);
                CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 58) == expected);
            } else {
                CHECK_FLAGS(I286_IP == 2 && I286_SP == 60);
            }
        }
    }

    /* An arithmetic result may be kept in a lazy representation.
     * Observe it independently via LAHF, PUSHF and an external IRQ. */
    static const UINT8 inc[] = {0x40,0x9f,0x9c};
    lock_case(inc, sizeof inc);
    I286_AX = value = 0x7fff;
    i286c_step();
    i286c_step();
    CHECK_FLAGS(I286_AH == 0x96);
    i286c_step();
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 62) == 0x896);
    i286c_interrupt(1);
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 60) == 0x896);

    v30cinit();
    /* Observe a PUSHF and INT 3 on the same stack before the first
     * handler instruction. Both words must have the native V30 PSW. */
    static const UINT8 frame[] = {0xb4,0x28,0x9e,0x9f,0x9c,0xcc};
    UINT8 ivt3[4];
    memcpy(ivt3, mem + 12, 4);
    memcpy(mem + 12, mem + 4, 4);
    lock_case(frame, sizeof frame);
    CPU_TYPE = CPUTYPE_V30;
    for (unsigned i = 0; i < 5; ++i) v30c_step();
    memcpy(mem + 12, ivt3, 4);
    value = 0x28;
    CHECK_FLAGS(I286_IP == 0x234 && I286_CS == 0x6170 && I286_SP == 56);
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 56) == sizeof frame);
    const unsigned pushed = LOADINTELWORD(mem + SS_BASE + 62);
    const unsigned stacked = LOADINTELWORD(mem + SS_BASE + 60);
    if (I286_AH != 2 || pushed != 0xf002 || stacked != 0xf002) {
        fprintf(stderr, "V30 AH=%02x PUSHF=%04x INT3=%04x\n", (unsigned)I286_AH, pushed, stacked);
        return 0;
    }

    /* Native V30 PSW has the same low byte but reads F in bits 15:12.
     * Start with no high bits so the test also covers IRQ entry after
     * arithmetic, when the stored internal word need not contain them. */
    for (value = 0; value < 256; ++value) {
        lock_case(ah, sizeof ah);
        CPU_TYPE = CPUTYPE_V30;
        I286_FLAG = 0xc02;
        I286_AH = value;
        v30c_step();
        I286_AH = 0;
        v30c_step();
        CHECK_FLAGS(I286_AH == ((value & 0xd5) | 2));
        v30c_step();
        CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 62) == (0xfc02 | (value & 0xd5)));
    }

    /* Keep MD set and TF clear. This tests flag values independently
     * of mode switching and V30 trap delivery. */
    for (unsigned i = 0; i < 2; ++i) {
        for (value = 0xf000; value < 0x10000; ++value) {
            if (value & 0x100) continue;
            lock_case(reload[i], sizeof reload[i]);
            CPU_TYPE = CPUTYPE_V30;
            I286_SP = i ? 56 : 60;
            STOREINTELWORD(mem + SS_BASE + 56, 1);
            STOREINTELWORD(mem + SS_BASE + 58, 0x1000);
            STOREINTELWORD(mem + SS_BASE + 60, value);
            v30c_step();
            CHECK_FLAGS(I286_IP == 1 && I286_SP == 62 && !I286_TRAP);
            v30c_step();
            CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 60) == (0xf002 | (value & 0xfd5)));
        }
    }

    lock_case(inc, sizeof inc);
    CPU_TYPE = CPUTYPE_V30;
    I286_AX = value = 0x7fff;
    v30c_step();
    v30c_step();
    CHECK_FLAGS(I286_AH == 0x96);
    v30c_step();
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 62) == 0xf896);
    i286c_interrupt(1);
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 60) == 0xf896);

    memcpy(mem + 4, ivt1, 4);
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), ranges[i], 64);
    i286core.s = saved;
    return 1;
}
#undef CHECK_FLAGS
