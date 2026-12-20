// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Explicit Intel MP 1.4 base table. No default AT configuration: PC-98
// cascades its 8259s on IRQ7 and our I/O APIC does not swap IRQ0/IRQ2.
#include "apic.h"
#include "model.h"
#include <string.h>

static void word(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}

static void dword(uint8_t *p, uint32_t n)
{
    word(p, n);
    word(p + 2, n >> 16);
}

static uint8_t checksum(const uint8_t *p, size_t n)
{
    uint8_t result = 0;
    while (n--) result -= *p++;
    return result;
}

size_t rs_mp_table(uint8_t *dest, uint32_t base, unsigned count, uint32_t features)
{
    _Static_assert(16 + 44 + 20 * RS_CPUS + 8 * (2 + RS_PINS - 1 + 2) <= RS_MP_BYTES,
                   "MP tables must fit in the reserved space");
    if (!dest || count < 2 || !rs_valid_count(count) || (base & 15) ||
        base > 0x100000 - RS_MP_BYTES) return 0;
    memset(dest, 0, RS_MP_BYTES);
    memcpy(dest, "_MP_", 4);
    dword(dest + 4, base + 16);
    dest[8] = 1;
    dest[9] = 4;
    dest[10] = checksum(dest, 16);
    uint8_t *t = dest + 16;
    memcpy(t, "PCMP", 4);
    t[6] = 4;
    memcpy(t + 8, "NP2A-RS ", 8);
    memcpy(t + 16, "PC-9821 RS  ", 12);
    word(t + 34, count + 2 + RS_PINS - 1 + 2);
    dword(t + 36, RS_LAPIC_BASE);
    uint8_t *p = t + 44;
    for (unsigned id = 0; id < count; ++id, p += 20) {
        p[1] = id;
        p[2] = 0x14;
        p[3] = id ? 1 : 3;
        dword(p + 4, RS_MODEL_SIGNATURE);
        dword(p + 8, features);
    }
    // Linux/98 MP_BUS_NEC98 selects the PC-98 IRQ wiring, including IRQ7.
    p[0] = 1;
    memcpy(p + 2, "NEC98 ", 6);
    p += 8;
    p[0] = 2;
    p[1] = RS_IO_ID;
    p[2] = 0x11;
    p[3] = 1;
    dword(p + 4, RS_IOAPIC_BASE);
    p += 8;
    for (unsigned irq = 0; irq < RS_PINS; ++irq) {
        if (irq == 7) continue;
        p[0] = 3;
        p[2] = 5; // active high, edge-triggered
        p[5] = irq;
        p[6] = RS_IO_ID;
        p[7] = irq;
        p += 8;
    }
    p[0] = 4;
    p[1] = 3; // ExtINT to BSP LINT0
    p += 8;
    p[0] = 4;
    p[1] = 1; // NMI to all LINT1
    p[6] = 0xff;
    p[7] = 1;
    p += 8;
    size_t length = (size_t)(p - t);
    word(t + 4, (uint32_t)length);
    t[7] = checksum(t, length);
    return length + 16;
}
