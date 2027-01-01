/*
 * Appended only to the vector runner's 16-bit core. The fixtures use
 * RAM in the PC-98 graphics and ROM windows. Retain the CPU's address
 * generation and bus calls, including the V30's 20-bit address wrap.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 */
int vectors_i286_ram(int v30)
{
    const unsigned limit = v30 ? 0x100000 : 0x110000;
    _Static_assert(USE_HIMEM == 0x110000 && sizeof(mem) >= USE_HIMEM, "check the 286 RAM backing");
    _Static_assert(sizeof(memfn0.rd8) / sizeof(memfn0.rd8[0]) == USE_HIMEM >> 15,
                   "check the 286 bank size");
    CPU_ITFBANK = 0;
    CPU_ADRSMASK = v30 ? 0x000fffff : 0x00ffffff;
    for (unsigned i = 0xa0000 >> 15; i < limit >> 15; ++i) {
        memfn0.rd8[i] = memmain_rd8;
        memfn0.rd16[i] = memmain_rd16;
        memfn0.wr8[i] = memmain_wr8;
        memfn0.wr16[i] = memmain_wr16;
    }

    // Check both ends of each bank. Write everything before reading
    // it back. Only the V30 fixture wraps at 1 MiB.
    memp_write16(0, 0x21);
    for (unsigned a = 0xa0000; a < limit; a += 0x8000) {
        memp_write16(a, 0x9800 | (a >> 15));
        memp_write8(a + 0x7fff, a >> 15);
    }
    if (memp_read16(0) != 0x21 || (v30 && memp_read16(0x100000) != 0x21)) return 1;
    for (unsigned a = 0xa0000; a < limit; a += 0x8000) {
        if (memp_read16(a) != (0x9800 | (a >> 15)) || memp_read8(a + 0x7fff) != (a >> 15) ||
            LOADINTELWORD(mem + a) != (0x9800 | (a >> 15)) || mem[a + 0x7fff] != (a >> 15))
            return 1;
    }
    return 0;
}
