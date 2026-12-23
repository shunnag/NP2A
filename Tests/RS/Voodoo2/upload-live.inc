/* Run the actual RS string engine with a manually published FIFO or
 * texture window. Only the private test core can decline a whole run.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(__aarch64__)
#include "rs_page.h"
#include "rs_display.h"
extern const void * MEMCALL cpu_rs_data_tlb(void);

static void v2_upload_live(void)
{
    enum { R = 0x80402000, D = 0x80444000, TABLE = 0x64000, RAM = 0x70000 };
    static const struct {
        unsigned from, to, words, ticks;
    } trials[] = {
        {0, 0, 3, 99}, {0, 0, 4, 25}, {4, 12, 18, 21}, {16, 116, 12, 450},
        {0, 0, 1024, 5120}, {4088, 4072, 18, 120}, {16, 4092, 30, 111},
        {1, 0, 32, 70}, {0, 2, 32, 135}, {0, 0, 4096, 22201}
    };
    V2Card *original = v2_chip;
    V2Card *a = calloc(2, sizeof *a), *b = calloc(2, sizeof *b);
    static uint8_t table[8192], tlb[24 * RS_TLB_COUNT];
    V2_REQUIRE(a && b && !v2_submitted && !rs_nd2.movsd);
    I386STAT reset = CPU_STATSAVE, expected = {0};
    CPU_STAT_PAGING = 1;
    CPU_CR3 = CPU_STAT_PDE_BASE = TABLE;
    CPU_INST_AS32 = CPU_INST_OP32 = 1;
    CPU_INST_REPUSE = 0xf3;
    CPU_INST_SEGUSE = 0;
    CPU_EIP = 0x20002;
    CPU_PREV_EIP = 0x20000;
    I386STAT initial = CPU_STATSAVE;
    for (unsigned i = 0; i < 131072; ++i) mem[RAM+i] = (uint8_t)(i*31 + i/251 + 1);
    unsigned tests = 0, copied[2] = {0};
    for (unsigned tex = 0; tex < 2; ++tex)
    for (unsigned flags = 0; flags < 4; ++flags)
    for (unsigned n = 0; n < sizeof trials / sizeof *trials; ++n) {
        unsigned aperture = V2_BASE(0) + (tex ? V2_TEX : V2_CMD);
        for (unsigned fast = 0; fast <= 1; ++fast) {
            CPU_STATSAVE = initial;
            CPU_STAT_CPL = (flags & 2) ? 3 : 0;
            CPU_STAT_USER_MODE = (flags & 2) ? CPU_PAGE_USER_MODE : 0;
            CPU_ESI = R + trials[n].from;
            CPU_EDI = D + trials[n].to;
            CPU_ECX = trials[n].words;
            CPU_REMCLOCK = CPU_BASECLOCK = trials[n].ticks;
            memset(mem + TABLE, 0, 8192);
            memp_write32(TABLE + (R >> 22) * 4, TABLE + 4096 + 7);
            for (unsigned i = 0; i < 32; ++i) {
                memp_write32(TABLE + 4096 + (2+i)*4, RAM + 4096*i + 7);
                memp_write32(TABLE + 4096 + (68+i)*4, aperture + 4096*i + 7);
            }
            tlb_flush_all();
            v2_chip = fast ? b : a;
            for (unsigned k = 0; k < 2; ++k) {
                V2Card *c = v2_chip + k;
                memset(c, 0, offsetof(V2Card, frame));
                c->base = V2_BASE(k);
                c->enabled = true;
                c->pci = V2_PCI_FIFO | (k ? V2_BASE(0) | V2_PCI_SNOOP : 0);
                c->reg[V2_INIT7/4] = V2_EN | V2_OFFSCREEN | V2_MANUAL;
                c->fifo.base = 0x3f0000;
                c->fifo.capacity = 16384;
                c->mode[0] = V2_565;
                memset(c->frame + c->fifo.base / 2, 0xa7, 65536);
                memset(c->texture[0], 0xb1, 131072);
            }
            if (flags & 1) {
                laddr2paddr(CPU_ESI, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
                laddr2paddr(CPU_EDI, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
            }
            v2_scalar_writes = !fast;
            v2_uploaded[0] = v2_uploaded[1] = 0;
            rs_string(0xa5, false);
            const void *view = cpu_rs_data_tlb();
            V2_REQUIRE(view);
            if (!fast) {
                expected = CPU_STATSAVE;
                memcpy(tlb, view, sizeof tlb);
                memcpy(table, mem + TABLE, sizeof table);
            } else {
                V2_REQUIRE(!memcmp(&expected, &CPU_STATSAVE, sizeof expected));
                V2_REQUIRE(!memcmp(tlb, view, sizeof tlb));
                V2_REQUIRE(!memcmp(table, mem + TABLE, sizeof table));
                V2_REQUIRE(!memcmp(a, b, 2 * sizeof *a));
                V2_REQUIRE(!v2_uploaded[!tex]);
                if ((trials[n].from | trials[n].to) & 3) V2_REQUIRE(!v2_uploaded[tex]);
                copied[tex] += v2_uploaded[tex];
                ++tests;
            }
        }
    }
    V2_REQUIRE(copied[0] && copied[1]);
    printf("REP MOVSD: %u PCI runs match scalar registers, cycles, TLB, A/D and both cards "
           "(FIFO %u, texture %u bytes)\n", tests, copied[0], copied[1]);
    // The last trial maps exactly 32 RAM pages to TMU0. Alternate the
    // order each time. Do not count page-table setup, assertion cost or
    // a complete renderer in this measurement of one guest REP.
    if (getenv("NP2A_RS_MEASURE_V2_UPLOAD")) {
        enum { SAMPLES = 61, WORDS = 32 * 1024 };
        uint64_t ns[2][SAMPLES];
        for (unsigned j = 0; j <= SAMPLES; ++j)
        for (unsigned i = 0; i < 2; ++i) {
            unsigned fast = i ^ (j & 1);
            v2_scalar_writes = !fast;
            v2_chip = fast ? b : a;
            CPU_STATSAVE = initial;
            CPU_ESI = R;
            CPU_EDI = D;
            CPU_ECX = WORDS;
            CPU_REMCLOCK = CPU_BASECLOCK = 200000;
            tlb_flush_all();
            uint64_t start = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            rs_string(0xa5, false);
            uint64_t dt = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - start;
            if (j) ns[fast][j-1] = dt;
            V2_REQUIRE(!CPU_ECX && CPU_ESI == R + 4 * WORDS && CPU_EDI == D + 4 * WORDS);
            V2_REQUIRE(CPU_REMCLOCK == 200000 - 5 - 5 * WORDS);
            for (unsigned k = 0; k < 2; ++k)
                V2_REQUIRE(!memcmp(v2_chip[k].texture[0], mem + RAM, 4 * WORDS));
        }
        V2_REQUIRE(!memcmp(a, b, 2 * sizeof *a));
        for (unsigned k = 0; k < 2; ++k) qsort(ns[k], SAMPLES, sizeof(uint64_t), v2_time_cmp);
        double scalar = ns[0][SAMPLES / 2] / 1000., fast = ns[1][SAMPLES / 2] / 1000.;
        printf("SLI REP MOVSD: 128 KiB, median of %u pairs, scalar %.1f us, batched %.1f us, %.2fx\n",
               SAMPLES, scalar, fast, scalar / fast);
        v2_scalar_writes = 0;
    }
    v2_chip = original;
    CPU_STATSAVE = reset;
    tlb_flush_all();
    free(b);
    free(a);
}
#endif
