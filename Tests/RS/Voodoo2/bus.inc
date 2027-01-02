/* Assertions appended only to the test copy of rs/voodoo2.c.
 * 3Dfx Voodoo2 spec 1.16 §§6.6, 6.11, 6.16 and the Windows 2000 INF.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "runtime.h"
#include <i386c/ia32/cpu_io.h>
#include <bios/bios.h>
#include <io/gdc_sub.h>
#include "scene.h"
#include "motion.h"
#include "monitor.h"
#include "NP2A.h"
enum { DEVICE = 0x0002121a };
#define v2_cards rs_v2_count
static int v2_armed;

V2_API void v2_inventory(void)
{
    printf("PCI=%u Voodoo2=%u\n", !!pcidev.enable, v2_cards);
    for (unsigned i = 0; i < v2_cards; ++i) {
        PCIDEVICE p = v2_slot(i);
        V2_REQUIRE(p->enable && p->header.vendorID == 0x121a && p->header.deviceID == 2);
        printf("00:%02x.0 121a:0002 BAR0=%08x command=%04x writes=%u\n",
               SLOT_A + i, p->header.baseaddrregs[0], p->header.command, v2_changes[i]);
    }
}

/* Start observing swaps after the disposable harness has identified a pair.
 * The guest driver checks for this separate ring-0 lab leaf before
 * joining either PCI stack. No register writes go through CPUID. */
static unsigned v2_expected_packets;
V2_API void v2_arm(unsigned packets)
{
    V2_REQUIRE(v2_cards == 2 && v2_chip && pcidev.enable);
    V2_REQUIRE(packets == ORBIT_PACKETS || packets == TRI_LIST_COUNT);
    v2_expected_packets = packets;
    v2_swaps = 0;
    for (unsigned i = 0; i < 2; ++i) {
        PCIDEVICE p = v2_slot(i);
        V2_REQUIRE(p->enable && p->regwfn == v2_changed);
        V2_REQUIRE(v2_chip[i].enabled && v2_chip[i].base == v2_address(i));
    }
    v2_armed = 1;
}

int v2_kernel_report(unsigned step, unsigned data)
{
    if (v2_armed) printf("RSV2.SYS %u %08x\n", step, data);
    return v2_armed;
}

V2_API int v2_windows_sync(uint16_t *frame, unsigned pixels)
{
    if (!v2_armed || !v2_swaps) return 0;
    V2_REQUIRE(v2_swaps == 1);
    v2_swaps = 0;
    V2Surface s;
    V2_REQUIRE(v2_surface(v2_chip, &s));
    if (s.width == 800 && s.height == 600)
        V2_REQUIRE(v2_scanout(v2_chip, v2_chip + 1, frame, pixels));
    else V2_REQUIRE(s.width == 1024 && s.height == 768);
    for (unsigned i = 0; i < 2; ++i) {
        V2Card *c = v2_chip + i;
        if (c->fifo.packets[3]) {
            V2_REQUIRE(s.width == 1024 && c->fifo.packets[3] == v2_expected_packets && !c->fifo.stored &&
                       !c->reg[V2_CMD_DEPTH/4] && !c->reg[V2_CMD_HOLES/4] && c->rejected);
            continue;
        }
        printf("WDM board %u front=%u: %llu triangles, %llu fragments, %llu texels, %llu Z rejects\n",
               i, c->front, (unsigned long long)c->triangles, (unsigned long long)c->fragments,
               (unsigned long long)c->downloads, (unsigned long long)c->rejected);
        V2_REQUIRE(c->triangles && c->fragments && c->downloads);
        if (!c->front) {
            const V2Fifo *f = &c->fifo;
            V2_REQUIRE(c->rejected && f->packets[1] && f->packets[4] && f->jumps && !f->stored);
            V2_REQUIRE(!c->reg[V2_CMD_DEPTH/4] && !c->reg[V2_CMD_HOLES/4]);
            /* The 800x600 depth pass reuses the first 2,048 texels.
             * The 1024x768 pass programs either two groups of 192 texture
             * rows or the original level-zero + LFB stripes. */
#ifdef V2_TEXTURE_SCENE
            const unsigned spans = 2*192, texels = 2*3*96*96;
#else
            const unsigned spans = 48, texels = 2048;
#endif
            V2_REQUIRE(f->packets[5] == (s.width == 800 ? 0 : spans));
            V2_REQUIRE(c->downloads == 2048 + (s.width == 800 ? 0 : texels));
            printf("WDM FIFO %u: %u words, %u runs, %u masked, %u spans, %u wraps, read=%08x\n",
                   i, f->writes, f->packets[1], f->packets[4], f->packets[5], f->jumps, c->reg[V2_CMD_READ/4]);
        }
    }
    return 1;
}

V2_API void v2_disarm(void)
{
    v2_armed = 0;
}

/* Exercise real RS protected-mode IN/OUT and MOV. All fixture bytes live
 * in ordinary low RAM. No guest ROM, driver, or external OS is required. */
static void v2_cpu(void)
{
    static const uint8_t op[] = {0xef, 0xed, 0x89, 0x07, 0x8b, 0x07};
    dmac.working = CPU_TRAP = CPU_STAT_BP = CPU_STAT_BP_EVENT = 0;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_USER_MODE = CPU_STAT_CPL = CPU_STAT_WP = CPU_STAT_PAGING = 0;
    CPU_STAT_PM = CPU_STAT_SS32 = 1;
    CPU_ADRSMASK = CPU_EIPMASK = UINT32_MAX;
    CPU_STATSAVE.cpu_inst_default.as_32 = CPU_STATSAVE.cpu_inst_default.op_32 = 1;
    CPU_STATSAVE.cpu_inst_default.seg_base = RS_DS;
    for (unsigned i = RS_ES; i <= RS_GS; ++i) {
        descriptor_t *d = &CPU_STAT_SREG(i);
        memset(d, 0, sizeof *d);
        d->s = d->valid = d->d = d->p = d->u.seg.wr = 1;
        d->u.seg.c = i == RS_CS;
        d->u.seg.limit = UINT32_MAX;
        d->flag = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE;
    }
    CPU_EFLAG = 2;
    tlb_flush_all();
    memcpy(mem + 0x61000, op, sizeof op);
}

static uint32_t v2_step(unsigned op, uint32_t dest, uint32_t data)
{
    CPU_EIP = CPU_PREV_EIP = 0x61000 + op;
    CPU_BASECLOCK = CPU_REMCLOCK = 4096;
    CPU_EDX = CPU_EDI = dest;
    CPU_EAX = data;
    exec_1step();
    V2_REQUIRE(CPU_EIP == 0x61000 + op + (op < 2 ? 1 : 2));
    return CPU_EAX;
}

static uint32_t v2_cfg(unsigned index, unsigned offset, int write, uint32_t data)
{
    v2_step(0, 0xcf8, 0x80000000u | ((SLOT_A + index) << 11) | offset);
    return v2_step(write ? 0 : 1, 0xcfc, data);
}

static uint32_t v2_set(unsigned i, unsigned offset, uint32_t value)
{
    v2_cfg(i, offset, 1, value);
    return v2_cfg(i, offset, 0, 0);
}

static uint32_t video_config(unsigned index, unsigned offset, uint32_t value)
{
    uint32_t addr = pcidev.reg32_caddr;
    pcidev_w32(0xcf8, 0x80000000u | ((SLOT_A + index) << 11) | offset);
    pcidev_w32(0xcfc, value);
    uint32_t result = pcidev_r32(0xcfc);
    pcidev_w32(0xcf8, addr);
    return result;
}

// Preserve the palette-only save layout, with a distinct colour on
// the second board. Writes through board 0 can be snooped by board 1.
V2_API void v2_saved_palette(unsigned count, int write)
{
    V2_REQUIRE(rs_v2_count == count && v2_chip);
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned unit = 0; unit < 2; ++unit) {
            uint32_t addr = V2_BASE(i) + (0x800u << unit) + V2_NCC0 + 44;
            uint32_t color = 0x516283u + unit + 256*i;
            if (write) rs_v2_write(addr, 4, 0xff000000u | color);
            V2_REQUIRE(v2_chip[i].palette[unit][255] == color);
        }
    }
}

V2_API void v2_saved_bases(unsigned count, int write)
{
    V2_REQUIRE(rs_v2_count == count && v2_chip);
    for (unsigned i = 0; i < count; ++i)
        for (unsigned unit = 0; unit < 2; ++unit)
            for (unsigned k = 0; k < 3; ++k) {
                uint32_t addr = V2_BASE(i) + (0x800u << unit) + V2_BASE1 + 4*k;
                uint32_t base = 0x7ffffu - 64*i - 8*unit - k;
                if (write) rs_v2_write(addr, 4, base);
                V2_REQUIRE(v2_chip[i].mipbase[unit][k] == 4*base);
            }
}

V2_API void v2_pattern(unsigned count, unsigned action)
{
    V2_REQUIRE(rs_v2_count == count && !!v2_chip == !!count);
    V2_REQUIRE(rs_v2_mmio(V2_BASE(0)) == !!count && rs_v2_mmio(V2_BASE(1)) == (count == 2));
    if (!count) {
        for (unsigned i = 0; i < 256; ++i) V2_REQUIRE(!rs_v2_pages[i]);
        return;
    }
    uint32_t base = V2_BASE(0), pixels = base + V2_LFB;
    if (action == 1) {
        // The high lanes of a transfer across the end of a BAR float
        // high or come from the next slot, never from this board's page 0.
        uint32_t next = count == 2 ? rs_v2_read(V2_BASE(1), 4) : ~0u;
        V2_REQUIRE(rs_v2_read(base + 0xffffff, 4) == ((next << 8) | 255));
        V2_REQUIRE(rs_v2_read(base + 0xfffffe, 4) == ((next << 16) | 65535));
        for (unsigned i = 0; i < count; ++i) {
            uint32_t ctrl = V2_PCI_INIT | V2_PCI_FIFO |
                (i ? V2_PCI_SLAVE | V2_PCI_SNOOP | base : 0);
            V2_REQUIRE(video_config(i, 0x40, ctrl) == (ctrl | 0x4000));
            uint32_t a = V2_BASE(i);
            rs_v2_write(a + V2_INIT0, 4, V2_3D);
            rs_v2_write(a + V2_DIM, 4, (480 << 16) + 639);
            rs_v2_write(a + V2_INIT1, 4, 160 | (i ? 0 : V2_OUTPUT) | (count > 1 ? V2_SLI : 0));
            rs_v2_write(a + V2_INIT2, 4, count > 1 ? (80 << 11) | V2_SYNC : (150 << 11));
            rs_v2_write(a + V2_INIT6, 4, i ? 0 : V2_MASTER);
        }
        rs_v2_write(base + V2_NOP, 4, 3);
        rs_v2_write(base + V2_LFB_MODE, 4, 16);
        rs_v2_write(pixels, 1, 0x00);
        rs_v2_write(pixels + 1, 1, 0xf8);
        rs_v2_write(pixels + 2048, 2, 0x07e0);
        rs_v2_write(pixels + 3, 4, 0x11223344);
        V2_REQUIRE(rs_v2_read(base + V2_PIX_OUT, 4) == (count == 2 ? 5 : 6));
        if (count == 2) V2_REQUIRE(v2_chip[1].reg[V2_PIX_OUT/4] == 1);
        V2_REQUIRE(!rs_v2_read(pixels, 4));
        rs_v2_write(base + V2_SWAP, 4, 1);
    } else if (action == 4) {
        for (unsigned i = 0; i < count; ++i)
            rs_v2_write(V2_BASE(i) + V2_INIT0, 4, V2_3D | V2_HOST_EN | V2_HOST_LFB);
        rs_v2_write(pixels, 1, 0xef);
        rs_v2_write(pixels+1, 1, 0xbe);
        rs_v2_write(pixels+2048, 2, 0x3156);
        rs_v2_write(base + V2_SWAP, 4, 1);
        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == 2 && !rs_v2_read(pixels, 4));
    } else if (action == 5) {
        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == 2 && !rs_v2_read(pixels, 4));
        rs_v2_retrace();
        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == 1);
        V2_REQUIRE(rs_v2_read(pixels, 2) == 0xf800 && rs_v2_read(pixels+2048, 2) == 0x07e0);
        rs_v2_retrace();
        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == 0);
        V2_REQUIRE(rs_v2_read(pixels, 2) == 0xbeef && rs_v2_read(pixels+2048, 2) == 0x3156);
    } else if (action == 2) {
        V2_REQUIRE(rs_v2_read(base, 4) & (1u << 28));
        rs_v2_retrace();
        V2_REQUIRE(rs_v2_read(pixels, 2) == 0xf800 && rs_v2_read(pixels + 2048, 2) == 0x07e0);
        V2_REQUIRE(rs_v2_read(pixels + 3, 4) == 0x11223344 && rs_v2_read(pixels + 4, 1) == 0x33);
    } else {
        V2_REQUIRE(video_config(0, 16, 0xd8000000u) == 0xd8000008u);
        V2_REQUIRE(rs_v2_mmio(0xd8000000u));
        V2_REQUIRE(video_config(0, 4, 0) == 0);
        V2_REQUIRE(!rs_v2_mmio(0xd8000000u));
    }
}

// Drive the real PC-98 frame callbacks with two outstanding swaps. The
// first porch can disappear on a 7220, while a 72020 counts zero as 64.
// Scanout must advance on the pulse alone, including with IRQ 2 disarmed.
V2_API void v2_gdc_swaps(unsigned count, int newer, int zero, int end, const char *state)
{
    UINT8 sync[] = {0x10, 0x4e, 0x07, 0x25, 0x07, 0x07, 0x90, 0x65};
    unsigned old = np2cfg.uPD72020;
    uint32_t base = V2_BASE(0), pixels = base + V2_LFB;
    v2_pattern(count, 1);
    v2_pattern(count, 4);
    if (zero) sync[5] = 0;
    np2cfg.uPD72020 = newer;
    memcpy(gdc.m.para, sync, sizeof sync);
    memcpy(gdc.s.para, sync, sizeof sync);
    gdc_updateclock();
    nevent_allreset();
    CPU_BASECLOCK = CPU_REMCLOCK = 0;
    GDC_PHASE = GDC_ACTIVE;
    gdc.vsync = 0;
    pcstat.drawframe = 0;
    for (unsigned i = 0; i < 2; ++i) {
        pcstat.screendispflag = 1;
        gdc.vsyncint = i;
        pic.pi[0].irr &= ~PIC_CRTV;
        pic.pi[0].isr &= ~PIC_CRTV;
        nevent_set(NEVENT_FLAMES, gdc.dispclock, screenvsync, NEVENT_ABSOLUTE);
        for (unsigned phase = GDC_ACTIVE; phase <= GDC_BACK; ++phase) {
            if (phase == GDC_FRONT && zero && !newer) continue;
            V2_REQUIRE(GDC_PHASE == phase && nevent_getremain(NEVENT_FLAMES) > 0);
            V2_REQUIRE(!!gdc.vsync == (phase == GDC_PULSE));
            if (phase == GDC_PULSE && newer && !zero) {
                // Save after the swap, before any trailing-edge IRQ. One
                // more swap is waiting during the first of the two pulses.
                unsigned border = LOADINTELDWORD(GDC_HBLANK);
                int remain = nevent_getremain(NEVENT_FLAMES);
                if (!i) {
                    gdc.m.para[1] -= 2;
                    gdc.m.para[4] += 2;
                    gdcs.textdisp |= GDCSCRN_EXT;
                } else {
                    UINT64 frame = gdc.dispclock + gdc.vsyncclock;
                    V2_REQUIRE(border == frame * 28 / 106);
                }
                V2_REQUIRE(np2a_state_save(state) == NP2A_OK);
                nevent_allreset();
                V2_REQUIRE(np2a_state_load(state) == NP2A_OK);
                V2_REQUIRE(GDC_PHASE == phase && nevent_getremain(NEVENT_FLAMES) == remain);
                V2_REQUIRE(LOADINTELDWORD(GDC_HBLANK) == border);
            }
            V2_REQUIRE(!!(pic.pi[0].irr & PIC_CRTV) == (i && phase >= (end ? GDC_BACK : GDC_PULSE)));
            unsigned pending = 2 - i - (phase >= GDC_PULSE);
            V2_REQUIRE((rs_v2_read(base, 4) >> 28) == pending);
            V2_REQUIRE(rs_v2_read(pixels, 2) == (pending == 2 ? 0 : pending ? 0xf800 : 0xbeef));
            V2_REQUIRE(rs_v2_read(pixels + 2048, 2) == (pending == 2 ? 0 : pending ? 0x07e0 : 0x3156));
            // Reload can restart the 64 Hz timer. Let it run, requiring
            // progress and the same display deadline across each callback.
            int left = nevent_getremain(NEVENT_FLAMES);
            do {
                int step = CPU_BASECLOCK;
                V2_REQUIRE(step > 0 && step <= left && step == CPU_REMCLOCK);
                CPU_REMCLOCK = 0;
                if (left == step) {
                    // Complete each IN at this deadline. The port can see
                    // the next pulse level before either board or PIC moves.
                    extern unsigned rs_io_bus_clocks(void);
                    unsigned high = phase == GDC_FRONT || (phase == GDC_ACTIVE && zero && !newer);
                    for (unsigned port = 0x60; port <= 0xa0; port += 0x40) {
                        CPU_REMCLOCK = rs_io_bus_clocks();
                        unsigned status = iocore_inp8(port);
                        V2_REQUIRE(!CPU_REMCLOCK && !!(status & 0x20) == high);
                        V2_REQUIRE(GDC_PHASE == phase && !!gdc.vsync == (phase == GDC_PULSE));
                        V2_REQUIRE(!!(pic.pi[0].irr & PIC_CRTV) == (i && phase >= (end ? GDC_BACK : GDC_PULSE)));
                        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == pending);
                    }
                }
                nevent_progress();
                left -= step;
                if (left) {
                    V2_REQUIRE(GDC_PHASE == phase && nevent_getremain(NEVENT_FLAMES) == left);
                    V2_REQUIRE((rs_v2_read(base, 4) >> 28) == pending);
                }
            } while (left);
        }
        V2_REQUIRE(GDC_PHASE == GDC_ACTIVE && !pcstat.screendispflag);
        V2_REQUIRE((rs_v2_read(base, 4) >> 28) == 1 - i);
    }
    np2cfg.uPD72020 = old;
}

static uint32_t v2_float_bits(float f)
{
    uint32_t v;
    memcpy(&v, &f, sizeof v);
    return v;
}

// Repeat each column 16 times. The first sample is nearer, equal or
// farther than the clear. Accepted duplicates exercise ties in draw order.
V2_API void v2_depth_frames(unsigned n)
{
    const unsigned base = V2_BASE(0), ring = 0x3c0000;
    v2_pattern(n, 1);
    rs_v2_retrace();
    unsigned checked = metal_checked, declined = metal_declined;
    enum { PATTERN=8, EMPTY, ADVANCE, ROTATING, SPLIT_Z, SPLIT_PATTERN };
    for (unsigned test = 0; test < (n == 2 ? 14u : 12u); ++test) {
        unsigned flags = (test == PATTERN || test == EMPTY || test == SPLIT_PATTERN) ? 0x1004 :
                         test == ROTATING ? 4 : 0;
        for (unsigned i = 0; i < n; ++i) {
            V2Card *c = v2_chip+i;
            unsigned mask = test < 8 ? test : test == SPLIT_Z && !i ? 1 : 3;
            V2_REQUIRE(v2_put(c, V2_INIT7, 0));
            V2_REQUIRE(v2_put(c, V2_FBZ, 0x4611 | (mask<<5) | flags));
            uint32_t pattern = test < 8 || test == EMPTY ? 0 : 0x2134d68b;
            if (test == SPLIT_PATTERN && i) pattern = ~pattern;
            V2_REQUIRE(v2_put(c,V2_STIPPLE,pattern));
        }
        const unsigned regs[][2] = {
            {V2_CLIP_X,640}, {V2_CLIP_Y,480}, {V2_COLOR_PATH,V2_CLAMP}, {V2_ZA,32768},
            {V2_CMD_BASE,1023u<<16 | (ring>>12)}, {V2_CMD_READ,ring}, {V2_CMD_MIN,ring-4},
            {V2_CMD_MAX,ring-4}, {V2_CMD_DEPTH,0}, {V2_CMD_HOLES,0}, {V2_INIT7,V2_EN|V2_OFFSCREEN|V2_MANUAL}
        };
        for (unsigned j = 0; j < sizeof(regs)/sizeof(*regs); ++j)
            rs_v2_write(base+regs[j][0], 4, regs[j][1]);
        uint32_t batch[640] = {(1u<<16)|(V2_COLOR1<<1)|1,0x102040,(1u<<16)|(V2_FILL<<1)|1,0};
        unsigned at = 4;
        for (unsigned j = 0; j < 48; ++j) {
            batch[at++] = (1u<<28) | V2_P3_RGB | V2_P3_Z | (3<<6) | 3;
            for (unsigned k = 0; k < 3; ++k) {
                // An odd last triangle leaves a nonzero rotation.
                bool odd = j == 47 && (test == ADVANCE || test == ROTATING);
                batch[at++] = v2_float_bits(200*(j%3) + (k == 1 ? (odd ? 183 : 184) : 0));
                batch[at++] = v2_float_bits(k == 2 ? (odd ? 159 : 160) : 0);
                batch[at++] = j < 3 ? 0xff0000 : 0x00ff00;
                batch[at++] = v2_float_bits(32767 + j%3);
            }
        }
        batch[at++] = (ring<<4) | 0x18;
        for (unsigned j = 0; j < at; ++j) rs_v2_write(base+V2_CMD+4*j, 4, batch[j]);
        rs_v2_write(base+V2_CMD_BUMP, 4, at);
        // A serial mask and disagreement between boards need CPU execution.
        V2_REQUIRE(!!v2_submitted == (test < ROTATING));
        if (test == ADVANCE || test == ROTATING) {
            uint32_t bits = rs_v2_read(base+V2_STIPPLE-1, 4) >> 8;
            V2_REQUIRE(!v2_submitted && bits == (v2_chip->reg[V2_STIPPLE/4] & 0xffffffu));
            V2_REQUIRE(bits != 0x34d68bu);
        }
        // Read before LFB access. The first byte of this unaligned
        // read belongs to the preceding register.
        uint32_t in = rs_v2_read(base+V2_PIX_IN-1, 4) >> 8;
        V2_REQUIRE(!v2_submitted && in && in == v2_chip->reg[V2_PIX_IN/4]);
        (void)rs_v2_read(base+V2_LFB, 4);
        for (unsigned i = 0; i < n; ++i) {
            V2Card *c = v2_chip+i;
            V2Surface s;
            V2_REQUIRE(v2_surface(c, &s));
            unsigned mask = test < 8 ? test : test == SPLIT_Z && !i ? 1 : 3;
            for (unsigned j = 0; j < 3; ++j) {
                if (test == ROTATING) continue;
                bool pass = !!(mask & (1u<<j));
                if (flags & 4) pass &= !!(c->reg[V2_STIPPLE/4] & (128u << (8*i)));
                unsigned rgb = !pass ? 0x102040 : (mask & 2) ? 0x00ff00 : 0xff0000;
                unsigned x = 8 + 200*j, y = 8 + i;
                V2_REQUIRE(c->frame[v2_index(&s,c->front^1,x,y)] == v2_rgb(rgb));
                V2_REQUIRE(c->frame[v2_index(&s,2,x,y)] == (pass ? 32767+j : 32768));
            }
        }
    }
    V2_REQUIRE(metal_checked == checked + ROTATING && metal_declined == declined + (n == 2 ? 3 : 1));
    printf("Metal: %u board(s), all eight Z comparisons, ties, stipple and rotation fences OK\n", n);
}

// Exercise the real manual FIFO, including a texture split across the
// end of TMU RAM, negative coordinates, both filters and all edge modes.
// Each successful submission gets the full byte-for-byte CPU replay.
V2_API void v2_textured_frames(unsigned n)
{
    const unsigned base = V2_BASE(0), ring = 0x3c0000;
    v2_pattern(n, 1);
    rs_v2_retrace();
    unsigned begin = metal_checked, declined = metal_declined;
    const unsigned paths[] = {V2_TEX_COLOR, V2_MUL_RGB, V2_MUL_TEX};
    unsigned fallbacks = n == 2 ? 2 : 0;
    // Repeat the same cases with sparse and dense fixed masks.
    for (unsigned run = 0; run < 192 + fallbacks; ++run) {
        unsigned test = run < 96 ? run : run - 96;
        bool stippled = run >= 96 && run < 192;
        unsigned unit = (test >> 4) & 1;
        unsigned combine = test < 96 ? test / 32 : test - 96;
        unsigned mode = V2_565 | V2_REPLACE | ((test & 1) ? V2_LINEAR : 0) |
                        ((test & 2) ? V2_PERSPECTIVE : 0) |
                        ((test & 4) ? V2_CLAMP_S : 0) | ((test & 8) ? V2_CLAMP_T : 0);
        unsigned start = test & 1 ? V2_WORDS - 4096 : 0;
        for (unsigned i = 0; i < n; ++i) {
            V2Card *c = v2_chip+i;
            V2_REQUIRE(v2_put(c, V2_INIT7, 0));
            V2_REQUIRE(v2_put(c, V2_TEX_MODE + 0x800u, unit ? V2_565 : mode));
            V2_REQUIRE(v2_put(c, V2_TEX_MODE + 0x1000u, unit ? mode : V2_565));
            V2_REQUIRE(v2_put(c, V2_TEX_BASE, start / 4));
            for (unsigned j = 0; j < 65536; ++j)
                c->texture[unit][(start + j) & (V2_WORDS-1)] = (uint16_t)(j*40503 + (j >> 5) + 3*test);
            if (test == 96 && i) c->texture[unit][17] ^= 1;
        }
        const unsigned regs[][2] = {
            {V2_CLIP_X,640}, {V2_CLIP_Y,480}, {V2_COLOR_PATH,V2_CLAMP | paths[combine]},
            {V2_STIPPLE,stippled ? (0x01020408u ^ (0x1935a5u*test)) : 0},
            {V2_FBZ,stippled ? 0x5635u : 0x4631u}, {V2_ZA,65535}, {V2_CMD_BASE,1023u<<16 | (ring>>12)},
            {V2_CMD_READ,ring}, {V2_CMD_MIN,ring-4}, {V2_CMD_MAX,ring-4}, {V2_CMD_DEPTH,0},
            {V2_CMD_HOLES,0}, {V2_INIT7,V2_EN|V2_OFFSCREEN|V2_MANUAL}
        };
        for (unsigned j = 0; j < sizeof(regs)/sizeof(*regs); ++j)
            rs_v2_write(base+regs[j][0], 4, regs[j][1]);
        uint32_t batch[96*22+5] = {(1u<<16)|(V2_COLOR1<<1)|1,0x123456,(1u<<16)|(V2_FILL<<1)|1,0};
        unsigned at = 4;
        for (unsigned j = 0; j < 96; ++j) {
            batch[at++] = V2_P3_Z | V2_P3_W0 | V2_P3_ST | (3<<6) | 3 |
                          (combine ? V2_P3_PACKED | V2_P3_RGB : 0);
            for (unsigned k = 0; k < 3; ++k) {
                unsigned corner = (j & 1) ? 3-k : k;
                float x = (j/2%8 + (corner & 1))*80.f;
                float y = (j/16 + (corner >> 1))*80.f;
                float rw = 0.25f + (j*7+k*3)%19 * 0.0625f;
                float u = (x - 319.5f + 11.75f*k), v = 283 - y*1.25f;
                batch[at++] = v2_float_bits(x);
                batch[at++] = v2_float_bits(y);
                if (combine) batch[at++] = j*1234567u ^ (k*0x6391adu);
                batch[at++] = v2_float_bits(100*j + k);
                batch[at++] = v2_float_bits(rw);
                batch[at++] = v2_float_bits(u);
                batch[at++] = v2_float_bits(v);
            }
        }
        batch[at++] = (ring<<4) | 0x18;
        for (unsigned i = 0; i < at; ++i) rs_v2_write(base+V2_CMD+4*i, 4, batch[i]);
        if (test == 97) v2_chip[1].frame[ring/2 + 7*2] ^= 0x8000; // only diffuse colour differs
        rs_v2_write(base+V2_CMD_BUMP, 4, at);
        V2_REQUIRE(!!v2_submitted == (test < 96));
        (void)rs_v2_read(base+V2_LFB, 4);
        V2_REQUIRE(!v2_submitted && !v2_chip->fifo.stored && v2_chip->fifo.packets[3] == 96);
    }
    V2_REQUIRE(metal_checked == begin + 192 && metal_declined == declined + fallbacks);
    printf("Metal: %u board(s), 96 RGB565 cases with and without stipple, both TMUs and RGB products OK\n", n);
}

// Odd height, partially occupied tiles and horizontal stride padding.
// Check both fallback after a valid prefix and different SLI command data.
V2_API void v2_publish(unsigned n, int queue_swap)
{
    if (!getenv("NP2A_RS_VERIFY_V2_METAL")) return;
    const unsigned w = 797, h = 601, base = V2_BASE(0), ring = 0x3c0000;
    const unsigned rows = (h+n-1)/n, pages = 13*((rows+31)/32);
    v2_pattern(n, 1);
    rs_v2_retrace();
    for (unsigned i = 0; i < n; ++i) {
        V2Card *c = v2_chip+i;
        V2_REQUIRE(v2_put(c, V2_DIM, h<<16 | (w-1)) &&
                   v2_put(c, V2_INIT1, (13<<4) | (i ? 0 : V2_OUTPUT) | (n > 1 ? V2_SLI : 0)) &&
                   v2_put(c, V2_INIT2, (pages<<11) | (n > 1 ? V2_SYNC : 0)));
        memset(c->frame, 0x81, 6*pages*2048);
    }
    const unsigned regs[][2] = {
        {V2_CLIP_X,w},{V2_CLIP_Y,h},{V2_COLOR_PATH,V2_CLAMP},{V2_FBZ,0x4631},{V2_ZA,65535},
        {V2_CMD_BASE,1023<<16 | (ring>>12)},{V2_CMD_READ,ring},{V2_CMD_MIN,ring-4},
        {V2_CMD_MAX,ring-4},{V2_CMD_DEPTH,0},{V2_CMD_HOLES,0},{V2_INIT7,V2_EN|V2_OFFSCREEN|V2_MANUAL}
    };
    for (unsigned i = 0; i < sizeof(regs)/sizeof(regs[0]); ++i)
        rs_v2_write(base+regs[i][0],4,regs[i][1]);
    unsigned accepted = metal_checked, declined = metal_declined;
    for (unsigned test = 0; test < n + 2; ++test) {
        uint32_t batch[1024] = {(1<<16)|(V2_COLOR1<<1)|1,0x123456,(1<<16)|(V2_FILL<<1)|1,0};
        unsigned at = 4;
        for (unsigned j = 0; j < 64; ++j) {
            batch[at++] = (1<<28) | V2_P3_RGB | V2_P3_Z | (3<<6) | 3;
            for (unsigned k = 0; k < 3; ++k) {
                unsigned x = k == 1 ? w : 4*j, y = k == 2 ? h : j;
                batch[at++] = v2_float_bits(x);
                batch[at++] = v2_float_bits(y);
                batch[at++] = (0x00ff1100u >> (k*6)) ^ (0x020103u*j);
                batch[at++] = v2_float_bits(65534 - 513*j - k*10000);
            }
        }
        if (test == 1) {
            batch[at++] = (1<<16) | (V2_COLOR0<<1) | 1;
            batch[at++] = 0xabcd;
        }
        if (queue_swap) {
            batch[at++] = (1<<16) | (V2_SWAP<<1) | 1;
            batch[at++] = 1;
        }
        batch[at++] = (ring<<4) | 0x18;
        for (unsigned i = 0; i < at; ++i) {
            if (n == 2 && test == 2 && i == 1) {
                V2_REQUIRE(v2_put(v2_chip, V2_CMD+4*i, batch[i]));
                V2_REQUIRE(v2_put(v2_chip+1, V2_CMD+4*i, 0x654321));
            } else rs_v2_write(base+V2_CMD+4*i,4,batch[i]);
        }
        v2_force_retry = test == n+1;
        rs_v2_write(base+V2_CMD_BUMP,4,at);
        if (queue_swap) {
            V2_REQUIRE((rs_v2_read(base+V2_STATUS,4) & (1u<<28)) && v2_submitted);
            return;
        }
        V2_REQUIRE(!rs_v2_read(base+V2_CMD_DEPTH,4));
        V2_REQUIRE(!!v2_submitted == (!test || v2_force_retry));
        if (v2_force_retry) rs_v2_retrace();
        else (void)rs_v2_read(base+V2_LFB,4);
        V2_REQUIRE(!v2_submitted);
        v2_force_retry = false;
        for (unsigned i = 0; i < n; ++i) {
            V2Card *p = v2_chip+i;
            V2_REQUIRE(!p->fifo.stored && !p->fifo.read && p->frame[w] == 0x8181);
            V2_REQUIRE(p->frame[797-1] == v2_rgb(test == 2 && i ? 0x654321 : 0x123456));
            V2_REQUIRE(p->reg[V2_COLOR0/4] == (test ? 0xabcd : 0));
        }
        V2_REQUIRE(metal_checked == accepted + 1 && metal_declined == declined + (test > n ? n : test));
    }
}

V2_API void v2_check_queued(int latch)
{
    V2_REQUIRE(!v2_submitted && !reference);
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        V2Card *p = v2_chip+i;
        V2_REQUIRE(p->pending && p->front && p->frame[796] == v2_rgb(0x123456));
    }
    if (latch) {
        rs_v2_retrace();
        for (unsigned i = 0; i < rs_v2_count; ++i) {
            V2Card *p = v2_chip+i;
            V2_REQUIRE(!p->pending && !p->front && !p->fifo.stored && !p->fifo.read);
        }
    }
}

#include "upload-live.inc"

V2_API void v2_probe(void)
{
    v2_cpu();
    memset(v2_changes, 0, sizeof v2_changes);
    V2_REQUIRE(v2_cards == 2 && pcidev.enable);
    for (unsigned i = 0; i < 3; ++i) {
        CPU_EAX = 0xb102;
        CPU_ESI = i;
        CPU_EDX = 0x121a;
        CPU_ECX = 2;
        bios0x1a_pci_part(1);
        V2_REQUIRE(CPU_ESI == i);
        if (i == 2) {
            V2_REQUIRE(CPU_AH == 0x86 && (CPU_FLAGL & C_FLAG));
            V2_REQUIRE(v2_cfg(i, 0, 0, 0) == UINT32_MAX);
            break;
        }
        V2_REQUIRE(!CPU_AH && !(CPU_FLAGL & C_FLAG) && CPU_BX == (SLOT_A + i) * 8);
        V2_REQUIRE(v2_cfg(i, 0, 0, 0) == DEVICE);
        V2_REQUIRE(v2_cfg(i, 0x3c, 0, 0) == 0xff);
        V2_REQUIRE(v2_set(i, 0, 0) == DEVICE);
        V2_REQUIRE(v2_set(i, 4, 0) == 0);
        V2_REQUIRE(v2_set(i, 16, UINT32_MAX) == 0xff000008);
        V2_REQUIRE(v2_set(i, 16, V2_BASE(i)) == (V2_BASE(i) | 8));
        V2_REQUIRE(v2_set(i, 4, 2) == 2);
        V2_REQUIRE(v2_address(1-i) == V2_BASE(1-i));
        V2_REQUIRE(v2_control(i) == 0x4000);
        V2_REQUIRE(v2_changes[i] == 5);
        V2_REQUIRE(v2_set(i, 0x40, 0xfffff) == 0x4fff);
        V2_REQUIRE(v2_set(i, 0x40, 0) == 0x4000);
    }
#if defined(__aarch64__)
    v2_upload_live();
#endif
    puts("RS PCI BIOS and CPU I/O: 00:0c.0, 00:0d.0, terminator, independent 16 MiB BARs OK");
}

/* No command shortcuts. Every write, including the texture and LFB test
 * patterns, is a guest MOV that reaches the real CPU memory dispatcher. */
V2_API void v2_rs_render(unsigned width, unsigned height, const V2Stream *scene, uint16_t *dst)
{
    V2Stream *mode = calloc(1, sizeof *mode);
    V2_REQUIRE(mode && v2_chip && rs_v2_count == 2);
    memset(v2_chip, 0, 2 * sizeof *v2_chip);
    v2_decode();
    v2_mode(mode, width, height, true);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned init = V2_PCI_INIT | V2_PCI_FIFO | (i ? V2_PCI_SLAVE : 0);
        V2_REQUIRE(v2_set(i, 0x40, init) == (init | 0x4000));
        for (unsigned j = 0; j < mode->n; ++j) {
            const V2Write *w = mode->words + j;
            v2_step(2, V2_BASE(i) + w->offset, w->value);
        }
        v2_step(2, V2_BASE(i) + V2_INIT6, i ? 0 : V2_MASTER);
    }
    V2_REQUIRE(v2_step(4, V2_BASE(0) + V2_DIM, 0) == (width-1 + (height << 16)));
    unsigned slave = V2_PCI_INIT | V2_PCI_FIFO | V2_PCI_SLAVE | V2_BASE(0) | V2_PCI_SNOOP;
    V2_REQUIRE(v2_set(1, 0x40, slave) == (slave | 0x4000));
    V2_REQUIRE(v2_linked(v2_chip, v2_chip+1));
    for (unsigned i = 0; i < scene->n; ++i) {
        const V2Write *w = scene->words + i;
        v2_step(2, V2_BASE(0) + w->offset, w->value);
    }
    V2_REQUIRE(v2_step(4, V2_BASE(0), 0) & (1u << 28));
    rs_v2_retrace();
    V2_REQUIRE((v2_step(4, V2_BASE(0), 0) & 0x70000c00u) == 0x400);
    V2_REQUIRE(v2_scanout(v2_chip, v2_chip+1, dst, width * height));
    for (unsigned y = 0; y < height; ++y) {
        unsigned which = (y & 1) ? V2_PCI_SELECT : 0;
        v2_set(0, 0x40, V2_PCI_INIT | which);
        v2_set(1, 0x40, slave | which);
        unsigned x = (y * 17 % width) & ~1u;
        uint32_t pair = v2_step(4, V2_BASE(0) + V2_LFB + y*2048 + x*2, 0);
        V2_REQUIRE((uint16_t)pair == dst[y*width+x] && (pair >> 16) == dst[y*width+x+1]);
    }
    v2_set(1, 0x40, 0);
    v2_set(0, 0x40, 0);
    free(mode);
}
