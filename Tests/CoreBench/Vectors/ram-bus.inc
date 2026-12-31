/*
 * Appended only to a temporary, private copy of the IA-32 bus.
 * The 386EX rig has RAM at addresses normally occupied by the PC-98
 * display, expansion windows and ROM. Keep the CPU's normal fast/slow
 * address translation, segment bases and 32 KiB dispatch boundaries.
 * No change to the application's memory map or vendor files.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
int vectors_ram_bus(void)
{
    enum { limit = 0x110000 };
    _Static_assert(sizeof(mem) >= limit && USE_HIMEM == limit, "check the RAM backing");
    _Static_assert(sizeof(memfn0.rd8) / sizeof(memfn0.rd8[0]) == limit >> 15,
                   "check the 32 KiB bank layout");
    CPU_ITFBANK = 0;
    CPU_ADRSMASK = 0xffffffffu;
    for (unsigned i = 0xa0000 >> 15; i < limit >> 15; ++i) {
        memfn0.rd8[i] = memmain_rd8;
        memfn0.rd16[i] = memmain_rd16;
        memfn0.rd32[i] = memmain_rd32;
        memfn0.wr8[i] = memmain_wr8;
        memfn0.wr16[i] = memmain_wr16;
        memfn0.wr32[i] = memmain_wr32;
    }
    // Verify the live mapping, including the A20 line and the final
    // byte of the HMA, before consuming the first recording.
    for (unsigned a = 0xa0000; a < limit; a += 0x8000) {
        memp_write32_fast(a, a ^ 0x12569821);
        memp_write8_fast(a + 0x7fff, (a >> 15) + 1);
    }
    for (unsigned a = 0xa0000; a < limit; a += 0x8000) {
        if (memp_read32_codefetch_fast(a) != (a ^ 0x12569821) ||
            memp_read16_fast(a) != ((a ^ 0x12569821) & 0xffff) ||
            memp_read8_fast(a + 0x7fff) != (a >> 15) + 1 ||
            mem[a + 0x7fff] != (a >> 15) + 1) return 1;
    }
    return 0;
}
