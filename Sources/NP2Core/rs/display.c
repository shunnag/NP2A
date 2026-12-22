// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Mac port adapter for NPDISP's Windows 2000 protocol.
#include "machine.h"
#include "rs_display.h"
#include "bits.h"
#include <pccore.h>
#include <statsave.h>
#include <stdlib.h>

uint8_t rs_nd2_requested;
ND2 rs_nd2;

_Static_assert((int)CPU_PAGE_SIZE == ND2_PAGE, "review NPDISP page size");

static uint8_t *ram(uint32_t address)
{
    if (address < ND2_PAGE || nd2_contains(address)) return NULL;
    // A bitmap can span both extended memory and the first 64 KiB
    // above 1 MiB. That range is in mem, not CPU_EXTMEMBASE. Reuse
    // the live HMA guard for A20 and display overlays. Never pass
    // VRAM or a device address to the side-effecting operand helper.
    if (address >= 0x100000 && address < USE_HIMEM)
        return memp_live_operand(address, ND2_PAGE, false, false);
    return memp_get_direct_host_page(address);
}

static bool entry(uint32_t table, unsigned index, bool write, uint32_t *value)
{
    const uint8_t *page = ram(table & ~4095u);
    if (!page) return false;
    memcpy(value, page + 4 * index, 4);
    return (*value & 1) && (!write || (*value & 2));
}

// Resolve the calling processor's current CR3 without touching the TLB,
// changing A/D bits, delivering a nested fault, or entering another device.
// The guest can move the command or change CR3 between any two requests.
static uint8_t *guest_page(void *context, uint32_t linear, bool write)
{
    (void)context;
    if (!CPU_STAT_PAGING || CPU_STAT_USER_MODE || CPU_STAT_VM86 || CPU_STAT_CPL ||
        (CPU_CR4 & CPU_CR4_PAE) || CPU_ADRSMASK != UINT32_MAX) return NULL;
    uint32_t dir, table;
    if (!entry(CPU_CR3, linear >> 22, write, &dir)) return NULL;
    if ((dir & 0x80) && (CPU_CR4 & CPU_CR4_PSE)) {
        if (dir & 0x003fe000u) return NULL;
        return ram((dir & 0xffc00000u) | (linear & 0x003ff000u));
    }
    if (!entry(dir, (linear >> 12) & 1023u, write, &table)) return NULL;
    return ram(table & ~4095u);
}

void rs_nd2_reset(void)
{
    nd2_destroy(&rs_nd2);
    if (!rs_nd2_requested || np2cfg.usegd5430) return;
    if (nd2_create(&rs_nd2, guest_page, NULL)) {
        const char *value = getenv("NP2A_RS_NPDISP_BLIT");
        rs_nd2.accelerate = !value || strcmp(value, "0") != 0;
    }
}

// Store only the used prefix of VRAM. The rest was zero at power-on.
// Neither the guest page callback nor the scratch surface is persistent.
typedef struct {
    ND2State state;
    uint32_t size;
} Header;

static uint32_t update_crc(uint32_t value, const void *data, unsigned size)
{
    const uint8_t *p = data;
    for (; size >= 4; size -= 4, p += 4) {
        uint32_t word;
        memcpy(&word, p, 4);
        value = rs_crc32c(value, word, 4);
    }
    while (size--) value = rs_crc32c(value, *p++, 1);
    return value;
}

bool rs_nd2_save(STFLAGH file)
{
    Header header = {rs_nd2.state, rs_nd2.written};
    if (!rs_nd2.pixels || !nd2_valid(&header.state) || header.size > ND2_SIZE) return false;
    uint32_t crc = update_crc(UINT32_MAX, &header, sizeof(header));
    crc = ~update_crc(crc, rs_nd2.pixels, header.size);
    return !statflag_write(file, &header, sizeof(header)) &&
           (!header.size || !statflag_write(file, rs_nd2.pixels, header.size)) &&
           !statflag_write(file, &crc, sizeof(crc));
}

bool rs_nd2_load(STFLAGH file, unsigned size, bool restore)
{
    Header header;
    uint32_t crc;
    if (!rs_nd2.pixels || statflag_read(file, &header, sizeof(header)) ||
        header.size > ND2_SIZE || size != sizeof(header) + header.size + sizeof(crc) ||
        !nd2_valid(&header.state)) return false;
    uint32_t sum = update_crc(UINT32_MAX, &header, sizeof(header));
    uint8_t buf[16384];
    for (unsigned i = 0; i < header.size; ) {
        unsigned n = header.size - i;
        if (n > sizeof(buf)) n = sizeof(buf);
        uint8_t *out = restore ? (uint8_t *)rs_nd2.pixels + i : buf;
        if (statflag_read(file, out, n)) return false;
        sum = update_crc(sum, out, n);
        i += n;
    }
    if (statflag_read(file, &crc, sizeof(crc)) || crc != ~sum) return false;
    if (restore) {
        // Preserve the active board when a preference change still awaits
        // reset. Only the old high-water tail can contain stale pixels.
        if (header.size < rs_nd2.written)
            memset((uint8_t *)rs_nd2.pixels + header.size, 0, rs_nd2.written - header.size);
        rs_nd2.state = header.state;
        rs_nd2.written = header.size;
        rs_nd2.dirty = rs_nd2.resized = true;
    }
    return true;
}
