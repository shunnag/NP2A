/* Appended only to the disposable mp.c test build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(__aarch64__)
extern uint8_t *rs_pixel_fixture(unsigned);
extern int rs_pixel_changed(void);
extern unsigned rs_reference_pixels;
#define PAIR_CHECK(e) do { if (!(e)) { fprintf(stderr, "Xe10 scheduler %d: %s\n", __LINE__, #e); return 0; } } while (0)

// Exercise every bit of the exact CPU prefix. The first excluded byte
// belongs to other state and must not change the result of the check.
static int verify_idle_checks(void)
{
    I386STAT cpu;
    IdleCheck proof;
    memset(&cpu, 0xa5, sizeof(cpu));
    memset(proof.input, 0xa5, sizeof(proof.input));
    PAIR_CHECK(same_idle_input(&proof, &cpu));
    for (unsigned i = 0; i < IDLE_STATE; ++i) {
        for (unsigned bit = 0; bit < 8; ++bit) {
            proof.input[i] ^= (uint8_t)(1u << bit);
            PAIR_CHECK(!same_idle_input(&proof, &cpu));
            proof.input[i] ^= (uint8_t)(1u << bit);
        }
    }
    _Static_assert(IDLE_STATE < sizeof(cpu), "check the first excluded byte");
    ((uint8_t *)&cpu)[IDLE_STATE] ^= 0xff;
    PAIR_CHECK(same_idle_input(&proof, &cpu));

    // Copy the complete register bank including the FPU. Leave the
    // model, memory banks and board clocks belonging to the destination.
    I386STAT dst;
    memset(&dst, 0x3c, sizeof(dst));
    for (unsigned i = 0; i < sizeof(cpu); ++i) ((uint8_t *)&cpu)[i] = (uint8_t)(i * 43 + 1);
    switch_registers(&dst, &cpu);
    PAIR_CHECK(!memcmp(&dst, &cpu, offsetof(I386STAT, cpu_type)));
    for (unsigned i = offsetof(I386STAT, cpu_type); i < sizeof(dst); ++i)
        PAIR_CHECK(((const uint8_t *)&dst)[i] == 0x3c);

    // End both spans immediately at the allocation boundary so ASan
    // detects even a one-byte overread. Vary both starting alignments.
    unsigned changed = 0;
    for (unsigned n = 1; n <= sizeof(proof.bytes); ++n) {
        for (unsigned offset = 0; offset < 16; ++offset) {
            uint8_t *x = malloc(n + offset), *y = malloc(n + 15 - offset);
            PAIR_CHECK(x && y);
            uint8_t *a = x + offset, *b = y + (15 - offset);
            memset(a, 0x5a, n);
            memset(b, 0x5a, n);
            PAIR_CHECK(same_idle_bytes(a, b, n));
            for (unsigned i = 0; i < n; ++i) {
                b[i] ^= 0x40;
                PAIR_CHECK(!same_idle_bytes(a, b, n));
                b[i] ^= 0x40;
                ++changed;
            }
            free(x);
            free(y);
        }
    }
    printf("Idle: %u register bits and %u byte changes detected\n", (unsigned)IDLE_STATE * 8, changed);
    return 1;
}

// Use the real dispatcher, idle probe, page tables and LAPIC countdown.
// The BSP loops through CLI, repeated identity loads, STI and its shadow.
// No fabricated idle certificate or binding to a Windows address.
int rs_pixel_pair_test(uint32_t ip, uint32_t ram, uint32_t vram, uint32_t alias, unsigned tail)
{
    PAIR_CHECK(verify_idle_checks());
    const I386STAT copy = CPU_STATSAVE;
    const __typeof__(g_nevent) events = g_nevent;
    const RSRuntime runtime = rs_runtime;
    const bool previous_apic = rs_apic_active;
    const unsigned previous_count = rs_mp_count;
    const unsigned multiple = pccore.maxmultiple;
    const uint32_t entry = ip + 512;
    uint8_t *p = mem + 0x62000 + 512;
    *p++ = 0xfa;
    for (unsigned j = 0; j < 14; ++j) { *p++ = 0x8b; *p++ = 0x06; }
    *p++ = 0xfb;
    *p++ = 0x90;
    *p++ = 0x74;
    *p = (uint8_t)-33;
    // An independent branch before the first load exercises entry in
    // the middle of an AP slice in addition to pre-existing time debt.
    mem[0x62000 + 96] = 0x74;
    mem[0x62000 + 97] = (uint8_t)-98;
    rs_mp_count = 2;
    rs_apic_active = true;
    idle_enabled = rs_runtime.jit = true;
    rs_runtime.vm = false;
    rs_runtime.mode = RS_AUTO;
    previous_mask = UINT32_MAX;
    pccore.maxmultiple = pccore.multiple;
    PAIR_CHECK(rs_fabric_init(&bus, 2));
    for (unsigned j = 0; j < 2; ++j) {
        bus.cpu[j].state = RS_ONLINE;
        bus.cpu[j].svr |= RS_SW_ENABLE;
        bus.cpu[j].lvt[3] = RS_MASKED;
        bus.cpu[j].divider = 11; // divide by one
    }
    // Warm the second processor's private translations, then return to
    // the original BSP TLB. Never copy pointers from one CPU to another.
    rs_mp_id = 1;
    rs_mp_tlb_select();
    tlb_flush_all();
    PAIR_CHECK(laddr2paddr(ip, CPU_PAGE_READ_CODE) == 0x62000);
    PAIR_CHECK(laddr2paddr(ram, CPU_PAGE_READ_DATA) == 0x63000);
    PAIR_CHECK(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == 0xf0000000);
    save(1);
    rs_mp_id = 0;
    rs_mp_tlb_select();

    CPU_EIP = entry + 31;
    CPU_PREV_EIP = CPU_EIP - 1;
    memcpy(&CPU_EAX, mem + 0x63010, 4);
    CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
    ia32();
    PAIR_CHECK(CPU_EIP == entry + 31 && CPU_PREV_EIP == CPU_EIP - 1 && !CPU_REMCLOCK);
    const int32_t ticks = CPU_BASECLOCK;
    PAIR_CHECK(ticks > 21 && ticks < QUANTUM);
    CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
    memset(checks, 0, sizeof(checks));
    PAIR_CHECK(!idle_period(&CPU_STATSAVE, 0, 0, QUANTUM, true));
    PAIR_CHECK(checks[0].pending == ticks && checks[0].count >= 2);
    ia32();
    retire_idle(0, CPU_BASECLOCK - CPU_REMCLOCK);
    PAIR_CHECK(idle_period(&CPU_STATSAVE, 0, 0, QUANTUM, false) == ticks);
    save(0);
    const I386STAT idle = CPU_STATSAVE;
    const RSFabric initial = bus;
    g_nevent.waitevents = 0;
    g_nevent.readyevents = 1;
    g_nevent.level[0] = 0;
    g_nevent.item[0].clock = 8192;
    {
        // The optional idle policy changes interleaving, never the
        // per-period charge. Test both directions and both privilege
        // levels with debt, a pending interrupt and a near deadline.
        const Processor original = slot[1];
        const unsigned limit = idle_quantum;
        const int32_t base = CPU_BASECLOCK;
        idle_quantum = 10 * ticks;
        CPU_BASECLOCK = 12 * ticks;
        for (unsigned peer = 0; peer < 2; ++peer) {
            I386STAT *cpu = peer ? &slot[peer].state : &CPU_STATSAVE;
            CPU_STAT *s = &cpu->cpu_stat;
            cpu->cpu_regs.eflags.d = I_FLAG | 2;
            for (unsigned user = 0; user <= 1; ++user) {
                s->user_mode = user;
                PAIR_CHECK(idle_dispatch(peer, ticks, 0) == 10);
                PAIR_CHECK(idle_dispatch(peer, ticks, 1) == 9);
                for (unsigned id = 0; id < 2; ++id) {
                    bus.cpu[id].current = 3 * ticks;
                    PAIR_CHECK(idle_dispatch(peer, ticks, 0) == 3);
                    PAIR_CHECK(idle_dispatch(peer, ticks, 1) == 2);
                    PAIR_CHECK(idle_dispatch(peer, ticks, ticks + 1) == 1);
                    bus = initial;
                }
                bus.cpu[peer].nmi = 1;
                PAIR_CHECK(idle_dispatch(peer, ticks, 0) == 1);
                bus = initial;
#define BLOCK_GROUP(field, value) do { \
    __typeof__(field) old = (field); (field) = (value); \
    PAIR_CHECK(idle_dispatch(peer, ticks, 0) == 1); (field) = old; \
} while (0)
                BLOCK_GROUP(cpu->cpu_regs.eflags.d, 2);
                BLOCK_GROUP(cpu->cpu_regs.eflags.d, I_FLAG | T_FLAG);
                BLOCK_GROUP(cpu->cpu_regs.eflags.d, I_FLAG | RF_FLAG);
                BLOCK_GROUP(s->hlt, 1);
                BLOCK_GROUP(s->vm86, 1);
                BLOCK_GROUP(s->trap, 1);
                BLOCK_GROUP(s->paging, 0);
                BLOCK_GROUP(s->protected_mode, 0);
                BLOCK_GROUP(s->resetreq, 1);
                BLOCK_GROUP(g_nevent.waitevents, 1);
                BLOCK_GROUP(idle_quantum, 0);
#undef BLOCK_GROUP
            }
        }
        CPU_STATSAVE = idle;
        slot[1] = original;
        CPU_BASECLOCK = base;
        idle_quantum = limit;
    }
    {
        // Both CPUs actually halted. HLT may have left one tick of debt
        // on either side. Preserve it until the ordinary wakeup path.
        const Processor original = slot[1];
        int32_t base = CPU_BASECLOCK, rem = CPU_REMCLOCK;
        CPU_STAT_HLT = slot[1].state.cpu_stat.hlt = 1;
        CPU_PREV_EIP = CPU_EIP; // HLT parks at F4, outside the STI shadow.
        slot[1].state.cpu_regs.eflags.d |= I_FLAG;
        for (unsigned id = 0; id < 2; ++id) {
            for (unsigned debt = 0; debt < 2; ++debt) {
                bus = initial;
                slot[1].ahead = 1 - debt;
                bus.cpu[id].current = 5 * QUANTUM + 1;
                CPU_BASECLOCK = 9 * QUANTUM + 3;
                CPU_REMCLOCK = CPU_BASECLOCK - debt;
                rs_mp_limit();
                PAIR_CHECK(CPU_BASECLOCK == 5 * QUANTUM &&
                           CPU_REMCLOCK == CPU_BASECLOCK - (int32_t)debt);
                PAIR_CHECK(slot[1].ahead == (int32_t)(1 - debt));
                bus.cpu[id].current = 12 * QUANTUM;
                CPU_BASECLOCK = CPU_REMCLOCK = 3 * QUANTUM + 1;
                PAIR_CHECK(halted_window() && CPU_BASECLOCK == 3 * QUANTUM);
#define BLOCK_HALT(field, value) do { \
    __typeof__(field) old = (field); (field) = (value); \
    PAIR_CHECK(!halted_window() && CPU_BASECLOCK == 3 * QUANTUM && \
               CPU_REMCLOCK == CPU_BASECLOCK); (field) = old; \
} while (0)
                BLOCK_HALT(bus.cpu[id].current, 0);
                BLOCK_HALT(bus.cpu[id].current, 2 * QUANTUM - 1);
                BLOCK_HALT(bus.cpu[id].nmi, 1);
                BLOCK_HALT(bus.cpu[id].irr[3], 1);
                BLOCK_HALT(bus.cpu[id].state, RS_STARTING);
                BLOCK_HALT(slot[1].state.cpu_stat.hlt, 0);
                BLOCK_HALT(CPU_STAT_HLT, 0);
                BLOCK_HALT(dmac.working, 1);
                BLOCK_HALT(idle_enabled, false);
                BLOCK_HALT(g_nevent.waitevents, 1);
#undef BLOCK_HALT
            }
        }
        CPU_STATSAVE = idle;
        CPU_BASECLOCK = base;
        CPU_REMCLOCK = rem;
        bus = initial;
        slot[1] = original;
    }
    {
        // Prove the same loop independently on CPU 1. An optional slice
        // should limit one idle peer, not two aligned, verified periods.
        const Processor original = slot[1];
        const unsigned cap = idle_quantum;
        const uint64_t prior = rs_mp_slices;
        int32_t base = CPU_BASECLOCK, rem = CPU_REMCLOCK;
        slot[1].state = idle;
        slot[1].ahead = 0;
        restore(1);
        memset(&checks[1], 0, sizeof(checks[1]));
        CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
        PAIR_CHECK(!idle_period(&CPU_STATSAVE, 1, 0, QUANTUM, true));
        PAIR_CHECK(checks[1].pending == ticks);
        ia32();
        retire_idle(1, CPU_BASECLOCK - CPU_REMCLOCK);
        PAIR_CHECK(idle_period(&CPU_STATSAVE, 1, 0, QUANTUM, false) == ticks);
        save(1);
        restore(0);
        idle_quantum = 4 * ticks;
        const Processor proved = slot[1];
        // Compare the aggregate with the two original dispatches.
        // Cover every sub-period lead, every remainder and all three
        // deadline sources, including equality at the last clock.
        for (int32_t lead = 0; lead < ticks; ++lead) {
            for (int32_t tail = 0; tail < ticks; ++tail) {
                for (unsigned source = 0; source < 3; ++source) {
                    bus = initial;
                    int32_t limit = 11 * ticks + lead + tail;
                    int32_t board = limit + (source ? 7 * ticks : 0);
                    if (source) bus.cpu[source - 1].current = limit;
                    int32_t elapsed_ticks = 0, debt = lead;
                    unsigned dispatches = 0;
                    while (limit - elapsed_ticks >= ticks + debt) {
                        CPU_BASECLOCK = limit - elapsed_ticks;
                        int32_t bsp = debt + (int32_t)idle_dispatch(1, ticks, debt) * ticks;
                        CPU_BASECLOCK = bsp;
                        int32_t ap = (int32_t)idle_dispatch(0, ticks, 0) * ticks;
                        PAIR_CHECK(ap <= bsp && ap > 0 && ap <= limit - elapsed_ticks);
                        elapsed_ticks += ap;
                        debt = bsp - ap;
                        dispatches += (unsigned)(ap / ticks);
                    }
                    CPU_BASECLOCK = board;
                    CPU_REMCLOCK = board - lead;
                    uint64_t before = rs_mp_slices;
                    rs_mp_limit();
                    PAIR_CHECK(grouped && CPU_BASECLOCK == elapsed_ticks &&
                               CPU_REMCLOCK == -debt && debt == lead);
                    PAIR_CHECK(rs_mp_slices == before + dispatches && dispatches == 11);
                }
            }
        }
        for (unsigned i = 0; i < 7; ++i) {
            bus = initial;
            slot[1] = proved;
            CPU_BASECLOCK = CPU_REMCLOCK = 15 * ticks + 1;
            // An earlier event, either CPU's debt, a changed register,
            // or a changed byte must still be observed.
            if (i == 1) bus.cpu[1].current = 7 * ticks + 1;
            if (i == 2) slot[1].ahead = 1;
            if (i == 3) CPU_REMCLOCK--;
            if (i == 4) slot[1].state.cpu_regs.reg[0].d ^= 1;
            if (i == 5) CPU_REMCLOCK -= ticks;
            if (i == 6) mem[0x63010] ^= 1;
            rs_mp_limit();
            if (i == 6) mem[0x63010] ^= 1;
            PAIR_CHECK(grouped == (i < 2 || i == 3));
            if (i < 2) PAIR_CHECK(CPU_BASECLOCK == (i ? 7 : 15) * ticks && !CPU_REMCLOCK);
            if (i == 2 || i == 4) PAIR_CHECK(CPU_BASECLOCK == 4 * ticks && !CPU_REMCLOCK);
            if (i == 3) PAIR_CHECK(CPU_BASECLOCK == 15 * ticks && CPU_REMCLOCK == -1);
            if (i == 5) PAIR_CHECK(CPU_BASECLOCK == 4 * ticks && !CPU_REMCLOCK);
        }
        // Re-learn the invalidated BSP proof by retiring an actual period.
        CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
        memset(&checks[0], 0, sizeof(checks[0]));
        PAIR_CHECK(!idle_period(&CPU_STATSAVE, 0, 0, QUANTUM, true));
        ia32();
        retire_idle(0, CPU_BASECLOCK - CPU_REMCLOCK);
        PAIR_CHECK(idle_period(&CPU_STATSAVE, 0, 0, QUANTUM, false) == ticks);
        memset(&checks[1], 0, sizeof(checks[1]));
        CPU_BASECLOCK = base;
        CPU_REMCLOCK = rem;
        idle_quantum = cap;
        rs_mp_slices = prior;
        grouped = false;
        bus = initial;
        slot[1] = original;
    }
    {
        // A parked peer does not need the BSP's idle period. Its
        // timer, an existing wakeup and any debt must still be seen.
        const Processor original = slot[1];
        const uint64_t prior_slices = rs_mp_slices;
        slot[1].state.cpu_stat.hlt = 1;
        slot[1].state.cpu_regs.eflags.d |= I_FLAG;
        for (unsigned mode = 0; mode < 6; ++mode) {
            bus = initial;
            slot[1].ahead = mode == 1 ? 1 : 0;
            bus.cpu[1].current = 5 * ticks + 1;
            if (mode == 2) bus.cpu[1].nmi = 1;
            if (mode == 3) bus.cpu[1].state = RS_STARTING;
            if (mode == 4) bus.cpu[1].state = RS_WAIT_SIPI;
            if (mode == 5) bus.cpu[1].irr[3] = 1;
            CPU_REMCLOCK = CPU_BASECLOCK = 12 * ticks;
            grouped = false;
            advance_idle(0, ticks, 1);
            PAIR_CHECK(grouped == (mode == 0 || mode == 4));
            PAIR_CHECK(CPU_BASECLOCK == (mode == 0 ? 5 : mode == 4 ? 12 : 1) * ticks);
            PAIR_CHECK(!CPU_REMCLOCK && rs_mp_slices == prior_slices);
        }
        bus = initial;
        slot[1] = original;
    }
    grouped = false;
    pair.limit = 8192;
    pair.initial = pair.bsp_period = ticks;
    pair.extra_bsp = 0;
    restore(1);
    CPU_BASECLOCK = ticks;
    CPU_REMCLOCK = ticks - 3;
    uint8_t *pixels = rs_pixel_fixture(0);
    PAIR_CHECK(pixels);
    memset(pixels, 0x6d, 4096);
    uint8_t before[4096];
    memcpy(before, pixels, sizeof(before));
    uint32_t value = 0x76543210;
    unsigned excess = UINT32_MAX;
    const uint64_t slices = rs_mp_slices;
#define DENY(key, replacement) do { \
        __typeof__(key) old = (key); (key) = (replacement); \
        PAIR_CHECK(!rs_mp_pixel_copy(CPU_ESI, CPU_EDI, 100, 21, tail, &value, &excess)); \
        (key) = old; \
        PAIR_CHECK(CPU_BASECLOCK == ticks && CPU_REMCLOCK == ticks - 3 && !pair.extra_bsp); \
        PAIR_CHECK(!rs_pixel_changed() && rs_mp_slices == slices && value == 0x76543210 && excess == UINT32_MAX); \
        PAIR_CHECK(!memcmp(before, pixels, sizeof(before))); \
    } while (0)
    DENY(rs_mp_count, 4);
    DENY(rs_mp_id, 0);
    DENY(rs_apic_active, false);
    DENY(bus.cpu[0].nmi, 1);
    DENY(bus.cpu[1].nmi, 1);
    DENY(bus.cpu[0].irr[3], 1);
    DENY(bus.cpu[1].irr[3], 1);
    DENY(bus.cpu[0].svr, 0xff);
    DENY(bus.cpu[0].state, RS_STARTING);
    DENY(bus.cpu[1].state, RS_WAIT_SIPI);
    DENY(bus.cpu[0].current, 2 * ticks - 1);
    DENY(bus.cpu[1].current, ticks);
    DENY(grouped, true);
    DENY(g_nevent.waitevents, 1);
    DENY(g_nevent.readyevents, 0);
    DENY(g_nevent.item[0].clock, ticks);
    DENY(g_nevent.item[0].clock, 2 * ticks - 1);
    DENY(pair.limit, QUANTUM);
    DENY(pair.initial, ticks - 4);
    DENY(pair.bsp_period, ticks - 1);
    DENY(pccore.maxmultiple, pccore.multiple + 1);
    DENY(idle_enabled, false);
    DENY(rs_runtime.vm, true);
    DENY(rs_runtime.mode, RS_TURBO);
    DENY(rs_runtime.jit, false);
    DENY(previous_mask, 0xfffff);
    DENY(CPU_STAT_USER_MODE, CPU_PAGE_USER_MODE);
    DENY(CPU_STAT_CPL, 3);
    DENY(CPU_STAT_PM, 0);
    DENY(CPU_STAT_PAGING, 0);
    DENY(CPU_EFLAG, CPU_EFLAG | RF_FLAG);
    DENY(CPU_RESETREQ, 1);
    DENY(CPU_TRAP, 1);
    DENY(dmac.working, 1);
    DENY(slot[0].state.cpu_regs.eip.d, 0);
    DENY(checks[0].pending, 1);
    DENY(mem[0x62000 + 512], 0xf4);
    DENY(mem[0x63010], mem[0x63010] ^ 1);
    DENY(CPU_ESI, ram + 1);
    DENY(CPU_EDI, vram + 4092);
    DENY(CPU_EDI, ram);
#undef DENY

    // After a grouped transfer the last issue may be the store, ADD,
    // DEC or taken JNZ. Record the next IP for each CPU separately.
    const unsigned expected = (1u << 7) | (1u << 10) | (1u << 11) | 1u;
    unsigned endings[2] = {0};
    unsigned joined = 0, mid = 0, timed_out = 0;
    for (unsigned k = 0; k < 256; ++k) {
        const int32_t budget = 2048 + (k * 97) % 16000;
        const int32_t event = 2 * ticks + (k * 53) % 6600;
        const int32_t timer = k % 8 ? 2 * ticks + (k * 137) % 6000 : 4 * ticks;
        const int32_t debt = k % (ticks - 20);
        const bool leading = (k & 2) != 0, conflict = (k & 8) != 0;
        I386STAT fast;
        uint8_t reference[4096];
        RSFabric timed;
        int32_t total = 0, ahead = 0;
        uint64_t windows = 0;
        for (unsigned pass = 0; pass < 2; ++pass) {
            // The reference can end on a load, evicting the store page.
            // Give each new trial the same warm entry on its copying CPU.
            rs_reference_pixels = pass;
            rs_mp_id = 1;
            rs_mp_tlb_select();
            PAIR_CHECK(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == 0xf0000000);
            rs_mp_id = 0;
            rs_mp_tlb_select();
            CPU_STATSAVE = idle;
            slot[0].last_tick = slot[1].last_tick = elapsed = 0;
            slot[1].state = copy;
            slot[1].ahead = debt;
            if (leading) slot[1].state.cpu_regs.eip.d = ip + 96;
            if (conflict) slot[1].state.cpu_regs.reg[RS_SI].d = alias + 16;
            slot[1].state.cpu_regs.reg[RS_CX].d = 160 + (k & 63);
            if (k & 4) slot[1].state.cpu_regs.reg[RS_DI].d = vram + 4096 - 4 * (91 + (k & 63));
            bus = initial;
            bus.cpu[k & 1].current = timer;
            bus.cpu[k & 1].lvt[0] = 0x51;
            uint64_t prior = rs_mp_slices;
            memset(pixels, 0xa1, 4096);
            do {
                CPU_BASECLOCK = CPU_REMCLOCK = budget - (int32_t)elapsed;
                g_nevent.item[0].clock = event - (int32_t)elapsed;
                rs_mp_limit();
                PAIR_CHECK(CPU_BASECLOCK == ticks && !CPU_REMCLOCK && pair.bsp_period == ticks);
                if (pass) pair.limit = 0; // one ordinary AP slice per BSP period
                rs_mp_advance();
                PAIR_CHECK(!rs_mp_id && !CPU_REMCLOCK);
                PAIR_CHECK(!memcmp(&CPU_STATSAVE, &idle, IDLE_STATE));
                PAIR_CHECK(elapsed <= (unsigned)budget && elapsed <= (unsigned)timer && elapsed <= (unsigned)event);
            } while (pass && elapsed < (unsigned)total);
            if (!pass) {
                total = (int32_t)elapsed;
                if (total > ticks) {
                    ++joined;
                    if (leading) ++mid;
                    unsigned offset = slot[1].state.cpu_regs.eip.d - ip;
                    PAIR_CHECK(offset < 13);
                    endings[conflict] |= 1u << offset;
                }
                if (total == timer) {
                    PAIR_CHECK(rs_lapic_pending(&bus.cpu[k & 1], true));
                    ++timed_out;
                }
                windows = rs_mp_slices - prior;
                PAIR_CHECK(total == (int32_t)windows * ticks);
                fast = slot[1].state;
                timed = bus;
                ahead = slot[1].ahead;
                memcpy(reference, pixels, sizeof(reference));
            } else {
                PAIR_CHECK((unsigned)total == elapsed && rs_mp_slices - prior == windows);
                PAIR_CHECK(ahead == slot[1].ahead && !memcmp(&timed, &bus, sizeof(timed)));
                PAIR_CHECK(!memcmp(&fast, &slot[1].state, sizeof(fast)));
                PAIR_CHECK(!memcmp(reference, pixels, sizeof(reference)));
            }
        }
    }
    rs_reference_pixels = 0;
    PAIR_CHECK(endings[0] == expected && endings[1] == expected);
    PAIR_CHECK(joined > 175 && mid > 60 && timed_out);
    printf("Xe10: 256 scheduler comparisons (%u extended, %u mid-slice, %u at expiry), stale-proof guards OK\n",
           joined, mid, timed_out);

    // Reverse the roles. The BSP starts with a full quantum and can
    // already owe most of it because the idle AP shortened the last
    // slice. Learn the AP's proof from its own translations and run.
    bus = initial;
    elapsed = slot[0].last_tick = slot[1].last_tick = 0;
    slot[1].state = idle;
    slot[1].ahead = 0;
    restore(1);
    CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
    memset(checks, 0, sizeof(checks));
    PAIR_CHECK(!idle_period(&CPU_STATSAVE, 1, 0, QUANTUM, true));
    PAIR_CHECK(checks[1].pending == ticks);
    ia32();
    retire_idle(1, CPU_BASECLOCK - CPU_REMCLOCK);
    PAIR_CHECK(idle_period(&slot[1].state, 1, 0, QUANTUM, false) == ticks);
    rs_mp_id = 0;
    rs_mp_tlb_select();
    CPU_STATSAVE = copy;
    CPU_BASECLOCK = CPU_REMCLOCK = QUANTUM;
    g_nevent.item[0].clock = 8192;
    rs_mp_limit();
    PAIR_CHECK(!pair.bsp_period && !grouped);
    // Use a long first slice to catch subtracting the idle period
    // instead of the BSP's full quantum from the live event budget.
    pixels = rs_pixel_fixture(0);
    PAIR_CHECK(pixels);
    memcpy(before, pixels, sizeof(before));
    uint64_t first = rs_mp_slices;
#define DENY_BSP(key, replacement) do { \
        __typeof__(key) old = (key); (key) = (replacement); \
        PAIR_CHECK(!rs_mp_pixel_copy(CPU_ESI, CPU_EDI, 160, 21, tail, &value, &excess)); \
        (key) = old; \
        PAIR_CHECK(CPU_BASECLOCK == QUANTUM && CPU_REMCLOCK == QUANTUM && !grouped); \
        PAIR_CHECK(!rs_pixel_changed() && rs_mp_slices == first && value == 0x76543210 && excess == UINT32_MAX); \
        PAIR_CHECK(!memcmp(before, pixels, sizeof(before))); \
    } while (0)
    DENY_BSP(g_nevent.item[0].clock, QUANTUM + ticks - 1);
    DENY_BSP(g_nevent.item[0].clock, QUANTUM);
    DENY_BSP(bus.cpu[0].current, QUANTUM + ticks - 1);
    DENY_BSP(bus.cpu[1].current, QUANTUM);
    DENY_BSP(bus.cpu[1].nmi, 1);
    DENY_BSP(bus.cpu[1].state, RS_STARTING);
    DENY_BSP(slot[1].ahead, 1);
    DENY_BSP(slot[1].state.cpu_regs.eip.d, 0);
    DENY_BSP(checks[1].pending, 1);
    DENY_BSP(pair.bsp_period, ticks);
    DENY_BSP(mem[0x62000 + 512], 0xf4);
    DENY_BSP(mem[0x63010], mem[0x63010] ^ 1);
    DENY_BSP(CPU_EDI, ram);
#undef DENY_BSP

    joined = mid = timed_out = endings[0] = endings[1] = 0;
    for (unsigned k = 0; k < 256; ++k) {
        const int32_t budget = 2048 + (k * 71) % 16000;
        const int32_t event = QUANTUM + (k * 67) % 6200;
        const int32_t timer = k % 16 ? QUANTUM + (k * 163) % 6800 : ticks;
        const int32_t debt = k & 1 ? QUANTUM - ticks + k % (ticks - 20) :
            (k * 41) % (QUANTUM - 20);
        const bool leading = (k & 2) != 0, conflict = (k & 8) != 0;
        I386STAT fast;
        uint8_t reference[4096];
        RSFabric timed;
        int32_t total = 0, ahead = 0;
        uint64_t windows = 0;
        for (unsigned pass = 0; pass < 2; ++pass) {
            rs_reference_pixels = pass;
            CPU_STATSAVE = copy;
            PAIR_CHECK(laddr2paddr(vram, CPU_PAGE_WRITE_DATA) == 0xf0000000);
            if (leading) CPU_EIP = ip + 96;
            if (conflict) CPU_ESI = alias + 16;
            CPU_ECX = 160 + (k & 63);
            if (k & 4) CPU_EDI = vram + 4096 - 4 * (91 + (k & 63));
            slot[0].last_tick = slot[1].last_tick = elapsed = 0;
            slot[1].state = idle;
            slot[1].ahead = 0;
            bus = initial;
            bus.cpu[(k >> 2) & 1].current = timer;
            bus.cpu[(k >> 2) & 1].lvt[0] = 0x51;
            uint64_t prior = rs_mp_slices;
            memset(pixels, 0x3c, 4096);
            int32_t owed = debt;
            do {
                CPU_BASECLOCK = budget - (int32_t)elapsed;
                CPU_REMCLOCK = CPU_BASECLOCK - owed;
                g_nevent.item[0].clock = event - (int32_t)elapsed;
                rs_mp_limit();
                PAIR_CHECK(CPU_BASECLOCK == QUANTUM && !pair.bsp_period && CPU_REMCLOCK > 0);
                if (pass) pair.limit = 0;
                ia32();
                rs_mp_advance();
                PAIR_CHECK(!rs_mp_id && CPU_REMCLOCK <= 0 && !slot[1].ahead);
                owed = -CPU_REMCLOCK;
                PAIR_CHECK(!memcmp(&slot[1].state, &idle, sizeof(idle)));
                PAIR_CHECK(elapsed <= (unsigned)budget && elapsed <= (unsigned)timer && elapsed <= (unsigned)event);
            } while (pass && elapsed < (unsigned)total);
            if (!pass) {
                total = (int32_t)elapsed;
                if (total > ticks) {
                    ++joined;
                    if (leading) ++mid;
                    PAIR_CHECK(CPU_EIP - ip < 13);
                    endings[conflict] |= 1u << (CPU_EIP - ip);
                }
                if (total == timer) {
                    PAIR_CHECK(rs_lapic_pending(&bus.cpu[(k >> 2) & 1], true));
                    ++timed_out;
                }
                windows = rs_mp_slices - prior;
                PAIR_CHECK(total == (int32_t)windows * ticks);
                fast = CPU_STATSAVE;
                timed = bus;
                ahead = owed;
                memcpy(reference, pixels, sizeof(reference));
            } else {
                PAIR_CHECK((unsigned)total == elapsed && rs_mp_slices - prior == windows);
                PAIR_CHECK(ahead == owed && !memcmp(&timed, &bus, sizeof(timed)));
                PAIR_CHECK(!memcmp(&fast, &CPU_STATSAVE, offsetof(I386STAT, cpu_type)));
                PAIR_CHECK(!memcmp(reference, pixels, sizeof(reference)));
            }
        }
    }
    rs_reference_pixels = 0;
    PAIR_CHECK(endings[0] == expected && endings[1] == expected);
    PAIR_CHECK(joined > 170 && mid > 65 && timed_out);
    printf("Xe10: 256 BSP comparisons (%u extended, %u mid-slice, %u at expiry), AP proof and debt OK\n",
           joined, mid, timed_out);
    rs_mp_id = 0;
    rs_mp_count = previous_count;
    rs_apic_active = previous_apic;
    rs_runtime = runtime;
    pccore.maxmultiple = multiple;
    g_nevent = events;
    CPU_STATSAVE = copy;
    rs_mp_tlb_select();
    return 1;
}
#undef PAIR_CHECK
#endif
