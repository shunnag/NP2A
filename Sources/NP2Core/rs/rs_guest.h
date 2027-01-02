// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_GUEST_H
#define NP2A_RS_GUEST_H

#include "machine.h"
#include "nd2.h"

_Static_assert((int)CPU_PAGE_SIZE == ND2_PAGE, "review NPDISP page size");

static inline uint8_t *rs_guest_ram(uint32_t address)
{
    if (address < ND2_PAGE || nd2_contains(address)) return NULL;
    // A transfer can span both extended memory and the first 64 KiB
    // above 1 MiB. That range is in mem, not CPU_EXTMEMBASE. Reuse
    // the live HMA guard for A20 and display overlays. Never pass
    // VRAM or a device address to the side-effecting operand helper.
    if (address >= 0x100000 && address < USE_HIMEM)
        return memp_live_operand(address, ND2_PAGE, false, false);
    return memp_get_direct_host_page(address);
}

static inline bool rs_guest_entry(uint32_t table, unsigned index, bool write, uint32_t *value)
{
    const uint8_t *page = rs_guest_ram(table & ~4095u);
    if (!page) return false;
    memcpy(value, page + 4 * index, 4);
    return (*value & 1) && (!write || (*value & 2));
}

static inline bool rs_guest_walk_enabled(void)
{
    return CPU_STAT_PAGING && !CPU_STAT_USER_MODE && !CPU_STAT_VM86 && !CPU_STAT_CPL &&
           !(CPU_CR4 & CPU_CR4_PAE) && CPU_ADRSMASK == UINT32_MAX;
}

// Resolve the calling processor's current CR3 without touching the TLB,
// changing A/D bits, delivering a nested fault, or entering another device.
// The guest can move the command or change CR3 between any two requests.
static inline uint8_t *guest_page(void *context, uint32_t linear, bool write)
{
    (void)context;
    if (!rs_guest_walk_enabled()) return NULL;
    uint32_t dir, table;
    if (!rs_guest_entry(CPU_CR3, linear >> 22, write, &dir)) return NULL;
    if ((dir & 0x80) && (CPU_CR4 & CPU_CR4_PSE)) {
        if (dir & 0x003fe000u) return NULL;
        return rs_guest_ram((dir & 0xffc00000u) | (linear & 0x003ff000u));
    }
    if (!rs_guest_entry(dir, (linear >> 12) & 1023u, write, &table)) return NULL;
    return rs_guest_ram(table & ~4095u);
}

// Read a run of ordinary pages for a single synchronous command.
// The issuing CPU and its page tables cannot change during the read.
// Share only the directory and table lookup within each 4 MiB region.
// Each physical page still has to pass the live RAM and display checks.
static inline bool guest_read_pages(void *context, uint32_t start, unsigned count, uint8_t **pages)
{
    (void)context;
    if (!rs_guest_walk_enabled() || !count || (start & (ND2_PAGE - 1)) ||
        count - 1 > (UINT32_MAX - start) / ND2_PAGE) return false;
    for (;;) {
        uint32_t dir;
        if (!rs_guest_entry(CPU_CR3, start >> 22, false, &dir)) return false;
        unsigned index = (start >> 12) & 1023u;
        unsigned n = 1024u - index;
        if (n > count) n = count;
        if ((dir & 0x80) && (CPU_CR4 & CPU_CR4_PSE)) {
            if (dir & 0x003fe000u) return false;
            uint32_t address = (dir & 0xffc00000u) | (start & 0x003ff000u);
            for (unsigned i = 0; i < n; ++i) {
                pages[i] = rs_guest_ram(address + i * ND2_PAGE);
                if (!pages[i]) return false;
            }
        } else {
            const uint8_t *table = rs_guest_ram(dir & ~4095u);
            if (!table) return false;
            for (unsigned i = 0; i < n; ++i) {
                uint32_t entry;
                memcpy(&entry, table + (index + i) * 4, 4);
                if (!(entry & 1)) return false;
                pages[i] = rs_guest_ram(entry & ~4095u);
                if (!pages[i]) return false;
            }
        }
        count -= n;
        if (!count) return true;
        start += n * ND2_PAGE;
        pages += n;
    }
}

#endif
