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

// Resolve the calling processor's current CR3 without touching the TLB,
// changing A/D bits, delivering a nested fault, or entering another device.
// The guest can move the command or change CR3 between any two requests.
static inline uint8_t *guest_page(void *context, uint32_t linear, bool write)
{
    (void)context;
    if (!CPU_STAT_PAGING || CPU_STAT_USER_MODE || CPU_STAT_VM86 || CPU_STAT_CPL ||
        (CPU_CR4 & CPU_CR4_PAE) || CPU_ADRSMASK != UINT32_MAX) return NULL;
    uint32_t dir, table;
    if (!rs_guest_entry(CPU_CR3, linear >> 22, write, &dir)) return NULL;
    if ((dir & 0x80) && (CPU_CR4 & CPU_CR4_PSE)) {
        if (dir & 0x003fe000u) return NULL;
        return rs_guest_ram((dir & 0xffc00000u) | (linear & 0x003ff000u));
    }
    if (!rs_guest_entry(dir, (linear >> 12) & 1023u, write, &table)) return NULL;
    return rs_guest_ram(table & ~4095u);
}

#endif
