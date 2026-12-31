/* Exercise the live RS string engine in a disposable CPU and framebuffer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(__aarch64__)
#include "rs_page.h"
extern const void * MEMCALL cpu_rs_data_tlb(void);

static void span_complete(void)
{
    /* Stand in for a just-completed Metal pass copying back a row. */
    memset((uint8_t *)rs_nd2.pixels + 16, 0x6d, 16);
    rs_nd2.fence = NULL;
}

static int warm(uint32_t to, uint32_t from, uint32_t dst, uint32_t src)
{
    return laddr2paddr(from, CPU_PAGE_READ_DATA) == src &&
           laddr2paddr(to, CPU_PAGE_WRITE_DATA) == dst;
}

static int span_guards(void)
{
    enum { RAM = 0x62000, R = 0x80402000, D = 0x80404000, A = 0x80406000, V = ND2_BASE };
    uint8_t *vram = (uint8_t *)rs_nd2.pixels;
    uint8_t table[8192], tlb[24 * RS_TLB_COUNT];
    uint32_t original = memp_read32(0x61010);
    VERIFY(!cpu_rs_display_movsd(D, R, 16)); /* Both translations cold. */
    VERIFY(laddr2paddr(R, CPU_PAGE_READ_DATA) == RAM);
    VERIFY(laddr2paddr(D, CPU_PAGE_READ_DATA) == V);
    VERIFY(!cpu_rs_display_movsd(D, R, 16)); /* First write must set D. */
    VERIFY(memp_read32(0x61010) == (original | CPU_PTE_ACCESS));
    VERIFY(warm(D, R, V, RAM) && warm(R, A, RAM, V));
    VERIFY(!cpu_rep_page(D, TRUE) && !cpu_rep_page(D, FALSE));
    VERIFY(!cpu_rs_page(D, CPU_PAGE_WRITE_DATA) && !cpu_rs_page(D, CPU_PAGE_READ_DATA));
    const uint8_t *view = cpu_rs_data_tlb();
    VERIFY(view);
    memcpy(tlb, view, sizeof(tlb));
    memcpy(table, mem + 0x60000, sizeof(table));
    memset(mem + RAM, 0x39, 4096);
    memset(vram, 0x9e, 4096);
    rs_nd2.written = rs_nd2.changed_end = 0;
    rs_nd2.changed_start = ND2_SIZE;
    rs_nd2.dirty = false;
    VERIFY(!cpu_rs_display_movsd(D, R, 0) && !cpu_rs_display_movsd(D, R, 4100));
    VERIFY(!cpu_rs_display_movsd(D, R, 15) && !cpu_rs_display_movsd(D, R + 2, 16));
    VERIFY(!cpu_rs_display_movsd(D + 1, R, 16) && !cpu_rs_display_movsd(D, R, 17));
    VERIFY(!cpu_rs_display_movsd(D + 4092, R, 16) && !cpu_rs_display_movsd(D, R + 4092, 16));
    VERIFY(!cpu_rs_display_movsd(D + 4, A, 16)); /* Alias, forward replication. */
    VERIFY(!cpu_rs_display_movsd(R, R, 16)); /* Leave ordinary RAM to mem_rep_write. */
    CPU_ADRSMASK ^= 0x100000;
    VERIFY(!cpu_rs_display_movsd(D, R, 16));
    CPU_ADRSMASK = UINT32_MAX;
    CPU_STAT_PAGING = 0;
    VERIFY(!cpu_rs_display_movsd(D, R, 16));
    CPU_STAT_PAGING = 1;
    rs_nd2.movsd = false;
    VERIFY(!cpu_rs_display_movsd(D, R, 16));
    rs_nd2.movsd = true;
    VERIFY(!rs_nd2.dirty && !rs_nd2.written && vram[0] == 0x9e);
    VERIFY(cpu_rs_display_movsd(D + 16, R, 16));
    VERIFY(vram[15] == 0x9e && vram[16] == 0x39 && vram[31] == 0x39 && vram[32] == 0x9e);
    VERIFY(rs_nd2.dirty && rs_nd2.changed_start == 16 && rs_nd2.changed_end == 32 && rs_nd2.written == 32);
    VERIFY(cpu_rs_display_movsd(D, A + 4, 32) && vram[12] == 0x39 && vram[28] == 0x9e);
    VERIFY(cpu_rs_display_movsd(R, D, 4096) && !memcmp(mem + RAM, vram, 4096));
    /* A warm read must retire a pending copy like scalar MMIO. Cold
       or otherwise ineligible transfers must leave it to the fallback. */
    ND2Fence pending = {0};
    void (*finish)(void) = rs_nd2.gpu_finish;
    VERIFY(!rs_nd2.fence && vram[16] != 0x6d);
    rs_nd2.gpu_finish = span_complete;
    rs_nd2.fence = &pending;
    int declined = !cpu_rs_display_movsd(R + 2, A + 16, 16) && rs_nd2.fence == &pending;
    int retired = cpu_rs_display_movsd(R + 32, A + 16, 16) && !rs_nd2.fence;
    rs_nd2.gpu_finish = finish;
    rs_nd2.fence = NULL;
    VERIFY(declined && retired && vram[16] == 0x6d);
    VERIFY(!memcmp(mem + RAM + 32, vram + 16, 16));
    VERIFY(!memcmp(tlb, view, sizeof(tlb)) && !memcmp(table, mem + 0x60000, sizeof(table)));
    tlb_flush_page(D);
    VERIFY(!cpu_rs_display_movsd(D, R, 16));

    /* A control register and a supervisor page must not be ordinary VRAM. */
    memp_write32(0x61010, ND2_CONTROL | 7);
    VERIFY(warm(D, R, ND2_CONTROL, RAM));
    VERIFY(!cpu_rs_display_movsd(D, R, 16) && !cpu_rs_display_movsd(R, D, 16));
    memp_write32(0x61010, V | 3);
    tlb_flush_page(D);
    VERIFY(warm(D, R, V, RAM));
    CPU_STAT_CPL = 3;
    CPU_STAT_USER_MODE = CPU_PAGE_USER_MODE;
    VERIFY(!cpu_rs_display_movsd(D, R, 16) && !cpu_rs_display_movsd(R, D, 16));
    CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    return 1;
}

// First and last texture pages can be copied only on the expanded GPU.
// Neither the unused gap nor the device bitmap heap participates.
static int span_texture_guards(int heap)
{
    enum { RAM = 0x62000, R = 0x80402000, D = 0x80404000, A = 0x80406000 };
    static const unsigned offsets[] = {
        ND2_SIZE, ND2_TEXTURE_END - ND2_PAGE, ND2_TEXTURE_END,
        ND2_DDB_FIRST, ND2_APERTURE - ND2_PAGE, ND2_APERTURE
    };
    VERIFY(rs_nd2.gpu && !!rs_nd2.vram == heap);
    rs_nd2.written = rs_nd2.changed_end = 0;
    rs_nd2.changed_start = ND2_SIZE;
    rs_nd2.dirty = false;
    for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
        unsigned off = offsets[i];
        uint32_t addr = ND2_BASE + off;
        memp_write32(0x61010, addr | 7);
        memp_write32(0x61018, addr | 7);
        tlb_flush_all();
        VERIFY(warm(D, R, addr, RAM) && warm(R, A, RAM, addr));
        rs_nd2.texture_epoch = 55;
        if (!heap || off >= ND2_TEXTURE_END) {
            VERIFY(!cpu_rs_display_movsd(D, R, ND2_PAGE));
            VERIFY(!cpu_rs_display_movsd(R, A, ND2_PAGE));
            VERIFY(!nd2_copy_forward(&rs_nd2, addr, mem + RAM, ND2_PAGE));
            VERIFY(rs_nd2.texture_epoch == 55);
            continue;
        }
        uint8_t *vram = (uint8_t *)rs_nd2.pixels + off;
        memset(rs_nd2.vram, 0, sizeof *rs_nd2.vram);
        memset(mem + RAM, 0x3b + i, ND2_PAGE);
        VERIFY(!cpu_rs_display_movsd(D + 4, A, 32) && rs_nd2.texture_epoch == 55);
        VERIFY(cpu_rs_display_movsd(D, R, ND2_PAGE));
        VERIFY(!memcmp(mem + RAM, vram, ND2_PAGE) && !rs_nd2.texture_epoch);
        ND2VramPages bits = {0};
        unsigned page = (off - ND2_SIZE) / ND2_PAGE;
        bits.bits[page/64] = UINT64_C(1) << (page%64);
        VERIFY(!memcmp(rs_nd2.vram, &bits, sizeof bits));
        rs_nd2.texture_epoch = 77;
        memset(mem + RAM, 0, ND2_PAGE);
        VERIFY(cpu_rs_display_movsd(R, A, ND2_PAGE));
        VERIFY(!memcmp(mem + RAM, vram, ND2_PAGE) && rs_nd2.texture_epoch == 77);
        VERIFY(!rs_nd2.dirty && !rs_nd2.written && !rs_nd2.changed_end && rs_nd2.changed_start == ND2_SIZE);
    }
    return 1;
}
#endif

__attribute__((visibility("default"))) int nd2_span_test(int heap)
{
#if defined(__aarch64__)
    enum { R = 0x80402000, D = 0x80404000, A = 0x80406000 };
    VERIFY(rs_nd2.pixels && rs_nd2.movsd);
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_USER_MODE = CPU_STAT_CPL = CPU_STAT_WP = 0;
    CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = 1;
    CPU_ADRSMASK = CPU_EIPMASK = UINT32_MAX;
    CPU_CR3 = CPU_STAT_PDE_BASE = 0x60000;
    CPU_INST_AS32 = CPU_INST_OP32 = 1;
    CPU_INST_REPUSE = 0xf3;
    CPU_INST_SEGUSE = CPU_TRAP = CPU_STAT_BP = CPU_STAT_BP_EVENT = 0;
    for (unsigned i = RS_ES; i <= RS_DS; ++i) {
        descriptor_t *d = &CPU_STAT_SREG(i);
        memset(d, 0, sizeof(*d));
        d->s = d->valid = d->d = d->p = d->u.seg.wr = 1;
        d->u.seg.c = i == RS_CS;
        d->u.seg.limit = UINT32_MAX;
        d->flag = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE;
    }
    memset(mem + 0x60000, 0, 0x4000);
    memp_write32(0x60000 + (R >> 22) * 4, 0x61007);
    for (unsigned i = 0; i < 6; ++i)
        memp_write32(0x61008 + i * 4, (i < 2 ? 0x62000u : ND2_BASE) + (i & 1) * 4096 + 7);
    tlb_flush_all();
    VERIFY(span_guards() && span_texture_guards(heap));
    /* With the optional heap the second page is a texture. Test the
       boundary with the same short counts, faults and alias patterns. */
    unsigned base = heap ? ND2_SIZE - ND2_PAGE : 0;
    uint8_t *video = (uint8_t *)rs_nd2.pixels + base;

    /* Compare the complete register file, remaining cycles, A/D bits,
       physical bytes, dirty bounds and DTLB after each partial REP. */
    memp_write32(0x61010, ND2_BASE | 7);
    CPU_EIP = 0x20002;
    CPU_PREV_EIP = 0x20000;
    static const uint32_t pairs[][2] = {
        {R, D}, {D, R}, {D, D + 8}, {D + 8, D}, {D + 4, A}, {D, A + 4},
        {D, A}, {D + 4068, R + 4076}, {R + 4084, D}, {D + 4092, A + 4092},
        {D + 4095, R + 4095}, {D + 3, R + 2}, {D + 4, R + 1}, {R + 12, R}
    };
    const I386STAT initial = CPU_STATSAVE;
    static const unsigned counts[] = {0,1,3,4,5,17,87,1024,UINT32_MAX};
    static const int clocks[] = {1,5,6,15,20,21,23,25,26,70,127,512};
    static uint8_t saved[0x4000], frame[8192], tlb[24 * RS_TLB_COUNT];
    I386STAT expected = {0};
    unsigned changed = 0, end = 0, written = 0, cases = 0;
    bool dirty = false;
    uint64_t epoch = 0, pages = 0;
    for (unsigned i = 0; i < sizeof(pairs)/sizeof(*pairs); ++i)
    for (unsigned flags = 0; flags < 8; ++flags)
    for (unsigned j = 0; j < sizeof(counts)/sizeof(*counts); ++j)
    for (unsigned k = 0; k < sizeof(clocks)/sizeof(*clocks); ++k) {
        /* Move descending runs away from the low border of the page. */
        uint32_t extra = (flags & 1) ? 512 : 0;
        for (unsigned fast = 0; fast < 2; ++fast) {
            CPU_STATSAVE = initial;
            CPU_EFLAG = 0x247 | ((flags & 1) ? D_FLAG : 0);
            CPU_ESI = pairs[i][0] + extra;
            CPU_EDI = pairs[i][1] + extra;
            CPU_ECX = counts[j];
            CPU_REMCLOCK = CPU_BASECLOCK = clocks[k];
            CPU_STAT_CPL = (flags & 4) ? 3 : 0;
            CPU_STAT_USER_MODE = (flags & 4) ? CPU_PAGE_USER_MODE : 0;
            memset(mem + 0x60000, 0, 0x2000);
            memp_write32(0x60000 + (R >> 22) * 4, 0x61007);
            for (unsigned n = 0; n < 6; ++n)
                memp_write32(0x61008 + n * 4, (n < 2 ? 0x62000u : ND2_BASE + base) + (n & 1) * 4096 + 7);
            for (unsigned n = 0; n < 8192; ++n) {
                mem[0x62000+n] = (uint8_t)(n*113 ^ (n>>7));
                video[n] = (uint8_t)(n*29 + (n>>3) + 2);
            }
            if (heap) rs_nd2.vram->bits[0] = 0;
            rs_nd2.texture_epoch = 1;
            rs_nd2.movsd = fast;
            rs_nd2.dirty = false;
            rs_nd2.written = rs_nd2.changed_end = 0;
            rs_nd2.changed_start = ND2_SIZE;
            tlb_flush_all();
            if (flags & 2) {
                laddr2paddr(CPU_ESI, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
                laddr2paddr(CPU_EDI, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
            }
            rs_string(0xa5, false);
            const void *entries = cpu_rs_data_tlb();
            VERIFY(entries);
            if (!fast) {
                expected = CPU_STATSAVE;
                memcpy(frame, video, sizeof(frame));
                memcpy(saved, mem + 0x60000, sizeof(saved));
                memcpy(tlb, entries, sizeof(tlb));
                changed = rs_nd2.changed_start;
                end = rs_nd2.changed_end;
                written = rs_nd2.written;
                dirty = rs_nd2.dirty;
                epoch = rs_nd2.texture_epoch;
                if (heap) pages = rs_nd2.vram->bits[0];
            } else {
                VERIFY(epoch == rs_nd2.texture_epoch && (!heap || pages == rs_nd2.vram->bits[0]));
                VERIFY(!memcmp(&expected, &CPU_STATSAVE, sizeof(expected)));
                VERIFY(!memcmp(saved, mem + 0x60000, sizeof(saved)));
                VERIFY(!memcmp(frame, video, sizeof(frame)));
                VERIFY(!memcmp(tlb, entries, sizeof(tlb)));
                VERIFY(changed == rs_nd2.changed_start && end == rs_nd2.changed_end &&
                       written == rs_nd2.written && dirty == rs_nd2.dirty);
            }
        }
        ++cases;
    }
    printf("NPDISP: %u REP MOVSD comparisons, RAM, VRAM, aliases, page permissions and timing OK%s\n",
           cases, heap ? " (texture boundary)" : "");
#else
    (void)heap;
#endif
    return 1;
}
