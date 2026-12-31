// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "apic.h"
#include "model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static RSFabric f;
static void write_local(unsigned id, unsigned off, uint32_t v) { rs_lapic_write(&f, id, off, v); }
static uint32_t read_local(unsigned id, unsigned off) { return rs_lapic_read(&f, id, off); }
static void io(unsigned reg, uint32_t value)
{
    rs_ioapic_write(&f, 0, reg);
    rs_ioapic_write(&f, 0x10, value);
}

static unsigned sum(const uint8_t *p, size_t n)
{
    unsigned r = 0;
    while (n--) r += *p++;
    return r & 255;
}

static uint32_t read32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void table(unsigned n)
{
    uint8_t blob[RS_MP_BYTES];
    size_t len = rs_mp_table(blob, 0xfbe00, n, 0x0099d3fa);
    assert(len > 60 && !memcmp(blob, "_MP_", 4));
    assert(read32(blob + 4) == 0xfbe10 && blob[8] == 1 && blob[9] == 4);
    assert(!sum(blob, 16) && !sum(blob + 16, len - 16));
    const uint8_t *t = blob + 16;
    assert(!memcmp(t, "PCMP", 4) && (read32(t + 4) & 65535) == len - 16);
    assert(read32(t + 36) == RS_LAPIC_BASE);
    const uint8_t *p = t + 44;
    unsigned cpus = 0, irqs = 0, locals = 0;
    for (unsigned entry = 0; entry < (read32(t + 34) & 65535); ++entry) {
        assert(p + 8 <= blob + len);
        switch (p[0]) {
        case 0:
            assert(p + 20 <= blob + len && p[1] == cpus && p[2] == 0x14);
            assert(p[3] == (cpus ? 1 : 3) && read32(p + 4) == RS_MODEL_SIGNATURE);
            assert(read32(p + 8) == 0x0099d3fa);
            ++cpus;
            p += 12;
            break;
        case 1: assert(!p[1] && !memcmp(p + 2, "NEC98 ", 6)); break;
        case 2: assert(p[1] == RS_IO_ID && read32(p + 4) == RS_IOAPIC_BASE); break;
        case 3:
            assert(p[5] == p[7] && p[6] == RS_IO_ID && p[7] < 16);
            irqs |= 1u << p[7];
            break;
        case 4:
            assert(p[7] < 2 && p[1] == (p[7] ? 1 : 3) && p[6] == (p[7] ? 255 : 0));
            locals |= 1u << p[7];
            break;
        default: assert(0);
        }
        p += 8;
    }
    assert(cpus == n && irqs == 0xff7f && locals == 3 && p == blob + len);
}

static void inventory(unsigned n, unsigned mib)
{
    uint8_t rom[RS_DMI_BYTES] = {0};
    assert(!rs_smbios(rom, 0xfb801, n, 0, mib, 0));
    assert(!rs_smbios(rom, 0xfb800, 3, 0, mib, 0));
    assert(!rs_smbios(rom, 0xfb800, n, 0, 4096, 0));
    rom[RS_DMI_BYTES - 1] = 1;
    assert(!rs_smbios(rom, 0xfb800, n, 0, mib, 0) && !rom[0]);
    rom[RS_DMI_BYTES - 1] = 0;
    size_t len = rs_smbios(rom, 0xfb800, n, 0x1788ab3b, mib, 78643200);
    assert(len > 32 && len <= RS_DMI_BYTES - 2);
    assert(!memcmp(rom, "_SM_", 4) && rom[5] == 31 && !sum(rom, 31));
    assert(!memcmp(rom + 16, "_DMI_", 5) && !sum(rom + 16, 15));
    assert(read32(rom + 24) == 0xfb820 && (read32(rom + 22) & 65535) == len - 32);
    uint8_t lanes[2] = {0};
    for (unsigned i = 0; i < RS_DMI_BYTES; ++i) lanes[i & 1] += rom[i];
    assert(!lanes[0] && !lanes[1]);
    unsigned cpus = 0, longest = 0, entries = 0, handles = 0;
    unsigned capacity = mib < 15 ? 1 + mib : mib, mapped = 0;
    for (size_t i = 32; i < len;) {
        const uint8_t *p = rom + i;
        assert(i + 4 <= len && p[1] >= 4 && i + p[1] < len);
        assert(p[3] == 0);
        if (p[0] == 4) {
            assert(read32(p + 8) == RS_MODEL_SIGNATURE && read32(p + 12) == 0x1788ab3b);
            assert((read32(p + 22) & 65535) == 78);
            assert(p[p[1] + 4] == '0' + cpus);
            ++cpus;
        } else if (p[0] == 16) assert(read32(p + 7) == capacity * 1024);
        else if (p[0] == 17) assert((read32(p + 12) & 65535) == capacity);
        else if (p[0] == 19) {
            assert(read32(p + 4) == (mapped ? 16384 : 0));
            mapped += read32(p + 8) - read32(p + 4) + 1;
        }
        if (p[2] < 32) {
            assert(!(handles & (1u << p[2])));
            handles |= 1u << p[2];
        }
        size_t next = i + p[1];
        while (next + 1 < len && (rom[next] || rom[next + 1])) ++next;
        next += 2;
        assert(next <= len && (p[0] == 127) == (next == len));
        if (next - i > longest) longest = (unsigned)(next - i);
        i = next;
        ++entries;
    }
    assert(entries == (read32(rom + 28) & 65535) && (read32(rom + 8) & 65535) == longest);
    assert(cpus == n && mapped == capacity * 1024 && (handles & 15) == 15);
}

static void exchange(unsigned n)
{
    assert(rs_fabric_init(&f, n) && rs_lapic_pic(&f));
    write_local(0, 0xf0, 0x1ff);
    assert(rs_lapic_pic(&f));
    write_local(0, 0x350, RS_MASKED);
    assert(!rs_lapic_pic(&f));
    for (unsigned i = 1; i < n; ++i) {
        assert(f.cpu[i].state == RS_WAIT_SIPI);
        write_local(0, 0x310, i << 24);
        write_local(0, 0x300, 0xc500);
        write_local(0, 0x300, 0x8500);
        write_local(0, 0x300, 0x4609);
        write_local(0, 0x300, 0x460a);
        assert(f.cpu[i].state == RS_STARTING && f.cpu[i].vector == 9);
        f.cpu[i].state = RS_ONLINE;
        write_local(i, 0xf0, 0x1ff);
        write_local(i, 0xd0, 1u << (24 + i));
        assert(read_local(i, 0x20) == i << 24 && read_local(i, 0x30) == 0x50014);
    }
    write_local(0, 0x300, 0xc0051); // all excluding self
    write_local(0, 0x300, 0xc0088);
    assert(rs_lapic_ack(&f, 0, true) == -1);
    for (unsigned i = 1; i < n; ++i) {
        assert(rs_lapic_ack(&f, i, false) == -1);
        assert(read_local(i, 0x240) == 0x100);
        assert(rs_lapic_ack(&f, i, true) == 0x88 && read_local(i, 0xa0) == 0x80);
        assert(read_local(i, 0x140) == 0x100 && rs_lapic_ack(&f, i, true) == -1);
        write_local(i, 0x80, 0x5f);
        write_local(i, 0xb0, 0);
        assert(rs_lapic_ack(&f, i, true) == -1);
        write_local(i, 0x80, 0x40);
        assert(rs_lapic_ack(&f, i, true) == 0x51);
        write_local(i, 0xb0, 0);
        write_local(i, 0x80, 0);
        write_local(i, 0x300, 0x40400); // NMI to self
        assert(rs_lapic_ack(&f, i, false) == 2 && rs_lapic_ack(&f, i, false) == -1);
    }
    write_local(0, 0x310, 0xaa000000);
    write_local(0, 0x300, 0x859);
    for (unsigned i = 0; i < n; ++i) {
        assert(rs_lapic_ack(&f, i, true) == (i & 1 ? 0x59 : -1));
        write_local(i, 0xb0, 0);
    }
    unsigned seen = 0;
    for (unsigned i = 0; i < n; ++i) {
        write_local(0, 0x300, 0x80161);
        for (unsigned j = 0; j < n; ++j)
            if (rs_lapic_ack(&f, j, true) == 0x61) {
                seen |= 1u << j;
                write_local(j, 0xb0, 0);
            }
    }
    assert(seen == (1u << n) - 1);
    write_local(0, 0x300, 0x4000f);
    write_local(0, 0x280, 0);
    assert(read_local(0, 0x280) == 32 && rs_lapic_ack(&f, 0, true) == -1);
}

static void pins(void)
{
    for (unsigned irq = 0; irq < 16; ++irq) {
        unsigned sel = 16 + 2 * irq;
        io(sel + 1, 1u << 24);
        io(sel, 0x71 | RS_LEVEL);
        rs_ioapic_line(&f, irq, true);
        assert(rs_ioapic_read(&f, 0x10) == (0x71 | 0xc000));
        assert(rs_lapic_ack(&f, 1, true) == 0x71);
        write_local(1, 0xb0, 0);
        assert(rs_lapic_ack(&f, 1, true) == 0x71);
        rs_ioapic_line(&f, irq, false);
        write_local(1, 0xb0, 0);
        assert(rs_ioapic_read(&f, 0x10) == (0x71 | 0x8000));
        assert(rs_lapic_ack(&f, 1, true) == -1);
        io(sel, 0xa3);
        rs_ioapic_line(&f, irq, true);
        assert(rs_lapic_ack(&f, 1, true) == 0xa3);
        write_local(1, 0xb0, 0);
        assert(rs_lapic_ack(&f, 1, true) == -1);
        io(sel, RS_MASKED);
        rs_ioapic_line(&f, irq, true);
        assert(rs_lapic_ack(&f, 1, true) == -1);
        rs_ioapic_line(&f, irq, false);
    }
}

static void timers(void)
{
    const unsigned divide[] = {2,4,8,16,32,64,128,1};
    for (unsigned i = 0; i < 8; ++i) {
        unsigned d = divide[i];
        write_local(1, 0x3e0, (i < 4 ? i : i + 4));
        write_local(1, 0x320, 0xc2);
        write_local(1, 0x380, 35);
        assert(rs_local_deadline(&f.cpu[1]) == 35 * d);
        rs_lapic_tick(&f, 35 * d - 1);
        assert(rs_local_deadline(&f.cpu[1]) == 1);
        assert(read_local(1, 0x390) == 1 && rs_lapic_ack(&f, 1, true) == -1);
        rs_lapic_tick(&f, 1);
        assert(read_local(1, 0x390) == 0 && rs_lapic_ack(&f, 1, true) == 0xc2);
        write_local(1, 0xb0, 0);
        write_local(1, 0x320, RS_PERIODIC | 0x92);
        write_local(1, 0x380, 11);
        rs_lapic_tick(&f, 40 * d);
        assert(rs_local_deadline(&f.cpu[1]) == 4 * d);
        assert(read_local(1, 0x390) == 4 && rs_lapic_ack(&f, 1, true) == 0x92);
        write_local(1, 0xb0, 0);
        assert(rs_lapic_ack(&f, 1, true) == -1);
        write_local(1, 0x380, UINT32_MAX);
        assert(rs_local_deadline(&f.cpu[1]) == (uint64_t)UINT32_MAX * d);
        write_local(1, 0x380, 0);
        assert(rs_local_deadline(&f.cpu[1]) == UINT64_MAX);
    }
}

// Check vector ordering across every pair of bitmap words, including
// the top bit. All requests start pending, then the ISR alone holds
// them. EOI must retire exactly the highest in-service vector.
static void vector_order(void)
{
    assert(rs_fabric_init(&f, 2));
    RSLocal *c = &f.cpu[0];
    write_local(0, 0xf0, 0x1ff);
    for (unsigned i = 16; i < 256; ++i) c->irr[i >> 5] |= 1u << (i & 31);
    for (int v = 255; v >= 16; --v) {
        write_local(0, 0x80, v & 0xf0);
        assert(!rs_lapic_pending(c, true) && rs_lapic_ack(&f, 0, true) == -1);
        write_local(0, 0x80, (v & 0xf0) - 1);
        assert(!rs_lapic_pending(c, false) && rs_lapic_pending(c, true));
        assert(rs_lapic_ack(&f, 0, true) == v);
        assert(!rs_lapic_pending(c, true) && read_local(0, 0xa0) == (unsigned)(v & 0xf0));
        write_local(0, 0xb0, 0);
    }
    assert(!rs_lapic_pending(c, true) && rs_lapic_ack(&f, 0, true) == -1);
    write_local(0, 0x80, 0);
    for (unsigned i = 16; i < 256; ++i) c->isr[i >> 5] |= 1u << (i & 31);
    for (int v = 255; v >= 16; --v) {
        unsigned word = v >> 5;
        uint32_t bits = c->isr[word], bit = 1u << (v & 31);
        assert(bits & bit);
        assert(read_local(0, 0xa0) == (unsigned)(v & 0xf0));
        write_local(0, 0xb0, 0);
        assert(c->isr[word] == (bits & ~bit));
    }
    assert(read_local(0, 0xa0) == 0);
}

int main(void)
{
    vector_order();
    assert(!rs_fabric_init(&f, 3) && !rs_fabric_init(&f, 0) && !rs_fabric_init(&f, 16));
    const unsigned sizes[] = {0, 1, 14, 15, 16, 64, 256, 4095};
    for (unsigned n = 1; n <= RS_CPUS; n *= 2)
        for (unsigned k = 0; k < sizeof(sizes) / sizeof(sizes[0]); ++k) inventory(n, sizes[k]);
    puts("SMBIOS 2.3 inventory, CPU identities, memory maps and ROM guards OK");
    table(1);
    assert(rs_fabric_init(&f, 1) && rs_lapic_pic(&f));
    write_local(0, 0xf0, 0x1ff);
    write_local(0, 0x350, RS_MASKED);
    assert(!rs_lapic_pic(&f));
    io(16, 0x51);
    rs_ioapic_line(&f, 0, true);
    assert(rs_lapic_ack(&f, 0, true) == 0x51);
    write_local(0, 0xb0, 0);
    write_local(0, 0x300, 0x40061); // self IPI
    assert(rs_lapic_ack(&f, 0, true) == 0x61);
    write_local(0, 0xb0, 0);
    write_local(0, 0x320, 0x71);
    write_local(0, 0x380, 4);
    rs_lapic_tick(&f, 8);
    assert(rs_lapic_ack(&f, 0, true) == 0x71);
    puts("1 CPU: MP table, I/O APIC, self IPI and timer OK");
    for (unsigned n = 2; n <= RS_CPUS; n *= 2) {
        table(n);
        exchange(n);
        timers();
        pins();
        write_local(0, 0x300, 0xcc500);
        for (unsigned i = 1; i < n; ++i) assert(f.cpu[i].state == RS_WAIT_SIPI);
        printf("%u CPUs: MP table, INIT/SIPI, priorities, IPI, NMI, I/O APIC and timers OK\n", n);
    }
}
