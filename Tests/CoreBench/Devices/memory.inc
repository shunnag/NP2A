/* Appended to the test copy of each CPU's cpumem.c.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#define CHECK_BUS(condition) do { if (!(condition)) { \
    fprintf(stderr, "memory %d: %s\n", __LINE__, #condition); return 0; \
} } while (0)

#ifdef CPUCORE_IA32
#define check_bus check_bus_ia32
#define OPEN_MASK 0xffffffffu
#define UNSIGNED_TOP(x) (_Generic((x), unsigned int: 1, default: 0) && (x) == 0x80000000u)
_Static_assert(UNSIGNED_TOP(CPU_FEATURE_PBE), "PBE");
_Static_assert(UNSIGNED_TOP(CPU_FEATURE_EX_3DNOW), "3DNow!");
_Static_assert(UNSIGNED_TOP(CPU_CR0_PG), "CR0.PG");

/* BIOS translation is a separate walker. Put the buffer in two
 * non-contiguous frames and vary both original PTE status bits. */
static int check_bios_pages(void)
{
    const UINT32 base = 0x18000, pte = 0x19000 + 4 * 0x6f;
    const UINT32 first = 0x28000, second = 0x24000;
    const UINT32 old_dir = CPU_STAT_PDE_BASE;
    const int old_pg = CPU_STAT_PAGING;
    const UINT32 saved[] = {memp_read32(base), memp_read32(pte), memp_read32(pte+4)};
    UINT8 a[17], b[17], data[32], got[32];
    for (int i = 0; i < 32; ++i) data[i] = (UINT8)(i*13+7);
    memcpy(a, mem + first + 0xfef, 17);
    memcpy(b, mem + second, 17);
    CPU_STAT_PDE_BASE = base;
    CPU_STAT_PAGING = 1;
    for (int ad = 0; ad < 4; ++ad)
    for (int wr = 0; wr < 2; ++wr)
    for (int path = 0; path < 3; ++path) {
        const UINT32 bits = 0xa07 | (ad << 5);
        const UINT32 want = bits | (wr ? 0x60 : 0x20);
        memp_write32(base, 0x19007);
        memp_write32(pte, first | bits);
        memp_write32(pte+4, second | bits);
        mem[first+0xfef] = mem[second+16] = 0xee;
        if (wr) {
            memset(mem + first + 0xff0, 0, 16);
            memset(mem + second, 0, 16);
            if (!path) meml_writes(0x6fff0, data, 32);
            else if (path == 1) memr_writes(0x6f00, 0xff0, data, 32);
            else memr_write16(0x6f00, 0xfff, 0x7856);
            if (path < 2) {
                CHECK_BUS(!memcmp(data, mem + first + 0xff0, 16));
                CHECK_BUS(!memcmp(data+16, mem + second, 16));
            } else CHECK_BUS(mem[first+0xfff] == 0x56 && mem[second] == 0x78);
        } else {
            memcpy(mem + first + 0xff0, data, 16);
            memcpy(mem + second, data+16, 16);
            memset(got, 0, sizeof got);
            if (!path) meml_reads(0x6fff0, got, 32);
            else if (path == 1) memr_reads(0x6f00, 0xff0, got, 32);
            else CHECK_BUS(memr_read16(0x6f00, 0xfff) == (data[15] | (data[16] << 8)));
            if (path < 2) CHECK_BUS(!memcmp(got, data, 32));
        }
        CHECK_BUS(mem[first+0xfef] == 0xee && mem[second+16] == 0xee);
        CHECK_BUS(memp_read32(base) == 0x19027);
        CHECK_BUS(memp_read32(pte) == (first | want));
        CHECK_BUS(memp_read32(pte+4) == (second | want));
    }
    CPU_STAT_PAGING = old_pg;
    CPU_STAT_PDE_BASE = old_dir;
    memp_write32(base, saved[0]);
    memp_write32(pte, saved[1]);
    memp_write32(pte+4, saved[2]);
    memcpy(mem + first + 0xfef, a, 17);
    memcpy(mem + second, b, 17);
    return 1;
}
#else
#define check_bus check_bus_i286
#define OPEN_MASK 0x00ffffffu
#endif

static int check_text_bus(void)
{
    const UINT32 starts[] = {0x9ffe0, 0xa0123, 0xa1fe1, 0xa2101, 0xa3fc0, 0xa3fe0, 0xa3ff0};
    const _GDCS old = gdcs;
    const SINT32 clock = CPU_REMCLOCK;
    UINT8 dirty[0x1000], expected[0x1000], data[64], prev[64], want[64];
    memcpy(dirty, tramupdate, sizeof dirty);
    for (unsigned i = 0; i < sizeof data; ++i) data[i] = (UINT8)(i*7+1);
    for (int access = 0; access <= 1; ++access)
    for (unsigned k = 0; k < sizeof starts / sizeof starts[0]; ++k) {
        const UINT32 start = starts[k];
        const UINT length = start == 0xa3fe0 ? 29 : start == 0xa3ff0 ? 16 : 64;
        gdcs.msw_accessable = access;
        memcpy(prev, mem + start, length);
        memset(mem + start, 0x73, length);
        memset(tramupdate, 0, sizeof dirty);
        gdcs.textdisp = 0;
        for (UINT j = 0; j < length; ++j) memp_write8(start+j, data[j]);
        const UINT8 text = gdcs.textdisp;
        memcpy(expected, tramupdate, sizeof expected);
        memcpy(want, mem + start, length);
        CHECK_BUS(text != 0);
        if (start == 0xa3fe0)
            CHECK_BUS(want[1] == 0x73 && want[2] == (access ? data[2] : 0x73));
        memset(mem + start, 0x73, length);
        memset(tramupdate, 0, sizeof dirty);
        gdcs.textdisp = 0;
        memp_writes(start, data, length);
        CHECK_BUS(!memcmp(mem + start, want, length));
        CHECK_BUS(gdcs.textdisp == text && !memcmp(expected, tramupdate, sizeof expected));
        memcpy(mem + start, prev, length);
    }
    memcpy(tramupdate, dirty, sizeof dirty);
    gdcs = old;
    CPU_REMCLOCK = clock;
    return 1;
}

static int check_banks(void)
{
    /* The four guest EMS slots have different, deliberately unordered
     * backings. Never let a transfer borrow bytes from a neighbour. */
    static UINT8 banks[4][0x4000];
    UINT8 *saved[4], from[64], readback[64];
    const int order[] = {2, 0, 3, 1};
    for (int j = 0; j < 4; ++j) {
        saved[j] = CPU_EMSPTR[j];
        CPU_EMSPTR[j] = banks[order[j]];
    }
    for (int i = 0; i < 64; ++i) from[i] = (UINT8)(i+3);
    for (int j = 1; j < 4; ++j)
    for (int i = 1; i < 64; ++i) {
        const UINT32 addr = 0xc0000 + j * 0x4000 - i;
        memset(banks, 0, sizeof banks);
        memp_writes(addr, from, 64);
        CHECK_BUS(!memcmp(banks[order[j-1]]+0x4000-i, from, i));
        CHECK_BUS(!memcmp(banks[order[j]], from+i, 64-i));
        memp_reads(addr, readback, 64);
        CHECK_BUS(!memcmp(from, readback, 64));
        if (i < 4) {
            memp_write32(addr, 0xabcd1234u);
            CHECK_BUS(memp_read32(addr) == 0xabcd1234u);
            CHECK_BUS(memp_read16(addr+1) == 0xcd12);
            CHECK_BUS(banks[order[j]][3-i] == 0xab);
        }
    }
    for (int j = 0; j < 4; ++j) CPU_EMSPTR[j] = saved[j];
    return 1;
}

static int check_wrap(void)
{
    UINT8 lo[64], hi[64], tail[64], data[64], result[64];
    memcpy(lo, mem + 0x30000, 64);
    memcpy(hi, mem + 0x100000, 64);
    memcpy(tail, mem + 0x3ffc0, 64);
    for (int i = 0; i < 64; ++i) data[i] = (UINT8)(i*23+5);
    for (int n = 1; n < 64; ++n) {
        memr_writes(0x3000, 0x10000-n, data, sizeof data);
        CHECK_BUS(!memcmp(mem+0x40000-n, data, n) && !memcmp(mem+0x30000, data+n, 64-n));
        memr_reads(0x3000, 0x10000-n, result, sizeof data);
        CHECK_BUS(!memcmp(data, result, 64));
    }
    memcpy(mem + 0x30000, lo, 64);
    memcpy(mem + 0x3ffc0, tail, 64);
    memcpy(lo, mem, 64);
    for (int open = 0; open <= 1; ++open) {
        CPU_ADRSMASK = open ? OPEN_MASK : 0xfffff;
        memset(mem, 0xbb, 64);
        memset(mem + 0x100000, 0xaa, 64);
        memr_writes(0xffff, 0x10, data, 64);
        CHECK_BUS(!memcmp(mem+(open ? 0x100000 : 0), data, 64));
        for (int i = 0; i < 64; ++i)
            CHECK_BUS(mem[(open ? 0 : 0x100000)+i] == (open ? 0xbb : 0xaa));
        memr_reads(0xffff, 0x10, result, 64);
        CHECK_BUS(!memcmp(data, result, 64));
    }
    memcpy(mem, lo, 64);
    memcpy(mem + 0x100000, hi, 64);
    return 1;
}

__attribute__((visibility("default"))) int check_bus(void)
{
    const UINT32 mask = CPU_ADRSMASK;
    const int enabled = np2clvga.enabled;
    np2clvga.enabled = 0;
    CPU_ADRSMASK = OPEN_MASK;
#ifdef CPUCORE_IA32
    const int paging = CPU_STAT_PAGING;
    CPU_STAT_PAGING = 0;
    CHECK_BUS(check_bios_pages());
#endif
    CHECK_BUS(check_text_bus());
    CHECK_BUS(check_banks());
    CHECK_BUS(check_wrap());
#ifdef CPUCORE_IA32
    CPU_STAT_PAGING = paging;
#endif
    CPU_ADRSMASK = mask;
    np2clvga.enabled = enabled;
    return 1;
}
