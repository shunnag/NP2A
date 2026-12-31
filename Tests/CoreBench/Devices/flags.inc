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

    /* Guard the existing V30 interpreter separately. Do not apply the
     * 80286 real-mode high nibble rule to NEC PUSHF. */
    lock_case(ah, sizeof ah);
    v30cinit();
    CPU_TYPE = CPUTYPE_V30;
    I286_AH = value = 0x28;
    v30c_step();
    I286_AH = 0;
    v30c_step();
    CHECK_FLAGS(I286_AH == 0x2a);
    v30c_step();
    CHECK_FLAGS(LOADINTELWORD(mem + SS_BASE + 62) == 0xf02a);

    memcpy(mem + 4, ivt1, 4);
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), ranges[i], 64);
    i286core.s = saved;
    return 1;
}
#undef CHECK_FLAGS
