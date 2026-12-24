/* Appended to the temporary build of engine.c. Run one generated copy
 * both as a whole and one instruction at a time on the ordinary bus.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
extern uint8_t *rs_pixel_fixture(unsigned);
extern int rs_pixel_changed(void);
extern int rs_pixel_pair_test(uint32_t, uint32_t, uint32_t, uint32_t, unsigned);

#define PIXEL(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 0; } } while (0)

#if defined(__aarch64__)
#include "rs_page.h"

extern const void * MEMCALL cpu_rs_data_tlb(void);

// A wider DTLB can place an alias in an earlier page directory
// entry. Keep the directory at 60000h separate from all PTEs.
// 61000h maps the top 4 MiB. Allocate the earlier tables above the
// code, RAM and auxiliary test pages, with warm PDE access bits.
static uint32_t pixel_source_entry(uint32_t linear, uint32_t table)
{
    unsigned pd = linear >> 22;
    unsigned distance = 1023 - pd;
    if (distance) {
        table = 0x68000 + (distance - 1) * CPU_PAGE_SIZE;
        memp_write32(0x60000 + pd * 4, table | 0x27);
    }
    return table + ((linear >> 10) & 4092);
}

// Each load displaces the write translation, which the store must
// reproduce exactly. Use the same slot with varying virtual distances.
static int check_pixel_conflict(const RSBlock *b, uint32_t ip, uint32_t table,
                                uint32_t page, uint32_t vram, uint8_t *pixels)
{
    const uint32_t stride = RS_TLB_COUNT * CPU_PAGE_SIZE;
    const uint32_t alias = vram - stride, source = pixel_source_entry(alias, table);
    const uint32_t dir = 0x60ffc, target = 0xf0000000;
    const I386STAT start = CPU_STATSAVE;
    const uint32_t pde = memp_read32(dir);
    PIXEL((pde & ~CPU_PAGE_MASK) == table);
    memp_write32(source, 0x63007);
    tlb_flush_page(vram);
    CPU_ESI = alias + 16;
    uint32_t last = 0xbadc0de;
    PIXEL(rs_pixel_fixture(0));
    PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == target);
    // Cold A bit, then a warm source with an evicted destination.
    PIXEL(!cpu_rs_pixels(CPU_ESI, CPU_EDI, 64, &last) && memp_read32(source) == 0x63007);
    PIXEL(laddr2paddr(alias, CPU_PAGE_READ_DATA) == 0x63000);
    PIXEL(!cpu_rs_pixels(CPU_ESI, CPU_EDI, 64, &last));
    PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == target);
    const uint32_t r = memp_read32(source), w = memp_read32(page);
    const uint8_t *data = cpu_rs_data_tlb();
    PIXEL(data);
    // paging.c asserts the DTLB layout, including size, on Arm64.
    uint8_t tlb[24 * RS_TLB_COUNT], reference[4096];
    memcpy(tlb, data, sizeof(tlb));
    memset(pixels, 0x39, sizeof(reference));
    memcpy(reference, pixels, sizeof(reference));
#define COLD(address, replacement) do { \
        uint32_t prior = memp_read32(address); \
        memp_write32(address, replacement); \
        PIXEL(!cpu_rs_pixels(CPU_ESI, CPU_EDI, 64, &last)); \
        PIXEL(memp_read32(address) == (replacement)); \
        memp_write32(address, prior); \
        PIXEL(last == 0xbadc0de && !rs_pixel_changed()); \
        PIXEL(!memcmp(reference, pixels, sizeof(reference)) && !memcmp(tlb, data, sizeof(tlb))); \
    } while (0)
    COLD(source, r & ~CPU_PTE_PRESENT);
    COLD(source, r & ~CPU_PTE_ACCESS);
    COLD(source, target | 0x27); // a device read
    COLD(dir, pde & ~CPU_PDE_PRESENT);
    COLD(dir, pde & ~CPU_PDE_ACCESS);
    COLD(dir, pde & ~CPU_PDE_WRITABLE);
    COLD(dir, pde | CPU_PDE_PAGE_SIZE);
    COLD(dir, target | 0x27); // table now in MMIO
    COLD(page, w & ~CPU_PTE_PRESENT);
    COLD(page, w & ~CPU_PTE_ACCESS);
    COLD(page, w & ~CPU_PTE_DIRTY);
    COLD(page, w & ~CPU_PTE_WRITABLE);
    COLD(page, w ^ CPU_PTE_GLOBAL_PAGE);
    COLD(page, w ^ CPU_PTE_USER_MODE);
    COLD(page, w + 4096); // stale but still inside the same Xe10 window
#undef COLD
    CPU_CR4 |= CPU_CR4_PAE;
    PIXEL(!cpu_rs_pixels(CPU_ESI, CPU_EDI, 64, &last));
    CPU_CR4 &= ~CPU_CR4_PAE;
    CPU_STAT_PDE_BASE = target;
    PIXEL(!cpu_rs_pixels(CPU_ESI, CPU_EDI, 64, &last));
    CPU_STAT_PDE_BASE = 0x60000;
    PIXEL(!memcmp(reference, pixels, sizeof(reference)) && !memcmp(tlb, data, sizeof(tlb)));
    PIXEL(!rs_pixel_changed() && last == 0xbadc0de);

    for (unsigned i = 0; i < 256; ++i) {
        const unsigned distance = 1 + i % 7;
        const uint32_t src = vram - distance * stride;
        const uint32_t at = pixel_source_entry(src, table);
        const uint32_t read = 0x63021 | ((i & 7) << 1);
        const uint32_t write = w | (i & 8 ? CPU_PTE_USER_MODE : 0) | (i & 16 ? CPU_PTE_GLOBAL_PAGE : 0);
        CPU_STATSAVE = start;
        memp_write32(at, read);
        memp_write32(page, write);
        tlb_flush_page(vram);
        PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == target);
        memcpy(tlb, data, sizeof(tlb));
        CPU_ESI = src + ((i * 89u) & 4092);
        CPU_EDI = vram + ((i * 193u) & 4092);
        CPU_ECX = i ? 1 + (i * 147u) % 256u : 1024;
        CPU_REMCLOCK = i ? 21 + i * 73u % 4096u : 21504;
        const I386STAT before = CPU_STATSAVE;
        memset(pixels, 0x95, 4096);
        PIXEL(rs_pixel_fixture(0));
        PIXEL(pixel_loop(b, ip));
        PIXEL(rs_pixel_changed() && !memcmp(tlb, data, sizeof(tlb)));
        const I386STAT fast = CPU_STATSAVE;
        const unsigned n = before.cpu_regs.reg[RS_CX].d - CPU_ECX;
        PIXEL(n && n <= 1024 && (i || n == 1024));
        memcpy(reference, pixels, sizeof(reference));
        CPU_STATSAVE = before;
        memset(pixels, 0x95, 4096);
        PIXEL(rs_pixel_fixture(0));
        for (unsigned j = 0; j < 6 * n; ++j) PIXEL(execute_block(true) == RS_NO_SHADOW);
        PIXEL(rs_pixel_changed() && !memcmp(reference, pixels, sizeof(reference)));
        PIXEL(!memcmp(&fast, &CPU_STATSAVE, sizeof(fast)) && !memcmp(tlb, data, sizeof(tlb)));
        PIXEL(memp_read32(dir) == pde && memp_read32(at) == read && memp_read32(page) == write);
        memp_write32(at, 0);
    }
    memp_write32(page, w);
    tlb_flush_page(vram);
    PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == target);
    CPU_STATSAVE = start;
    puts("Xe10: 256 DTLB conflict comparisons, page walks and final translations OK");
    return 1;
}
#endif

__attribute__((visibility("default"))) int rs_pixel_check(void)
{
#if defined(__aarch64__)
    // Four separate registers, flat D/S, JNZ back to the load.
    static const uint8_t code[] = {
        0x8b,0x06, 0x83,0xc6,4, 0x89,0x07, 0x83,0xc7,4, 0x49, 0x75,0xf3
    };
    const uint32_t ip = 0xffc06000, ram = 0xffc07000, vram = 0xfffff000;
    const uint32_t table = 0x61000, page = table + 4092, target = 0xf0000000;
    uint8_t *pixels = rs_pixel_fixture(0);
    PIXEL(pixels);
    rs_boost.shift = dmac.working = 0;
    CPU_TRAP = CPU_STAT_BP = CPU_STAT_BP_EVENT = 0;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_USER_MODE = CPU_STAT_CPL = CPU_STAT_WP = 0;
    CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = 1;
    CPU_ADRSMASK = CPU_EIPMASK = UINT32_MAX;
    CPU_STATSAVE.cpu_inst_default.as_32 = CPU_STATSAVE.cpu_inst_default.op_32 = 1;
    i386cpuid.cpu_family = RS_FAMILY;
    i386cpuid.cpu_model = RS_MODEL;
    i386cpuid.cpu_stepping = RS_STEPPING;
    for (unsigned i = RS_CS; i <= RS_DS; ++i) {
        descriptor_t *d = &CPU_STAT_SREG(i);
        memset(d, 0, sizeof(*d));
        d->s = d->valid = d->d = d->p = d->u.seg.wr = 1;
        d->u.seg.c = i == RS_CS;
        d->u.seg.limit = UINT32_MAX;
        d->flag = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE;
    }
    CPU_CR3 = CPU_STAT_PDE_BASE = 0x60000;
    memset(mem + 0x60000, 0, 0x4000);
    memcpy(mem + 0x62000, code, sizeof(code));
    for (unsigned i = 0; i < 4096; ++i) mem[0x63000 + i] = (uint8_t)((i * 89) ^ (i >> 3));
    memp_write32(0x60ffc, table | 7);
    memp_write32(table + 24, 0x62007);
    memp_write32(table + 28, 0x63007);
    memp_write32(page, target | 3);
    tlb_flush_all();

    CPU_EIP = CPU_PREV_EIP = ip;
    CPU_EFLAG = 0x247;
    CPU_OV = 0;
    CPU_ESI = ram + 0x10;
    CPU_EDI = vram + 0x100;
    CPU_ECX = 160;
    CPU_BASECLOCK = CPU_REMCLOCK = 1000;
    RSBlock b = {0};
    rs_decode_block(&b, code, sizeof(code), rs_defaults());
    PIXEL(b.count == 6 && b.size == sizeof(code));
    PIXEL(laddr2paddr(ip, CPU_PAGE_READ_CODE) == 0x62000);
    PIXEL(laddr2paddr(ram, CPU_PAGE_READ_DATA) == 0x63000);
    PIXEL(!pixel_loop(&b, ip) && memp_read32(page) == (target | 3));
    PIXEL(laddr2paddr(vram, CPU_PAGE_READ_DATA) == target);
    PIXEL(!pixel_loop(&b, ip) && !(memp_read32(page) & CPU_PTE_DIRTY));
    PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == target);
    PIXEL(memp_read32(page) & CPU_PTE_DIRTY);

    uint8_t reference[4096];
    memcpy(reference, pixels, 4096);
    for (unsigned bad = 1; bad <= 15; ++bad) {
        PIXEL(rs_pixel_fixture(bad) == pixels);
        PIXEL(!pixel_loop(&b, ip) && !rs_pixel_changed());
        PIXEL(memcmp(reference, pixels, 4096) == 0);
    }
    PIXEL(rs_pixel_fixture(0));
    // Denied accesses cannot leave partial writes or advance state.
#define REFUSE(field, value) do { __typeof__(field) saved = (field); (field) = (value); \
    PIXEL(!pixel_loop(&b, ip) && !rs_pixel_changed()); (field) = saved; } while (0)
    REFUSE(CPU_REMCLOCK, 20);
    REFUSE(CPU_ECX, 0);
    REFUSE(CPU_ESI, ram + 1);
    REFUSE(CPU_EDI, vram + 2);
    REFUSE(CPU_ADRSMASK, 0xfffff);
    REFUSE(CPU_STAT_WP, 1);
    REFUSE(CPU_STAT_SREGBASE(RS_DS), 0x1000);
    REFUSE(CPU_STAT_SREGLIMIT(RS_DS), 0xffff);
    REFUSE(CPU_STAT_SREG(RS_DS).flag, CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE);
    REFUSE(CPU_STAT_BP, 1);
    REFUSE(CPU_TRAP, 1);
    REFUSE(CPU_EFLAG, CPU_EFLAG | RF_FLAG);
    REFUSE(CPU_EFLAG, CPU_EFLAG | T_FLAG);
    REFUSE(CPU_RESETREQ, 1);
    REFUSE(dmac.working, 1);
    REFUSE(rs_boost.shift, 1);
    REFUSE(b.op[0].mode, RS_LOCK | b.mode);
    REFUSE(b.op[1].imm, 8);
    REFUSE(b.op[2].index, RS_AX);
    REFUSE(b.op[2].base, RS_SI);
    REFUSE(b.op[3].dst, RS_SI);
    REFUSE(b.op[4].dst, RS_DI);
    REFUSE(b.op[5].imm, (uint32_t)-12);
    REFUSE(b.op[5].cc, 4);
#undef REFUSE
    CPU_STAT_USER_MODE = CPU_PAGE_USER_MODE;
    CPU_STAT_CPL = 3;
    PIXEL(!pixel_loop(&b, ip));
    CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    PIXEL(!rs_pixel_changed() && !memcmp(reference, pixels, 4096));
    PIXEL(CPU_EIP == ip && CPU_ECX == 160 && CPU_REMCLOCK == 1000);

    const __typeof__(CPU_STATSAVE) start = CPU_STATSAVE;
    unsigned trials = 0;
    // Boundaries include a carry out of the last destination ADD,
    // overflow on DEC and the final not-taken branch. Repeat at the
    // same PC across an issue profile change. No stale block may win.
    PIXEL(!rs_issue);
    i386cpuid.cpu_stepping ^= 1;
    rs_issue_select(true);
    PIXEL(!rs_issue);
    i386cpuid.cpu_stepping ^= 1;
    for (unsigned trial = 0; trial < 1024; ++trial) {
        unsigned i = trial % 512;
        if (!i) {
            rs_issue_select(trial < 512);
            PIXEL(rs_issue == (trial < 512));
            PIXEL(!rs_slot(ip)->count);
            rs_decode_profile(&b, code, sizeof(code), rs_defaults(), rs_issue);
            unsigned period = rs_branch_cost(&b.op[5]);
            for (unsigned j = 0; j < 5; j++) period += b.op[j].cycles;
            PIXEL(period == (rs_issue ? 6 : 21));
        }
        CPU_STATSAVE = start;
        CPU_ESI = ram + ((i * 173u) & 4092);
        CPU_EDI = vram + ((i * 203u) & 4092);
        CPU_ECX = i & 1 ? 1 + (i * 19u % 160u) : 0x80000000u;
        CPU_EFLAG = 2 | (i * 73u & 0xcd5);
        CPU_OV = i & 4 ? 0x800 : 0;
        CPU_REMCLOCK = (rs_issue ? 8 : 21) + (i * 31u % 4096u);
        if (i == 0) CPU_REMCLOCK = rs_issue ? 8192 : 21504;  // entire page
        if (i == 1) CPU_EDI = 0xfffffffc;
        const __typeof__(CPU_STATSAVE) before = CPU_STATSAVE;
        memset(pixels, 0xa3, 4096);
        PIXEL(pixel_loop(&b, ip));
        PIXEL(rs_pixel_changed());
        uint32_t n = before.cpu_regs.reg[RS_CX].d - CPU_ECX;
        PIXEL(n >= 1 && n <= 1024);
        PIXEL(i != 0 || n == 1024);
        PIXEL(i != 1 || (n == 1 && !CPU_EDI && (CPU_FLAGL & C_FLAG)));
        __typeof__(CPU_STATSAVE) fast = CPU_STATSAVE;
        memcpy(reference, pixels, sizeof(reference));

        CPU_STATSAVE = before;
        PIXEL(rs_pixel_fixture(0));
        for (unsigned j = 0; j < 6 * n; ++j)
            PIXEL(execute_block(true) == RS_NO_SHADOW);
        PIXEL(rs_pixel_changed() && !memcmp(reference, pixels, 4096));
        PIXEL(!memcmp(&CPU_STATSAVE.cpu_regs, &fast.cpu_regs, sizeof(fast.cpu_regs)));
        PIXEL(CPU_REMCLOCK == fast.remainclock);
        PIXEL(!memcmp(&CPU_STATSAVE, &fast, sizeof(fast)));
        trials++;
    }
    CPU_STATSAVE = start;
    PIXEL(check_pixel_conflict(&b, ip, table, page, vram, pixels));
    // An alias of the idle peer's RAM that shares the Xe10 DTLB slot.
    uint32_t slot = pixel_source_entry(vram - RS_TLB_COUNT * CPU_PAGE_SIZE, table);
    memp_write32(slot, memp_read32(table + 28));
    PIXEL(rs_pixel_pair_test(ip, ram, vram, vram - RS_TLB_COUNT * CPU_PAGE_SIZE,
                             21 - b.op[0].cycles - b.op[1].cycles));
    memp_write32(slot, 0);
    tlb_flush_page(vram);
    memp_write32(page, 0x64007);
    PIXEL(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == 0x64000);
    PIXEL(!pixel_loop(&b, ip));
    printf("Xe10 copy: %u single-step comparisons and page, register and device guards OK\n", trials);
#endif
    return 1;
}
