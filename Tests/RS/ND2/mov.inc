/* Appended only to the temporary RS engine. The reference fetches the
 * original instruction through the bus, including prefixes and ModR/M.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#define MOV_CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: MOV case %u: %s\n", __FILE__, __LINE__, trial, #x); return 0; \
} } while (0)

enum { MOV_RAM = 0x60000, MOV_IP = 0x1800, MOV_SIZE = 0x9000 };

static void mov_setup(bool pm)
{
    rs_boost.shift = dmac.working = 0;
    CPU_TRAP = CPU_STAT_BP = CPU_STAT_BP_EVENT = 0;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_USER_MODE = CPU_STAT_CPL = CPU_STAT_WP = CPU_STAT_PAGING = 0;
    CPU_STAT_PM = CPU_STAT_SS32 = pm;
    CPU_ADRSMASK = CPU_EIPMASK = UINT32_MAX;
    CPU_STATSAVE.cpu_inst_default.as_32 = CPU_STATSAVE.cpu_inst_default.op_32 = pm;
    CPU_STATSAVE.cpu_inst_default.seg_base = RS_DS;
    i386cpuid.cpu_family = RS_FAMILY;
    i386cpuid.cpu_model = RS_MODEL;
    i386cpuid.cpu_stepping = RS_STEPPING;
    for (unsigned i = RS_CS; i <= RS_FS; ++i) {
        descriptor_t *d = &CPU_STAT_SREG(i);
        memset(d, 0, sizeof(*d));
        d->s = d->valid = d->p = d->u.seg.wr = 1;
        d->d = pm;
        d->u.seg.c = i == RS_CS;
        d->u.seg.segbase = MOV_RAM + (i == RS_FS ? 0x4000 : 0);
        d->u.seg.limit = pm ? UINT32_MAX : UINT16_MAX;
        d->flag = CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE;
        if (pm) d->flag |= CPU_DESC_FLAG_WHOLEADR;
    }
    CPU_EIP = CPU_PREV_EIP = MOV_IP;
    CPU_BASECLOCK = CPU_REMCLOCK = 1000;
    tlb_flush_all();
}

// Step through the same cached MOV after changing the physical page.
// Edits to the trailing JMP must also invalidate the decode. Bytes
// beyond it, including all of a vector's unused lanes, must not.
static int mov_fetch_window(uint32_t end, uint32_t tail, uint32_t pte)
{
    unsigned trial = 0;
    uint8_t code[] = {0xb8,0,0,0,0,0xeb,0}; // MOV EAX,imm32 or MOV ECX,imm32, JMP
    const uint32_t page = tail & ~4095u;
    for (unsigned room = sizeof code; room <= 64; ++room) {
        uint32_t pc = end + 1 - room;
        for (unsigned i = 0; i < 64; ++i, ++trial) {
            unsigned delta = (i & 1) * 4096;
            uint8_t *p = mem + tail + 1 + delta - room;
            if (i % 4 == 0) code[0] ^= 1;
            if (i % 4 == 2) ++code[1 + ((i >> 2) & 3)];
            if (i % 4 == 3) ++code[6];
            memcpy(p, code, sizeof code);
            memset(p + sizeof code, i, room - sizeof code);
            memp_write32(pte, (page + delta) | 7);
            tlb_flush_page(pc);
            if (i & 2) MOV_CHECK(laddr2paddr(pc, CPU_PAGE_READ_CODE | CPU_PAGE_USER_MODE)
                                 == tail + 1 + delta - room);
            CPU_EIP = CPU_PREV_EIP = pc;
            CPU_BASECLOCK = CPU_REMCLOCK = 1;
            CPU_EAX = CPU_ECX = UINT32_MAX;
            uint64_t before = rs_runtime.decoded;
            MOV_CHECK(execute_block(true) == RS_NO_SHADOW);
            uint32_t value;
            memcpy(&value, code + 1, 4);
            MOV_CHECK(CPU_EAX == (code[0] == 0xb8 ? value : UINT32_MAX));
            MOV_CHECK(CPU_ECX == (code[0] == 0xb9 ? value : UINT32_MAX));
            MOV_CHECK(CPU_EIP == pc + 5 && CPU_PREV_EIP == pc && !CPU_REMCLOCK);
            MOV_CHECK(rs_runtime.decoded == before + (i % 4 != 1));
            const RSBlock *b = rs_slot(pc);
            MOV_CHECK(b->tag == pc && b->size == sizeof code && !memcmp(b->original, code, sizeof code));
        }
    }
    memp_write32(pte, page | 7);
    tlb_flush_all();
    printf("RS fetch: %u remaps, whole-block edits and ignored tails OK\n", trial);
    return 1;
}

// A JIT link can end before the final instruction on a code page.
// Enter on the preceding MOV, on the last byte directly with a cold
// ITLB, or by stepping through warmed code. The next PTE is valid so
// that an unintended fetch is observable through its accessed bit.
static int mov_page_end(void)
{
    enum { IP = 0x00406fff, SP = 0x00408100, DIR = 0x60000, TABLE = 0x61000,
           TAIL = 0x62fff, NEXT = 0x65000, STACK = 0x64100 };
    unsigned trial = 0;
    mov_setup(true);
    rs_issue_select(true);
    MOV_CHECK(rs_issue);
    CPU_STAT_PAGING = 1;
    CPU_STAT_CPL = 3;
    CPU_STAT_USER_MODE = CPU_PAGE_USER_MODE;
    for (unsigned i = RS_CS; i <= RS_DS; ++i) CPU_STAT_SREG(i).u.seg.segbase = 0;
    CPU_CR3 = CPU_STAT_PDE_BASE = DIR;
    memset(mem + DIR, 0, 0x6000);
    memp_write32(DIR + 4, TABLE | 7);
    memp_write32(TABLE + 24, (TAIL & ~4095u) | 7);
    memp_write32(TABLE + 32, (STACK & ~4095u) | 7);
    memp_write32(TABLE + 28, NEXT | 7);
    MOV_CHECK(mov_fetch_window(IP, TAIL, TABLE + 24));
    MOV_CHECK(memp_read32(TABLE + 28) == (NEXT | 7));
    memp_write32(STACK, 0x4832da10u);
    mem[TAIL - 2] = 0x8b;
    mem[TAIL - 1] = 0xf2; // MOV ESI,EDX
    mem[TAIL] = 0x5e;     // POP ESI
    mem[NEXT] = 0x5e;
    for (; trial < 96; ++trial) {
        unsigned route = trial % 3;
        memp_write32(TABLE + 28, NEXT | 7);
        tlb_flush_all();
        CPU_EIP = CPU_PREV_EIP = IP - (route == 0 ? 2 : 0);
        CPU_ESP = SP;
        CPU_ESI = 0xbffe0042u;
        CPU_EDX = 0x12345678;
        CPU_BASECLOCK = CPU_REMCLOCK = route == 0 ? 2 : 1;
        MOV_CHECK(laddr2paddr(SP, CPU_PAGE_READ_DATA | CPU_PAGE_USER_MODE) == STACK);
        if (route == 2) MOV_CHECK(laddr2paddr(IP, CPU_PAGE_READ_CODE | CPU_PAGE_USER_MODE) == TAIL);
        MOV_CHECK(execute_block(route == 2) == RS_NO_SHADOW);
        if (route == 0 && CPU_EIP == IP) {
            MOV_CHECK(CPU_REMCLOCK == 1);
            MOV_CHECK(execute_block(false) == RS_NO_SHADOW);
        }
        MOV_CHECK(CPU_EIP == IP + 1 && CPU_PREV_EIP == IP && CPU_REMCLOCK == 0);
        MOV_CHECK(CPU_ESI == 0x4832da10u && CPU_ESP == SP + 4);
        MOV_CHECK(memp_read32(TABLE + 28) == (NEXT | 7));
    }

    // The same byte can change into a prefix. Only then must the next
    // page be fetched. The 16-bit POP preserves the upper half of ESI.
    mem[TAIL] = 0x66;
    CPU_EIP = CPU_PREV_EIP = IP;
    CPU_ESI = 0xbffe0042u;
    CPU_ESP = SP;
    CPU_BASECLOCK = CPU_REMCLOCK = 100;
    MOV_CHECK(execute_block(true) == RS_NO_SHADOW);
    MOV_CHECK(CPU_EIP == IP + 2 && CPU_PREV_EIP == IP && CPU_REMCLOCK < 100);
    MOV_CHECK(CPU_ESI == 0xbffeda10u && CPU_ESP == SP + 2);
    MOV_CHECK(memp_read32(TABLE + 28) & 0x20);
    rs_issue_select(false);
    tlb_flush_all();
    puts("RS issue timing: page-final POP and split prefix OK");
    return 1;
}

static int mov_compare(unsigned trial, unsigned len)
{
    uint8_t *ram = mem + MOV_RAM, *code = ram + MOV_IP;
    static uint8_t input[MOV_SIZE], expected[MOV_SIZE];
    RSOp op;
    MOV_CHECK(rs_decode(&op, code, len, rs_defaults()) == len && op.kind == RS_MOV);
    const I386STAT initial = CPU_STATSAVE;
    memcpy(input, ram, MOV_SIZE);
    MOV_CHECK(rs_boundary(true, -1) == RS_NO_SHADOW);
    uint32_t gpr[8];
    for (unsigned i = 0; i < 8; ++i) gpr[i] = CPU_REGS_DWORD(i);
    const int clocks = CPU_BASECLOCK - CPU_REMCLOCK;
    MOV_CHECK(CPU_EIP == MOV_IP + len && clocks == op.cycles);
    const uint32_t flags = CPU_EFLAG, ov = CPU_OV;
    memcpy(expected, ram, MOV_SIZE);
    CPU_STATSAVE = initial;
    CPU_BASECLOCK = CPU_REMCLOCK = 1000;
    memcpy(ram, input, MOV_SIZE);
    RSRun run = {MOV_IP, 0, {CPU_FLAGL, CPU_OV}, 0};
    MOV_CHECK(scalar(&run, &op, MOV_IP + len, code, len) == MORE);
    MOV_CHECK(run.pc == MOV_IP + len && !run.cycles && CPU_REMCLOCK == 1000);
    MOV_CHECK(CPU_EFLAG == flags && run.f.low == (flags & 255) && run.f.ov == ov);
    for (unsigned i = 0; i < 8; ++i) MOV_CHECK(CPU_REGS_DWORD(i) == gpr[i]);
    MOV_CHECK(!memcmp(expected, ram, MOV_SIZE));
    return 1;
}

static int mov_guards(unsigned trial)
{
    mov_setup(true);
    uint8_t *code = mem + MOV_RAM + MOV_IP;
    const I386STAT initial = CPU_STATSAVE;
    for (unsigned w = 1; w <= 4; w *= 2) {
        // Overwrite a byte or word of the *following* MOV immediate.
        // A cached fallthrough would still load the previous value.
        CPU_STATSAVE = initial;
        uint8_t *p = code;
        if (w == 2) *p++ = 0x66;
        *p++ = w == 1 ? 0x88 : 0x89;
        *p++ = 5;
        unsigned len = (unsigned)(p - code) + 4;
        uint32_t address = MOV_IP + len + 1;
        memcpy(p, &address, 4);
        p[4] = 0xbb;  // MOV EBX, immediate 32
        memset(p + 5, 0, 4);
        p[9] = 0xeb;
        p[10] = 0;
        CPU_EAX = 0x812345fe;
        CPU_EBX = UINT32_MAX;
        CPU_BASECLOCK = CPU_REMCLOCK = 1000;
        MOV_CHECK(execute_block(false) == RS_NO_SHADOW);
        MOV_CHECK(CPU_EIP == MOV_IP + len && CPU_EBX == UINT32_MAX);
        MOV_CHECK(execute_block(true) == RS_NO_SHADOW);
        MOV_CHECK(CPU_EIP == MOV_IP + len + 5 && CPU_EBX == (CPU_EAX & rs_mask(w)));

        for (unsigned write = 0; write < 2; ++write) {
            for (unsigned fault = 0; fault < 4; ++fault) {
                if (fault == 3 && w == 1 && !write) continue;
                CPU_STATSAVE = initial;
                uint8_t *q = code;
                if (w == 2) *q++ = 0x66;
                *q++ = 0xa0 + 2 * write + (w != 1);
                address = fault < 3 ? 0x4103 : w == 1 ? 0x4457 : 0x4fff;
                memcpy(q, &address, 4);
                descriptor_t *ds = &CPU_STAT_SREG(RS_DS);
                if (!fault) ds->valid = 0;
                if (fault == 1) ds->flag &= ~(write ? CPU_DESC_FLAG_WRITABLE : CPU_DESC_FLAG_READABLE);
                if (fault == 2) {
                    ds->flag &= ~CPU_DESC_FLAG_WHOLEADR;
                    ds->u.seg.limit = address + w - 2;
                }
                RSOp op;
                unsigned n = (unsigned)(q + 4 - code);
                MOV_CHECK(rs_decode(&op, code, n, rs_defaults()) == n && op.kind == RS_MOV);
                uint32_t eax = CPU_EAX, before;
                memcpy(&before, mem + MOV_RAM + address, 4);
                RSRun run = {MOV_IP, 7, {0x47, 1}, 0};
                MOV_CHECK(scalar(&run, &op, MOV_IP + n, code, n) == ASSIST);
                MOV_CHECK(run.pc == MOV_IP && run.cycles == 7 && run.f.low == 0x47 && run.f.ov == 1);
                MOV_CHECK(eax == CPU_EAX && !memcmp(&before, mem + MOV_RAM + address, 4));
            }
        }
    }
    return 1;
}

// Windows 2000 enables large pages, then toggles PGE to invalidate
// global translations. A warning for each change blocks the Mac UI.
static int mov_cr4_diagnostics(void)
{
    extern UINT32 np2a_msgbox_count;
    static const struct { unsigned bits; bool legacy, warn; } cases[] = {
        {0x010, false, false}, {0x090, false, false}, {0x290, false, false},
        {0x690, false, false}, {0x610, false, false}, {0x690, false, false},
        {CPU_CR4_PGE, false, false}, {CPU_CR4_PSE | CPU_CR4_PAE, false, true},
        {CPU_CR4_PSE, true, true}, {CPU_CR4_PGE, true, true},
    };
    __typeof__(i386cpuid) identity = i386cpuid;
    mov_setup(true);
    i386cpuid.cpu_feature = CPU_FEATURE_FXSR | CPU_FEATURE_SSE;
    const uint8_t code[] = {0x0f, 0x22, 0xe0}; // MOV CR4,EAX
    memcpy(mem + MOV_RAM + MOV_IP, code, sizeof code);
    for (unsigned trial = 0; trial < sizeof cases / sizeof cases[0]; ++trial) {
        if (cases[trial].legacy) {
            i386cpuid.cpu_family = CPU_PENTIUM_FAMILY;
            i386cpuid.cpu_model = CPU_PENTIUM_MODEL;
            i386cpuid.cpu_feature = 0;
        }
        CPU_EIP = CPU_PREV_EIP = MOV_IP;
        CPU_EAX = cases[trial].bits;
        UINT32 before = np2a_msgbox_count;
        MOV_CHECK(rs_boundary(true, -1) == RS_NO_SHADOW);
        MOV_CHECK(CPU_EIP == MOV_IP + sizeof code && CPU_CR4 == cases[trial].bits);
        MOV_CHECK(np2a_msgbox_count - before == cases[trial].warn);
    }
    i386cpuid = identity;
    CPU_CR4 = 0;
    tlb_flush_all();
    puts("RS CR4: Windows paging writes, unsupported bits and legacy warnings OK");
    return 1;
}

__attribute__((visibility("default"))) int rs_mov_check(void)
{
    unsigned trial = 0;
    uint8_t *ram = mem + MOV_RAM, *code = ram + MOV_IP;
    for (unsigned i = 0; i < MOV_SIZE; ++i) ram[i] = (uint8_t)(i * 31 + (i >> 4));
    for (unsigned pm = 0; pm < 2; ++pm) {
        mov_setup(pm);
        const I386STAT initial = CPU_STATSAVE;
        for (unsigned w = 1; w <= 4; w *= 2) {
            for (unsigned reg = 0; reg < 8; ++reg) {
                for (unsigned kind = 0; kind < 32; ++kind) {
                    CPU_STATSAVE = initial;
                    CPU_REMCLOCK = CPU_BASECLOCK = 1000;
                    ++trial;
                    CPU_EFLAG = 2 | (trial * 97 & 0xd5);
                    CPU_OV = trial & 1 ? 0x80000000u : 0;
                    for (unsigned i = 0; i < 8; ++i)
                        CPU_REGS_DWORD(i) = 0x8941ff07u * (trial + i * 17);
                    uint8_t *p = code;
                    if (w != 1 && (w == 4) != pm) *p++ = 0x66;
                    const uint32_t imm = 0x8fe07141u * trial;
                    if (kind < 16) {
                        *p++ = 0x88 + (kind >= 8 ? 2 : 0) + (w != 1);
                        *p++ = 0xc0 | (reg << 3) | (kind & 7);
                    } else if (kind == 16) {
                        *p++ = 0xb0 + 8 * (w != 1) + reg;
                        memcpy(p, &imm, w);
                        p += w;
                    } else {
                        unsigned form = (kind - 17) / 3;
                        bool wide = (kind - 17) % 3 != 0;
                        bool fs = (kind - 17) % 3 == 2;
                        if (fs) *p++ = 0x64;
                        if (wide != pm) *p++ = 0x67;
                        uint32_t at = 0x4101 + 11 * reg;
                        if (form >= 3) {
                            *p++ = 0xa0 + 2 * (form == 4) + (w != 1);
                        } else {
                            *p++ = (form == 2 ? 0xc6 : form == 1 ? 0x8a : 0x88) + (w != 1);
                            unsigned field = form == 2 ? 0 : reg << 3;
                            if (fs) {
                                *p++ = field | 4;
                                *p++ = 0x8d; // ECX * 4 plus displacement, no base
                                at -= 4 * CPU_ECX;
                            } else *p++ = field | (wide ? 5 : 6);
                        }
                        memcpy(p, &at, wide ? 4 : 2);
                        p += wide ? 4 : 2;
                        if (form == 2) {
                            memcpy(p, &imm, w);
                            p += w;
                        }
                    }
                    if (!mov_compare(trial, (unsigned)(p - code))) return 0;
                }
            }
        }
    }
    if (!mov_guards(trial) || !mov_page_end() || !mov_cr4_diagnostics()) return 0;
    printf("RS MOV: %u bus comparisons, access guards and self-modifying code OK\n", trial);
    return 1;
}

#undef MOV_CHECK
