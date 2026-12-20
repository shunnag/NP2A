// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "machine.h"
#include <io/iocore.h>
#include "block.h"

// Match _NOP, ia32_bioscall and bios32func at execution time. A cached
// linear address can be reached through different selectors or after
// PCI BIOS reconfiguration. Protected mode compares the *next* EIP;
// sound and main ROM services compare selector:previous IP instead.
bool rs_padding_safe(uint32_t pc, unsigned size)
{
    if (CPU_STAT_PM && !CPU_STAT_VM86) {
#ifdef SUPPORT_PCI
        return rs_pci_padding(pc, size, pcidev.bios32entrypoint);
#else
        return true;
#endif
    }
    uint32_t linear = pc + ((uint32_t)CPU_CS << 4);
    return rs_rom_padding(linear, size);
}

// These are read-only views of the caches invalidated by NP2A's paging
// and memory bus patches. The RS code cache never holds a host page.
extern struct codefetch_cache_entry {
    uint32_t lpage;
    int ucrw;
    uint8_t *host_page;
} codefetch_cache;
extern const unsigned int *const memp_hma_map;

static inline const uint8_t *window(uint32_t a)
{
    if (CPU_STAT_PM && CPU_STAT_PAGING) {
        if (!codefetch_cache.host_page ||
            (a & ~CPU_PAGE_MASK) != codefetch_cache.lpage ||
            codefetch_cache.ucrw != (CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE))
            return cpu_rs_page(a, CPU_PAGE_READ_CODE);
        return codefetch_cache.host_page + (a & CPU_PAGE_MASK);
    }
    if (a < CPU_MEMREADMAX) return mem + a;
    // A 32-bit loader or DOS extender can run directly from unpaged
    // extended memory. Reject all A20 aliases, holes and MMIO windows.
    if (a >= USE_HIMEM && CPU_STAT_PM) return cpu_rep_page(a, false);
    if (a < 0xf8000 || a >= USE_HIMEM || (a & CPU_ADRSMASK) != a) return NULL;
    if (a < 0x100000) return mem + a + (CPU_ITFBANK ? VRAM_STEP : 0);
    return *memp_hma_map ? mem + a : NULL;
}

const uint8_t *rs_fetch_window(uint32_t pc, unsigned *size)
{
    uint32_t a = CS_BASE + pc;
    unsigned n = CPU_PAGE_SIZE - (a & CPU_PAGE_MASK);
    // In unpaged low RAM and the HMA both sides of a page boundary
    // share the same live backing. The last byte of a relative branch
    // may be the first byte of the next 4 KiB page. Do not extend across
    // a bank, physical wrap, paging translation or the end of the HMA.
    if (!CPU_STAT_PM) {
        if (a < CPU_MEMWRITEMAX) n = CPU_MEMWRITEMAX - a;
        else if (a >= 0x100000 && a < USE_HIMEM &&
                 (CPU_ADRSMASK & 0x1fffff) == 0x1fffff) n = USE_HIMEM - a;
    }
    uint32_t limit = CPU_STAT_PM || rs_modern() ? CPU_STAT_CS_LIMIT : UINT32_MAX;
    if (!CPU_STATSAVE.cpu_inst_default.op_32 && limit > 0xffff) limit = 0xffff;
    if (pc > limit) return NULL;
    if (limit - pc < n - 1) n = limit - pc + 1;
    *size = n;
    return window(a);
}

// Callers on a device, a split fetch or a cold translation must execute
// one real bus transaction in the precise form requested by the helper.
// Check the complete width without unsigned underflow on tiny segments.
static inline uint32_t fetch(uint32_t pc, unsigned w)
{
    // A prefixed instruction may have wrapped a 16-bit IP between
    // requests. That is still one fetch, unlike the next instruction
    // beginning at zero after a previous one ended at FFFF.
    if (((CPU_STAT_PM || rs_modern()) &&
         (pc > CPU_STAT_CS_LIMIT || CPU_STAT_CS_LIMIT - pc < w - 1)) ||
        (pc < CPU_PREV_EIP && CPU_STAT_CS_LIMIT <= 0xffff && rs_modern())) {
        EXCEPTION(GP_EXCEPTION, 0);
        return 0;
    }
    uint32_t a = CS_BASE + pc;
    if ((a & CPU_PAGE_MASK) <= CPU_PAGE_SIZE - w) {
        const uint8_t *p = window(a);
        if (p) return rs_read(p, w);
    }
    if (CPU_STAT_PM && CPU_STAT_PAGING) {
        int access = CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE;
        if (w == 4) return cpu_lmemoryread_d_codefetch(a, access);
        if (w == 2) return cpu_lmemoryread_w_codefetch(a, access);
        return cpu_lmemoryread_codefetch(a, access);
    }
    if (w == 4) return cpu_memoryread_d_codefetch(a);
    if (w == 2) return cpu_memoryread_w_codefetch(a);
    return cpu_memoryread_codefetch(a);
}
PF_UINT8 MEMCALL cpu_codefetch(UINT32 offset) { return fetch(offset, 1); }
PF_UINT16 MEMCALL cpu_codefetch_w(UINT32 offset) { return fetch(offset, 2); }
PF_UINT32 MEMCALL cpu_codefetch_d(UINT32 offset) { return fetch(offset, 4); }
