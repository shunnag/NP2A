/* Compiled into the temporary IA-32 memory dispatcher only.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
__attribute__((visibility("default"))) int check_hma(void)
{
    const UINT32 mask = CPU_ADRSMASK;
    const UINT32 bar = np2clvga.pciLFB_Addr;
    const int enabled = np2clvga.enabled;
    int ok = 1;
    np2clvga.pciLFB_Addr = 0xfffffff0u;
    CPU_ADRSMASK = 0xffffffffu;
    for (UINT32 a = 0x100000; a < USE_HIMEM; a += CPU_PAGE_SIZE) {
        np2clvga.enabled = 0;
        ok &= hma_plain(a);
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
        ok &= memp_live_operand(a, CPU_PAGE_SIZE, FALSE, FALSE) == mem + a;
#endif
        np2clvga.enabled = 1;
        ok &= !hma_plain(a);
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
        ok &= memp_live_operand(a, CPU_PAGE_SIZE, FALSE, FALSE) == NULL;
#endif
    }
    np2clvga.enabled = 0;
    ok &= !hma_plain(0xfffff) && !hma_plain(USE_HIMEM);
    CPU_ADRSMASK = 0xfffff;
    ok &= !hma_plain(0x100000);
    np2clvga.enabled = enabled;
    np2clvga.pciLFB_Addr = bar;
    CPU_ADRSMASK = mask;
    return ok;
}
