// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Table-based SMBIOS 2.3 entry for the virtual MP board. All strings
// describe the emulated hardware. No host identity or persistent UUID.
#include "apic.h"
#include "model.h"
#include <string.h>

typedef struct {
    uint8_t data[RS_DMI_BYTES];
    unsigned used, count, largest;
} Inventory;

static void put16(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}

static void put32(uint8_t *p, uint32_t n)
{
    put16(p, n);
    put16(p + 2, n >> 16);
}

static uint8_t fix(const uint8_t *bytes, size_t n)
{
    uint8_t sum = 0;
    while (n--) sum -= *bytes++;
    return sum;
}

// Keep two bytes of ROM padding for the PC-98 even/odd BIOS checksums.
// Literal string sets include one explicit and one implicit terminator.
static uint8_t *record(Inventory *m, unsigned type, unsigned size, unsigned handle,
                       const char *strings, unsigned bytes)
{
    unsigned total = size + bytes;
    if (total > sizeof(m->data) - 2 - m->used) return NULL;
    uint8_t *p = m->data + m->used;
    p[0] = (uint8_t)type;
    p[1] = (uint8_t)size;
    put16(p + 2, handle);
    memcpy(p + size, strings, bytes);
    m->used += total;
    if (m->largest < total) m->largest = total;
    ++m->count;
    return p;
}

#define ENTRY(t,n,h,s) record(&m, t, n, h, s, sizeof(s))
size_t rs_smbios(uint8_t *rom, uint32_t address, unsigned count, uint32_t features,
                 unsigned ext_mib, unsigned clock_hz)
{
    if (!rom || !rs_valid_count(count) || (address & 15) || address < 0xf0000 ||
        address > 0x100000 - RS_DMI_BYTES || ext_mib > 4095) return 0;
    for (unsigned i = 0; i < RS_DMI_BYTES; ++i) if (rom[i]) return 0;

    Inventory m = {.used = 32};
    uint8_t *p = ENTRY(0, 20, 0, "NP2A-RS\0" "0.86\0" "12/23/2026\0");
    if (!p) return 0;
    p[4] = 1;
    p[5] = 2;
    put16(p + 6, 0xe800);
    p[8] = 3;
    p[9] = 1; // 96 KiB ROM rounded up in units of 64 KiB
    p[10] = 8; // BIOS characteristics not supplied
    p = ENTRY(1, 25, 1, "NP2A-RS\0PC-9821\0RS\0");
    if (!p) return 0;
    p[4] = 1;
    p[5] = 2;
    p[6] = 3;
    p[24] = 6;
    p = ENTRY(2, 15, 2, "NP2A-RS\0PC-9821\0RS\0");
    if (!p) return 0;
    p[4] = 1;
    p[5] = 2;
    p[6] = 3;
    p[9] = 1;
    put16(p + 11, 3);
    p[13] = 10;
    p = ENTRY(3, 21, 3, "NP2A-RS\0RS\0");
    if (!p) return 0;
    p[4] = 1;
    p[5] = 3;
    p[6] = 2;
    p[9] = p[10] = p[11] = 3;
    p[12] = 2;

    for (unsigned i = 0; i < count; ++i) {
        char identity[] = "CPU 0\0NP2A-RS\0" RS_BRAND "\0";
        identity[4] += (char)i;
        p = ENTRY(4, 35, 4 + i, identity);
        if (!p) return 0;
        p[4] = 1;
        p[5] = 3;
        p[6] = 1; // Other. This CPU has no matching retail SKU.
        p[7] = 2;
        put32(p + 8, RS_MODEL_SIGNATURE);
        put32(p + 12, features);
        p[16] = 3;
        put16(p + 22, clock_hz / 1000000);
        p[24] = 0x41;
        p[25] = 1;
        memset(p + 26, 0xff, 6);
    }

    // The internal BIOS reports at most 14 MiB above the conventional
    // first MiB, followed by a hole at 15 MiB and RAM above 16 MiB.
    unsigned low = ext_mib >= 15 ? 15 : 1 + ext_mib;
    unsigned high = ext_mib > 15 ? ext_mib - 15 : 0;
    p = ENTRY(16, 15, 16, "\0");
    if (!p) return 0;
    p[4] = p[5] = p[6] = 3;
    put32(p + 7, (low + high) * 1024);
    put16(p + 11, 0xfffe);
    put16(p + 13, 1);
    p = ENTRY(17, 27, 17, "Main memory\0Bank 0\0NP2A-RS\0");
    if (!p) return 0;
    put16(p + 4, 16);
    put16(p + 6, 0xfffe);
    put16(p + 8, 32);
    put16(p + 10, 32);
    put16(p + 12, low + high);
    p[14] = 5;
    p[16] = 1;
    p[17] = 2;
    p[18] = 1;
    p[23] = 3;
    for (unsigned i = 0; i < (high ? 2u : 1u); ++i) {
        unsigned first = i ? 16 * 1024 : 0;
        unsigned last = first + (i ? high : low) * 1024 - 1;
        p = ENTRY(19, 15, 19 + i, "\0");
        if (!p) return 0;
        put32(p + 4, first);
        put32(p + 8, last);
        put16(p + 12, 16);
        p[14] = 1;
        p = ENTRY(20, 19, 21 + i, "\0");
        if (!p) return 0;
        put32(p + 4, first);
        put32(p + 8, last);
        put16(p + 12, 17);
        put16(p + 14, 19 + i);
        p[16] = 1;
    }
    if (!ENTRY(32, 11, 32, "\0") || !ENTRY(127, 4, 127, "\0")) return 0;

    uint8_t *h = m.data;
    memcpy(h, "_SM_", 4);
    h[5] = 31;
    h[6] = 2;
    h[7] = 3;
    put16(h + 8, m.largest);
    memcpy(h + 16, "_DMI_", 5);
    put16(h + 22, m.used - 32);
    put32(h + 24, address + 32);
    put16(h + 28, m.count);
    h[30] = 0x23;
    h[21] = fix(h + 16, 15);
    h[4] = fix(h, 31);
    for (unsigned i = 0; i < m.used; ++i) h[RS_DMI_BYTES - 2 + (i & 1)] -= h[i];
    memcpy(rom, h, sizeof m.data);
    return m.used;
}
#undef ENTRY
