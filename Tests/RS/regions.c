// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Generate small control-flow graphs from actual x86 bytes. Compare
// direct Arm branches against one-at-a-time RS semantics, including
// partial progress, exact cycle debt, high bytes and lazy flag exits.
#include "region_edge.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "user-map.h"

enum { BASE = 0x18000, NODES = 9, TRIALS = 64 };
static RSBlock decoded[NODES];
static const RSBlock *nodes[NODES];
static RSRegion g;
static RSLocalSlots local[NODES];
static unsigned heads, members, rejected, split_pages, before_write;
static RSCode code;
static uint8_t reference[RS_LOW_SIZE], actual[RS_LOW_SIZE];
static uint32_t seed = 0x9821babe;
static unsigned worker_steps, worker_ram, worker_denied;
static unsigned edges, reads, writes, guards, split, skipped, loops, deadlines, saved, bypass;

static uint32_t random32(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}

// The emitter reads a live DTLB. Exercise remapping, tag
// collisions, A/D and CPL permissions as well as a writable alias
// of the code page. Host pointers are local to this oracle invocation.
typedef struct {
    uint32_t tag, physical;
    uint8_t *host;
    uint32_t flags, pad;
} Page;
_Static_assert(sizeof(Page) == 24, "unexpected test layout");
static Page pages[RS_TLB_COUNT];
static unsigned paged[3], denied, aliases, changed;
enum { CODE = BASE + 0x420 };

static void map(uint32_t linear, uint32_t physical, unsigned flags)
{
    assert(!(physical & 4095) && physical <= RS_LOW_SIZE - 4096);
    Page *p = &pages[(linear >> 12) & RS_TLB_MASK];
    *p = (Page){ (linear & ~4095u) | 1, physical, actual + physical, flags, 0 };
}

static void setup(RSChain *x, unsigned graph, unsigned trial)
{
    paged[g.path - RS_USER]++;
    x->code = actual + CODE;
    x->ram = pages;
    // Valid flags as produced by paging.c. Every writable mapping
    // implies the corresponding readable mapping, including WP=0.
    static const unsigned permissions[] = {
        0x31f, 0x103, 0x301 | 4, 0x30f, 3, 0x307, 0x101, 0x31f,
    };
    uint32_t page = (trial + graph) & 1 ? 0x8000 : 0xb000;
    map(0x40108000, page, 0x31f);
    map(0x40109000, 0x9000, 0x31f);
    map(0x4020a000, BASE, 0x31f);
    map(0x4030b000, page, permissions[(graph + trial) % 8]);
    map(0xfffff000, 0x9000, 0x31f);
    map(0, 0, 0x31f);
    static const uint32_t probe[] = {
        0x4020a41d, 0x4020a420, 0x4020a42a, 0x4020a410,
        0x40108ffd, 0x40108fff, 0x40109001, 0x40108457,
        0x40108448, 0x40148457, 0x4030b504, 0x4030b505,
        0xfffffff9, 0xfffffffe, 0, 0x40108504
    };
    uint32_t *r = x->frame.r;
    r[RS_BP] = r[RS_SI] = 0x40108504;
    r[RS_DI] = 0x40109040;
    if (trial < 16) r[RS_DI] = probe[trial];
    else if (trial < 32) r[RS_SI] = probe[trial - 16];
    else if (trial < 48) r[RS_BP] = probe[trial - 32];
    else if (trial < 56) {
        r[RS_DI] = 0x4030b504;
        pages[8].flags = permissions[trial - 48];
    } else if (trial == 56) pages[8].tag &= ~1u;
    else if (trial == 57) pages[9].tag ^= 0x80000000;
    else if (trial == 58) pages[8].tag ^= 1u << 18;
    else if (trial == 59) pages[9].flags = 3; // device
    else if (trial == 60) map(0x40109000, page, 0x31f);
    else if (trial == 61) map(0x40108000, BASE, 0x31f);
    else if (trial == 62) { r[RS_SI] = r[RS_BP] = r[RS_DI]; changed++; }
    for (unsigned i = 0; i < RS_TLB_COUNT; ++i) {
        Page *p = pages + i;
        if (p->tag & 1) p->tag |= rs_direct_permissions(p->flags);
        else p->tag = 0;
    }
}

// The same linear bytes can execute at several CS:IP pairs. In V86
// an additional writable mapping deliberately aliases the code page.
static unsigned segmented[2], limits, wrapped, overlaps;
static void setup16(RSChain *x, unsigned graph, unsigned trial)
{
    const bool v86 = g.path == RS_V86;
    segmented[v86]++;
    uint32_t top = (0x10000u - g.span) & ~15u;
    unsigned ip[] = { 0, 0x8000, 0x100, top };
    x->base[RS_CS] = g.low - ip[trial & 3];
    assert(rs_region_fits(&g, x->base[RS_CS]));
    assert(!rs_region_fits(&g, g.low + 16));
    assert(!rs_region_fits(&g, g.low - top - 16));
    x->base[RS_DS] = v86 ? 0x78000 : 0x10000;
    x->base[RS_SS] = v86 ? 0x79000 : 0x11000;
    x->base[RS_FS] = 0; // BIOS byte
    x->base[RS_GS] = v86 ? 0x7a000 : 0x98000; // device or edge
    x->base[RS_ES] = (trial & 4) ? x->base[RS_DS] : 0x8000;
    uint32_t addr[] = { 0, 0x457, 0x41d, 0x41f, 0x420, 0x440, 0x7fff, 0xffff,
                        0x8000, 0x8001, 0x841d, 0x8420, 0x842a, 0x8fff, 0xfffd, 0xfffe };
    uint32_t pos = addr[trial & 15];
    x->frame.r[RS_SI] = (trial < 32 ? pos : 0x8864) | (random32() & 0xffff0000u);
    x->frame.r[RS_DI] = trial >= 32 ? pos : 0x8540;
    x->frame.r[RS_BP] = (trial & 8) ? 0x8000 : 0x7300;
    if (!v86) return;
    x->code = actual + CODE;
    x->ram = pages;
    memset(pages, 0, sizeof(pages));
    map(0, 0, 0x31f);
    map(0x10000, 0x8000, 0x31f);
    map(0x78000, 0x9000, 0x31f);
    map(0x80000, BASE, 0x31f);
    map(0x81000, (graph & 1) ? BASE : 0xb000, (trial & 8) ? 0x31f : 0x103);
    map(0x82000, 0x9000, 3);
    map(0x87000, 0xb000, 0x31f);
    for (unsigned i = 0; i < RS_TLB_COUNT; ++i)
        if (pages[i].tag) pages[i].tag |= rs_direct_permissions(pages[i].flags);
}

// Decode tag, permission and full physical overlap independently
// of the emitted unsigned comparisons. No A/D upgrades on a miss.
static bool translate(uint32_t *linear, unsigned width, bool write, unsigned hook_span)
{
    uint32_t a = *linear, offset = a & 4095;
    const Page *p = pages + ((a >> 12) & RS_TLB_MASK);
    unsigned allowed = g.path == RS_USER || g.path == RS_V86 ? (write ? 16 : 2) :
                       write ? (g.path == RS_SUPER_WP ? 8 : 4) : 1;
    if (!(p->tag & 1) || p->tag >> 12 != a >> 12 || !(p->flags & allowed) ||
        !(p->flags & (write ? 512 : 256)) || offset + width > 4096) {
        denied++;
        return false;
    }
    if (write && offset <= 0x457 && offset + hook_span > 0x457) return false;
    *linear = p->physical + offset;
    if (write && *linear < CODE + g.span && *linear + width > CODE) {
        aliases++;
        return false;
    }
    return true;
}

static uint32_t get(const RSFrame *s, unsigned reg, unsigned w)
{
    if (w == 1 && reg >= 4) return (s->r[reg-4] >> 8) & 255;
    return s->r[reg] & rs_mask(w);
}

static void set(RSFrame *s, unsigned reg, unsigned w, uint32_t value)
{
    if (w == 1 && reg >= 4)
        s->r[reg-4] = (s->r[reg-4] & ~0xff00u) | ((value & 255) << 8);
    else s->r[reg] = (s->r[reg] & ~rs_mask(w)) | (value & rs_mask(w));
}

static unsigned pushes, pops, calls, returns, predicted, different, stack_guards;

// Independent SS model. The interpreter always reads the return value
// from memory. A prediction may only change where the run ends.
static bool stack(const RSOp *o, RSFrame *s, uint32_t *next, RSChain *model)
{
    unsigned w = o->width, k = o->kind;
    bool pop = k == RS_POP || k == RS_RET;
    uint32_t sp = get(s, RS_SP, w);
    uint32_t offset = pop ? sp : (sp - w) & rs_mask(w);
    if (g.path < RS_FLAT && offset > 65536 - w) return false;
    uint32_t linear = model->base[RS_SS] + offset;
    if (rs_paged_path(g.path)) {
        if (!translate(&linear, w, !pop, 0)) return false;
    } else if (linear > RS_LOW_SIZE - 4 ||
               (!pop && linear >= BASE - 3 && linear < BASE + g.span)) return false;
    if (k == RS_CALL || k == RS_RET) {
        model->prev_sp = s->r[RS_SP];
        model->recorded = 1;
    }
    if (pop) {
        uint32_t v = 0;
        memcpy(&v, reference + linear, w);
        if (k == RS_RET) {
            *next = model->base[RS_CS] + v;
            returns++;
        } else {
            set(s, o->dst, w, v);
            pops++;
        }
        set(s, RS_SP, w, sp + w + (k == RS_RET ? o->imm : 0));
    } else {
        uint32_t v;
        if (k == RS_CALL) {
            v = *next - model->base[RS_CS];
            *next += o->imm;
            calls++;
        } else {
            v = o->src == RS_IMM ? o->imm : get(s, o->src, w);
            pushes++;
        }
        memcpy(reference + linear, &v, w);
        set(s, RS_SP, w, offset);
    }
    return true;
}

static bool execute(const RSOp *o, RSFrame *s, RSFlags *f, uint32_t *pc, RSChain *model)
{
    unsigned k = o->kind, w = o->width;
    uint32_t next = *pc + o->len;
    bool take = false;
    if (k >= RS_JMP) {
        uint32_t cx = get(s, RS_CX, o->mode & RS_AS32 ? 4 : 2);
        take = k == RS_JMP || (k == RS_JCC && rs_condition(o->cc, *f)) ||
               (k == RS_JCXZ && !cx);
        if (k == RS_LOOP) {
            set(s, RS_CX, o->mode & RS_AS32 ? 4 : 2, cx - 1);
            take = cx != 1 && (o->cc == 2 || !!(f->low & RS_ZF) == o->cc);
        }
        if (take) next += o->imm;
        if (next <= *pc) loops++;
    } else if (k == RS_PUSH || k == RS_POP || k == RS_CALL || k == RS_RET) {
        if (!stack(o, s, &next, model)) {
            stack_guards++;
            return false;
        }
    } else if (k != RS_NOP) {
        unsigned sw = rs_src_width(o);
        uint32_t addr = o->disp, data = 0;
        if (o->base < 8) addr += s->r[o->base];
        if (o->index < 8) addr += s->r[o->index] << o->scale;
        if (!(o->mode & RS_AS32)) addr &= 65535;
        if (rs_memory(o)) {
            bool store = rs_stores(o);
            unsigned width = o->src == RS_MEM ? sw : w;
            if (g.path < RS_FLAT && addr > 65536u - width) {
                limits++;
                return false;
            }
            if (g.path < RS_FLAT) addr += model->base[o->seg];
            if (g.path == RS_REAL && store && addr >= BASE - 3 && addr < BASE + g.span) overlaps++;
            bool valid = rs_paged_path(g.path) ? translate(&addr, width, store, w == 1) :
                addr <= RS_LOW_SIZE - 4 && (!store || ((addr != 0x457 || w != 1) &&
                (addr < BASE - 3 || addr >= BASE + g.span)));
            if (!valid) {
                guards++;
                return false;
            }
            memcpy(&data, reference + addr, o->src == RS_MEM ? sw : w);
            reads++;
        }
        uint32_t x = o->dst == RS_MEM ? data : get(s, o->dst, w);
        uint32_t y = o->src == RS_MEM ? data : o->src < 8 ? get(s, o->src, sw) : o->imm;
        uint32_t value;
        if (rs_is_shift(k)) {
            if (o->src == RS_CX) s->budget -= y & 31;
            value = rs_shift(o, x, y, f);
        } else if (k == RS_CMOV) value = rs_condition(o->cc, *f) ? y : x;
        else if (k == RS_SET) value = rs_condition(o->cc, *f);
        else if (k == RS_MOVSX) value = rs_sext(y, sw);
        else if (k == RS_LEA) value = addr;
        else if (k == RS_XCHG) { value = y; set(s, o->src, w, x); }
        else value = rs_alu(k, w, x, y, f);
        if (rs_stores(o)) {
            memcpy(reference + addr, &value, w);
            writes++;
        } else if (k != RS_CMP && k != RS_TEST) set(s, o->dst, w, value);
    }
    s->budget -= (int)(take ? rs_branch_cost(o) : o->cycles);
    *pc = next;
    return true;
}

// Exercise each paged memory access on a private, single-page
// image as well. The reference uses the original permission flags.
// The repair path only sees a direct tag and the private address.
static RSEdgePage edge_table[RS_TLB_COUNT];
static uint8_t edge_page[4096];

static const RSOp *scalar(unsigned n, RSFrame *s, RSFlags *f, uint32_t *pc, uint32_t *prev,
                          RSChain *model)
{
    const RSOp *last = NULL;
    for (;;) {
        unsigned j = 0;
        while (j < n && decoded[j].tag != *pc) ++j;
        if (j == n) return last;
        const RSBlock *b = decoded + j;
        if (s->budget < b->plan.minimum) { deadlines++; return last; }
        edges++;
        uint32_t start = 0;
        unsigned span = 0;
        bool writable = false;
        for (unsigned i = 0; i < b->plan.count; ++i) {
            const RSOp *o = b->op + i;
            uint32_t p = *pc;
            // Apply the planned side exit to the reference, with the
            // test's own table, bounds and alias checks. Still perform
            // each ordinary access below, and independently verify each
            // actual live address and permission against the saved span.
            const RSLocalSlots *plan = local + j;
            if (plan->members & (1u << i)) {
                assert(g.path >= RS_USER && rs_memory(o) && o->base < 8 &&
                       o->index == RS_NONE && (o->mode & RS_AS32));
                assert(!rs_stores(o) || o->width > 1);
                uint32_t address = s->r[o->base] + o->disp;
                if (plan->width[i]) {
                    heads++;
                    start = address - plan->delta[i];
                    span = plan->width[i];
                    writable = plan->stores & (1u << i);
                    uint32_t physical = start;
                    if (!translate(&physical, span, writable, 0)) {
                        rejected++;
                        if ((start & 4095) + span > 4096) split_pages++;
                        if (writable && !rs_stores(o) && translate(&address, rs_src_width(o), false, 0))
                            before_write++;
                        return last;
                    }
                } else members++;
                unsigned size = o->src == RS_MEM ? rs_src_width(o) : o->width;
                assert(address - start == plan->delta[i] && plan->delta[i] + size <= span);
                assert(writable || !rs_stores(o));
            }
            // Timer boundaries are permitted between any two of the
            // decoded instructions. Check private edge repair here,
            // even for instructions in a larger non-worker graph.
            bool step = g.path >= RS_FLAT && !rs_memory(o), accepted = false;
            RSEdge e = {.pc = p, .flags = *f};
            RSChain job;
            unsigned offset = 0, width = 0, physical = 0;
            if (g.path >= RS_USER && rs_memory(o)) {
                uint32_t address = rs_frame_offset(s, o);
                unsigned slot = (address >> 12) & RS_TLB_MASK;
                const Page *page = &pages[slot];
                // The scheduler declines writable aliases of the
                // code page before launching any worker.
                step = !rs_stores(o) || page->physical != BASE;
                offset = address & 4095;
                width = o->src == RS_MEM ? rs_src_width(o) : o->width;
                physical = page->physical + offset;
                if (offset + width <= 4096) memcpy(edge_page + offset, reference + physical, width);
                edge_table[slot] = (RSEdgePage){.tag = page->tag, .host = edge_page};
            }
            if (step) {
                memcpy(job.frame.r, s->r, sizeof(s->r));
                job.frame.budget = s->budget;
                job.ram = edge_table;
                if (g.path == RS_USER) job.ram = test_user_view(edge_table);
                accepted = rs_edge_step(&g, o, &job, &e);
            }
            if (!execute(o, s, f, pc, model)) {
                if (step) {
                    assert(!accepted && e.pc == p && !e.last && job.frame.budget == s->budget &&
                           e.flags.low == f->low && e.flags.ov == f->ov &&
                           !memcmp(job.frame.r, s->r, sizeof(s->r)));
                    worker_denied++;
                }
                if (last && !i) split++;
                return last;
            }
            if (step) {
                assert(accepted && e.pc == *pc && e.prev == p && e.last == o &&
                       e.flags.low == f->low && e.flags.ov == f->ov &&
                       job.frame.budget == s->budget && !memcmp(job.frame.r, s->r, sizeof(s->r)));
                if (width) {
                    assert(offset + width <= 4096 && !memcmp(edge_page + offset, reference + physical, width));
                    worker_ram++;
                }
                worker_steps++;
            }
            last = o;
            *prev = p;
            if (o->kind == RS_RET) {
                if (*pc != b->return_hint) { different++; return last; }
                predicted++;
            }
        }
    }
}

// Independently reconstruct the proposed interval. Rejecting it is
// legal only before the very first instruction, even for never-taken
// paths. Slot eligibility is checked against the original decode.
static bool entry_ok(const RSFrame *s, unsigned n)
{
    if (g.base >= 8) return true;
    saved++;
    uint32_t first = s->r[g.base] + g.disp;
    unsigned span = 0;
    bool write = false, byte = false;
    for (unsigned j = 0; j < n; ++j)
    for (unsigned i = 0; i < decoded[j].plan.count; ++i) {
        const RSOp *o = decoded[j].op + i;
        if (!rs_memory(o) || o->base != g.base || o->index != RS_NONE) continue;
        unsigned d = o->disp - g.disp;
        assert(d <= 255);
        if (span < d) span = d;
        write |= rs_stores(o);
        byte |= rs_stores(o) && o->width == 1;
    }
    if (g.path != RS_FLAT) return translate(&first, span + 4, write, byte ? span + 1 : 0);
    if (first >= RS_LOW_SIZE || first + span + 4 > RS_LOW_SIZE) return false;
    if (byte && first <= 0x457 && first + span >= 0x457) return false;
    return !write || first >= BASE + g.span || first + span + 4 <= BASE;
}

static void compare(RSNative run, unsigned n, unsigned graph, unsigned trial)
{
    static const uint32_t addr[] = {
        0, 0x457, 0x449, RS_LOW_SIZE - 8, RS_LOW_SIZE - 3, RS_LOW_SIZE,
        BASE - 3, BASE + 1, BASE - 26, 0xf0000000, 0xfffffff9
    };
    RSChain x = {0};
    x.ram = actual;
    RSFrame *s = &x.frame;
    for (unsigned i = 0; i < 8; ++i) s->r[i] = random32();
    // ESI, EDI and EBP are never destinations. Touch only the
    // surrounding data and compiler spill slots in each program.
    s->r[RS_SI] = trial < sizeof(addr) / sizeof(*addr) ? addr[trial] : 0x8504;
    s->r[RS_DI] = (trial & 3) == 1 ? addr[graph % (sizeof(addr) / sizeof(*addr))] : 0x9040;
    s->r[RS_BP] = 0x8504;
    if (g.path < RS_FLAT) setup16(&x, graph, trial);
    else if (g.path != RS_FLAT) setup(&x, graph, trial);
    if (g.path < RS_FLAT) {
        static const uint32_t offsets[] = {
            0x7000, 0x7001, 0x7002, 0x7420, 0x7421, 0x7422, 0x7423, 0x7424,
            0xffff, 0xfffe, 0, 1, 2, 3, 0x8fff, 0x8458
        };
        set(s, RS_SP, 2, trial < 16 ? offsets[trial] : 0x7834);
    }
    s->r[RS_CX] = (s->r[RS_CX] & 0xffffff00u) | trial;
    s->budget = trial == 0 ? 1 : trial == 1 ? decoded[0].plan.minimum : random32() % 1400 + 1;
    RSFlags f = {random32() & 255, (random32() & 1) << 7};
    x.overflow = f.ov;
    s->carry = f.low & RS_CF;
    s->zero_value = !(f.low & RS_ZF);
    x.recorded = trial & 1;
    x.prev_sp = 0xabcd0706;
    RSChain model = x;
    RSFrame ref = *s;
    RSFlags expected = f;
    uint32_t before = g.low, next = g.low, prev = 0, previous = 0;
    const RSOp *last = NULL;
    if (entry_ok(s, n)) last = scalar(n, &ref, &expected, &before, &previous, &model);
    else bypass++;
    if (g.path < RS_FLAT && last) {
        previous -= x.base[RS_CS];
        before -= x.base[RS_CS];
        if (before > 0xffff) wrapped++;
        before &= 0xffff;
    }
    if (g.path == RS_USER) x.ram = test_user_view(pages);
    run(&x);
    const RSOp *got = rs_region_finish(&g, &x, &next, &prev, &f);
    bool same = next == before && previous == prev && ref.budget == s->budget &&
                model.prev_sp == x.prev_sp && model.recorded == !!x.recorded &&
                f.low == expected.low && f.ov == expected.ov && !memcmp(ref.r, s->r, sizeof(ref.r)) &&
                (got == NULL) == (last == NULL) && (!got || !memcmp(got, last, sizeof(*got)));
    if (!same) {
        fprintf(stderr, "graph=%u trial=%u, PC %x/%x prev %x/%x budget %d/%d F %x:%x/%x:%x\n",
                graph, trial, next, before, prev, previous, s->budget, ref.budget,
                f.low, f.ov, expected.low, expected.ov);
        for (unsigned j = 0; j < n; ++j) {
            fprintf(stderr, "%05x ", decoded[j].tag);
            for (unsigned k = 0; k < decoded[j].size; ++k) fprintf(stderr, "%02x", decoded[j].original[k]);
            fputc('\n', stderr);
        }
        abort();
    }
    // Complete buffers are compared after every graph. Compare all
    // touched ranges here as well so a later write cannot mask a bug.
    const uint32_t bases[] = {s->r[RS_SI], s->r[RS_DI], s->r[RS_BP]};
    for (unsigned i = 0; i < 3; ++i) for (int d = -16; d < 32; ++d) {
        uint32_t p = bases[i] + d;
        if (rs_paged_path(g.path))
            p = pages[(p >> 12) & RS_TLB_MASK].physical + (p & 4095);
        if (p < RS_LOW_SIZE) assert(reference[p] == actual[p]);
    }
}

static void emit(uint8_t *p, unsigned *n, uint8_t v)
{
    assert(*n < RS_MAX_BYTES);
    p[(*n)++] = v;
}
#define BYTE(v) emit(bytes, &m, (uint8_t)(v))

static unsigned registers(void)
{
    return 0xc0 | ((random32() & 3) << 3) | (random32() & 3);
}

static uint8_t alu(bool memory)
{
    unsigned op = random32() % 10;
    if (op < 8) return (op << 3) | (random32() & 2) |
                       ((op == RS_ADC || op == RS_SBB) ? 1 : (random32() & 1));
    return (op == 8 || !memory ? 0x84 : 0x88) | (random32() & 1);
}

// A small caller and callee. Preserve a flag producer across
// an SS guard, adjust SP with RET n, and alternate the predicted
// continuation with a legal but different block. Keep a loop edge
// through the caller so repeated pushes can reach a page boundary.
static unsigned procedure(uint8_t *bytes, unsigned *disp, unsigned i)
{
    unsigned m = 0;
    *disp = 2;
    if (!i) {
        BYTE(0x40);                // inc (e)ax
        BYTE(0x50 | (random32() & 7));
        BYTE(0x6a); BYTE(random32());
        BYTE(0xe8);
    } else if (i == 1) {
        BYTE(0x5b);                // pop (e)bx
        BYTE(0x66);
        BYTE(0x11); BYTE(0xda);    // adc edx,ebx
        BYTE(0xe2);                // loop caller
        *disp = 1;
    } else if (i == 2) {
        BYTE(0x4a); BYTE(0xe9);   // dec (e)dx, jump out
    } else {
        BYTE(0x55); BYTE(0x89); BYTE(0xe5); // push bp, mov bp,sp
        BYTE(0x31); BYTE(0xc3);             // xor bx,ax
        BYTE(0x5d);                         // pop bp
        BYTE(0xc2); BYTE(2); BYTE(0);
        *disp = 0;
    }
    for (unsigned j = 0; j < *disp; ++j) BYTE(0);
    return m;
}

static unsigned generate(uint8_t *bytes, unsigned *disp, bool i386)
{
    unsigned m = 0;
    unsigned branch = random32() % 22;
    // Place CL before the first full writer. With a non-zero count
    // this can keep the OF of a different block, even after a join.
    if (random32() & 1) {
        if (random32() & 1) BYTE(0x66);
        unsigned shift = random32() & 3;
        BYTE((shift == 3 ? 0xc0 : shift == 2 ? 0xd0 : 0xd2) | (random32() & 1));
        BYTE(0xe0 | (random32() & 0x18) | (random32() & 3));
        if (shift == 3) BYTE(1 + random32() % 31);
    }
    unsigned count = 1 + random32() % 7;
    for (unsigned i = 0; i < count; ++i) {
        unsigned kind = random32() % 16;
        if (i386 && (kind == 9 || kind == 11)) kind = 8; // replace CMOV/BSWAP with SETcc
        if (kind < 5) {
            BYTE(alu(true)); BYTE(0x40 | (registers() & 0x38) | (5 + random32() % 3));
            BYTE((random32() & 31) - 16);
        } else if (kind < 8) {
            BYTE(alu(false)); BYTE(registers());
        } else if (kind == 8) {
            BYTE(0x0f); BYTE(0x92 + random32() % 6); BYTE(0xc0 | (random32() & 7));
        } else if (kind == 9) {
            BYTE(0x0f); BYTE(0x42 + random32() % 6); BYTE(registers());
        } else if (kind == 10) {
            BYTE(0x86 | (random32() & 1)); BYTE(registers());
        } else if (kind == 11) {
            BYTE(0x0f); BYTE(0xc8 | (random32() & 3));
        } else if (kind == 12) {
            BYTE(0x0f); BYTE(0xb6 | (random32() & 9)); BYTE((registers() & 0x38) | 6);
        } else if (kind == 13) {
            BYTE(0x8d); BYTE((registers() & 0x38) | 4); BYTE(0x88);
        } else if (kind == 14) BYTE(0x90);
        else BYTE(0x40 | (random32() & 11));
    }
    if (branch < 16) {
        if (branch < 2 || branch >= 8) {
            unsigned width = random32() % 3;
            if (width == 1) BYTE(0x66);
            if (random32() % 3 == 0) BYTE(0x40 | (random32() & 11));
            else {
                static const uint8_t ops[] = {0, 8, 0x20, 0x28, 0x30, 0x38, 0x84, 0xf6};
                unsigned op = ops[random32() % sizeof(ops)];
                BYTE(op | !!width);
                BYTE(op == 0xf6 ? (0xd8 | (random32() & 3)) : registers());
            }
        }
        if (random32() & 1) { BYTE(0x89); BYTE(0x1f); } // guard after flag producer
        BYTE(0x0f); BYTE(0x80 | branch);
        *disp = 4;
    } else if (branch < 20) {
        if (random32() & 1) BYTE(0x67);
        BYTE(0xe0 | (branch & 3));
        *disp = 1;
    } else {
        BYTE(0xe9);
        *disp = 4;
    }
    for (unsigned i = 0; i < *disp; i++) BYTE(0);
    return m;
}

static unsigned generate16(uint8_t *bytes, unsigned *disp)
{
    unsigned m = 0, n = random32() % 6 + 1;
    for (unsigned i = 0; i < n; i++) {
        unsigned kind = random32() % 11;
        if (kind < 6) {
            static const uint8_t prefix[6] = {0x26, 0x2e, 0x36, 0x3e, 0x64, 0x65};
            unsigned op = alu(true);
            if (random32() & 1) BYTE(prefix[random32() % 6]);
            if ((op >> 3) == RS_ADC || (op >> 3) == RS_SBB || (random32() & 1)) BYTE(0x66);
            bool wide = !(random32() & 7);
            if (wide) BYTE(0x67);
            BYTE(op);
            BYTE(0x40 | (registers() & 0x38) | (wide ? (5 + random32() % 3) : (random32() & 7)));
            BYTE((random32() & 31) - 16);
        } else if (kind == 6) {
            BYTE(0x8d); BYTE((registers() & 0x38) | (random32() & 3));
        } else if (kind == 7) {
            BYTE(0x0f); BYTE(0xb6); BYTE((registers() & 0x38) | 4);
        } else if (kind == 8) {
            BYTE(0x86 | (random32() & 1)); BYTE(registers());
        } else if (kind == 9) {
            BYTE(0xd1); BYTE(0xe0 | (random32() & 0x18) | (random32() & 3));
        } else BYTE(0x40 | (random32() & 11));
    }
    unsigned branch = random32() % 22;
    if (branch < 16) {
        BYTE(0x38 | (random32() & 1)); BYTE(registers());
        if (random32() & 1) { BYTE(0x89); BYTE(0x1d); }
        BYTE(0x0f); BYTE(0x80 | branch);
        *disp = 2;
    } else if (branch < 20) {
        if (random32() & 1) BYTE(0x67);
        BYTE(0xe0 | (branch & 3));
        *disp = 1;
    } else {
        BYTE(0xe9);
        *disp = 2;
    }
    for (unsigned i = 0; i < *disp; ++i) BYTE(0);
    return m;
}

// The root can be on a detour, not the loop header. Follow the
// shorter of the two paths independently of graph storage order.
static void counted_graph(void)
{
    static const uint8_t codelets[][6] = {
        {0x85,0xc9,0x74,3},              // test ecx, ecx; jz tail
        {0x4b,0xeb,0},                   // dec ebx; jmp tail
        {0x46,0x83,0xfe,31,0x76,0xf3},   // inc esi; cmp esi,31; jbe head
    };
    const unsigned sizes[] = {4,3,6};
    RSBlock b[3] = {0};
    uint32_t pc = BASE;
    for (unsigned i = 0; i < 3; i++) {
        b[i].tag = pc;
        rs_decode_block(b+i, codelets[i], sizes[i], RS_AS32 | RS_OP32);
        assert(b[i].size == sizes[i] && rs_lower_chain(b+i, &code, RS_USER));
        pc += sizes[i];
    }
    const RSBlock *paths[] = {b+1,b+2,b};
    unsigned first = b[0].op[0].cycles + 7;
    unsigned alt = b[0].op[0].cycles + b[0].op[1].cycles + b[1].op[0].cycles + 7;
    unsigned tail = b[2].op[0].cycles + b[2].op[1].cycles + 7;
    assert(first < alt);
    assert(rs_lower_region(paths, 3, &g, &code));
    assert(g.repeat.period == first + tail && g.header == BASE);
    assert(!g.repeat.down && g.repeat.reg == RS_SI && g.repeat.limit == 32);
    // When the shortcut exits the region, only the detour returns.
    b[0].op[1].imm = 100;
    assert(rs_lower_region(paths, 3, &g, &code));
    assert(g.repeat.period == alt + tail);
    assert(rs_lower_region(paths+1, 2, &g, &code) && !g.repeat.period);
    b[0].op[1].imm = 3;
    b[2].op[0].dst = RS_CX;
    assert(rs_lower_region(paths, 3, &g, &code) && !g.repeat.period);
}

// Exercise IDs above 127, all graph slots, the last branch and the
// largest supported byte span. The final branch exits either way.
static void full_graph(void)
{
    RSBlock body[RS_REGION_NODES] = {0};
    const RSBlock *all[RS_REGION_NODES];
    unsigned pc = BASE;
    for (unsigned j = 0; j < RS_REGION_NODES; ++j) {
        RSBlock *b = body + j;
        b->tag = pc;
        all[j] = b;
        unsigned count = RS_REGION_OPS / RS_REGION_NODES + (j < RS_REGION_OPS % RS_REGION_NODES);
        uint8_t stream[32];
        memset(stream, 0x90, sizeof(stream));
        stream[count-2] = 0x48; // dec eax
        if (j + 1 == RS_REGION_NODES) {
            stream[count-1] = 0x75; // jnz +10h
            stream[count] = 16;
            rs_decode_block(b, stream, count + 1, 3);
        } else {
            unsigned next = j + 2 == RS_REGION_NODES
                ? BASE + RS_REGION_BYTES - (RS_REGION_OPS / RS_REGION_NODES + 1)
                : pc + 16;
            stream[count-1] = 0xe9;
            uint32_t d = next - (pc + count + 4);
            memcpy(stream + count, &d, 4);
            rs_decode_block(b, stream, count + 4, 3);
            assert(pc + b->size + b->op[count-1].imm == next);
            pc = next;
        }
        assert(b->count == count && rs_lower_chain(b, &code, RS_FLAT));
    }
    assert(rs_lower_region(all, RS_REGION_NODES, &g, &code));
    assert(g.span == RS_REGION_BYTES);
    RSNative run = rs_host_publish(code.words, code.bytes);
    assert(run);
    for (unsigned extra = 0; extra < 2; ++extra) {
        RSChain x = {0};
        x.frame.budget = 10000;
        x.frame.r[0] = RS_REGION_NODES + extra;
        x.frame.carry = 1;
        run(&x);
        assert(x.visits == RS_REGION_NODES && x.writer == RS_REGION_OPS - 1);
        assert(x.last == RS_REGION_OPS + extra * RS_REGION_TAKEN);
        RSFlags f = {1,0};
        uint32_t prev = 0, next = 0;
        const RSOp *op = rs_region_finish(&g, &x, &next, &prev, &f);
        assert(op && op->kind == RS_JCC && prev == BASE + RS_REGION_BYTES - 2);
        assert(next == prev + 2 + extra * 16);
        assert((f.low & RS_CF) && !!(f.low & RS_ZF) == !extra);
    }
    // Stop one cycle before, exactly at, and one cycle after
    // admission at every edge. The last branch may overdraw the
    // balance. A timeout must refund the entire next node's reserve.
    int elapsed = 0;
    unsigned retired = 0;
    for (unsigned j = 0; j < RS_REGION_NODES; ++j) {
        const RSBlock *b = all[j];
        int prefix = 0;
        for (unsigned i = 0; i + 1 < b->count; ++i) prefix += b->op[i].cycles;
        int edge = (int)rs_branch_cost(b->op + b->count - 1);
        assert(edge > 1 && prefix + 1 == b->plan.minimum);
        for (int t = 0; t <= 2; ++t) {
            RSChain x = {0};
            x.frame.budget = elapsed + prefix + t;
            x.frame.r[0] = RS_REGION_NODES + 1;
            run(&x);
            assert(x.visits == j + (t != 0));
            assert(x.frame.r[0] == RS_REGION_NODES + 1 - x.visits);
            assert(x.frame.budget == (t ? t - edge : prefix));
            unsigned id = retired + (t ? b->count : 0);
            assert(x.last == (id ? id | RS_REGION_TAKEN : 0));
            assert(x.writer == (id ? id - 1 : 0));
        }
        elapsed += prefix + edge;
        retired += b->count;
    }
    body[RS_REGION_NODES-1].tag++;
    assert(!rs_lower_region(all, RS_REGION_NODES, &g, &code));
    body[RS_REGION_NODES-1].tag--;
    body[0].plan.path = RS_USER;
    assert(!rs_lower_region(all, RS_REGION_NODES, &g, &code)); // mixed CPL
    for (unsigned i = 0; i < RS_REGION_NODES; ++i) body[i].plan.path = RS_USER;
    assert(rs_lower_region(all, RS_REGION_NODES, &g, &code));
    for (unsigned i = 0; i < RS_REGION_NODES; ++i) body[i].tag += 4096 - RS_REGION_BYTES + 32;
    assert(!rs_lower_region(all, RS_REGION_NODES, &g, &code)); // second translation
    body[0].tag = UINT32_MAX - body[0].plan.size + 1;
    assert(!rs_region_node(body)); // wrapped fallthrough
}

static void slot_boundaries(void)
{
    RSRegion temp = {.path = RS_USER, .base = RS_NONE};
    RSOp r = {.kind = RS_MOV, .mode = RS_AS32, .width = 4, .base = RS_AX,
              .index = RS_NONE, .seg = RS_DS, .src = RS_MEM, .dst = RS_DX};
    RSOp stream[] = {r, {.kind = RS_MOV, .width = 1, .dst = 4, .src = RS_IMM}, r};
    RSLocalSlots plan;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(!plan.members); // AH changes EAX
    stream[1].kind = RS_XCHG;
    stream[1].dst = RS_BX;
    stream[1].src = 4;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(!plan.members); // XCHG BL, AH
    stream[1].src = RS_CX;
    stream[0].disp = 251;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(plan.members == 5 && plan.width[0] == 255 && plan.delta[0] == 251 && !plan.delta[2]);
    stream[0].disp++;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(!plan.members); // 256 bytes
    stream[0].disp = (uint32_t)-2;
    stream[2].dst = RS_MEM;
    stream[2].src = RS_DX;
    stream[2].width = 1;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(!plan.members); // byte-store hook at 0457h
    stream[2].width = 2;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(plan.members == 5 && plan.width[0] == 4 && plan.stores == 1 && plan.delta[2] == 2);
    temp.path = RS_V86;
    rs_local_slots(&plan, &temp, stream, 3);
    assert(!plan.members);
}

// Out-of-order and overlapping decodes may leave a large hole in
// the middle of an otherwise short aggregate. Check every emitted
// byte, regardless of which gap is chosen. Use a separate seed.
static void sparse_region(void)
{
    const uint32_t prior = seed;
    RSRegionCode e = {0};
    RSBlock b[RS_REGION_NODES] = {0};
    const RSBlock *nodes[RS_REGION_NODES];
    unsigned split = 0;
    for (unsigned j = 0; j < 4096; ++j) {
        unsigned n = 2 + random32() % (RS_REGION_NODES - 1);
        unsigned span = 2 + random32() % (RS_REGION_BYTES - 1);
        e.graph.low = 0xfffff000;
        e.graph.span = span;
        for (unsigned i = 0; i < n; ++i) {
            unsigned length = random32() % RS_MAX_BYTES + 1;
            if (length > span) length = span;
            unsigned offset = i == 0 ? span - length : i == 1 ? 0 : random32() % (span - length + 1);
            nodes[i] = b + i;
            b[i].tag = e.graph.low + offset;
            b[i].plan.size = length;
        }
        rs_region_cover(&e, nodes, n);
        assert(e.prefix && e.prefix <= e.suffix && e.suffix <= span);
        if (e.prefix < span) {
            assert(e.suffix >= e.prefix + 96 && e.suffix < span);
            ++split;
        }
        for (unsigned i = 0; i < n; ++i) {
            unsigned offset = b[i].tag - e.graph.low;
            assert(offset + b[i].plan.size <= e.prefix || offset >= e.suffix);
        }
    }
    assert(split > 512);
    seed = prior;
}

// FF /2, /4 and /6 fetch the source before a possible push. The
// target may only select a statically approved edge. In particular
// the second node can fail after a successful indirect jump.
static bool dynamic_step(const RSOp *o, RSFrame *s, RSChain *model, uint32_t *pc)
{
    uint32_t tmp, next = *pc + o->len;
    if (o->opcode == 0xc9) {
        uint32_t a = s->r[RS_BP];
        if (!translate(&a, 4, false, 0)) return false;
        s->r[RS_SP] = s->r[RS_BP] + 4;
        memcpy(&s->r[RS_BP], reference + a, 4);
    } else {
        assert(o->opcode == 0xff);
        if (o->src == RS_MEM) {
            uint32_t a = rs_frame_offset(s, o);
            if (!translate(&a, 4, false, 0)) return false;
            memcpy(&tmp, reference + a, 4);
        } else tmp = s->r[o->src];
        if (o->kind != RS_INDIRECT) {
            uint32_t a = s->r[RS_SP] - 4;
            if (!translate(&a, 4, true, 0)) return false;
            if (o->extra == 2) {
                model->prev_sp = s->r[RS_SP];
                model->recorded = 1;
            }
            memcpy(reference + a, o->extra == 2 ? &next : &tmp, 4);
            s->r[RS_SP] -= 4;
        }
        if (o->kind == RS_INDIRECT || o->extra == 2) next = tmp;
    }
    s->budget -= o->cycles;
    *pc = next;
    return true;
}

static void dynamic_edges(void)
{
    const uint32_t start = 0xf0000420, src = 0x10008000, stk = 0x10009000;
    static const struct { unsigned size; uint8_t body[12]; } variants[] = {
        {2,{0xff,0xd0}},                         // call eax
        {2,{0xff,0xd4}},                         // call esp
        {2,{0xff,0x17}},                         // call [edi]
        {4,{0xff,0x54,0x24,0xfc}},               // call [esp-4]
        {2,{0xff,0xe0}},                         // jmp eax
        {2,{0xff,0x27}},                         // jmp [edi]
        {5,{0xff,0x37,0x5b,0xff,0xd3}},          // push [edi]; pop ebx; call ebx
        {7,{0xff,0x74,0x24,0xfc,0x5b,0xff,0xd3}},
        {3,{0xc9,0xff,0xd0}},                    // leave; call eax
        {4,{0xff,0x54,0x8f,0xf0}},               // call [edi+4*ecx-16]
    };
    unsigned successes = 0, blocked = 0, misses = 0, empty = 0, partial = 0;
    for (unsigned version = 0; version < sizeof variants / sizeof *variants; ++version) {
        const uint8_t entry[] = {0x43,0xff,0xe2};
        const uint8_t tail[] = {0x46,0xc3};
        const uint8_t *body = variants[version].body;
        unsigned width = variants[version].size;
        bool jump = version == 4 || version == 5;
        uint32_t at = start + sizeof entry, dest = start + 0x100;
        uint8_t again[] = {0x49,0x75, (uint8_t)(start - (at + width + 3))};
        const uint8_t *part[] = {entry, body, tail, again};
        uint32_t tag[] = {start, at, dest, at + width};
        unsigned size[] = {sizeof entry, width, sizeof tail, sizeof again};
        RSBlock b[4] = {0};
        const RSBlock *all[] = {b, b+1, b+2, b+3};
        for (unsigned i = 0; i < 4; ++i) {
            b[i].tag = tag[i];
            rs_decode_block(b+i, part[i], size[i], RS_OP32 | RS_AS32);
            assert(b[i].size == size[i] && rs_lower_chain(b+i, &code, RS_USER));
            assert(b[i].plan.count == b[i].count);
            b[i].return_hint = i < 3 ? tag[i+1] : 0;
        }
        assert(rs_lower_region(all, 4, &g, &code) && g.stack);
        RSNative run = rs_host_publish(code.words, code.bytes);
        assert(run);
        for (unsigned trial = 0; trial < 4096; ++trial) {
            unsigned shape = trial % 32;
            map(src, shape == 4 ? 0x9000 : 0x8000, shape == 1 ? 3 : 0x31f);
            map(stk, shape == 3 ? BASE : 0x9000, shape == 2 ? 0x103 : 0x31f);
            map(start, BASE, 0x31f);
            for (unsigned i = 0; i < 10; ++i) pages[i].tag |= rs_direct_permissions(pages[i].flags);
            uint32_t target = shape == 5 ? start+20 : shape == 6 ? 0xffffffff : dest;
            uint32_t sp = stk + (shape == 3 ? (trial / 32) % 8 + 0x41d :
                                 shape == 7 ? 2 : shape == 8 ? 4097 : 0x520);
            uint32_t address = src + (shape == 9 ? 4094 : 0x51c);
            memset(reference+0x8000, 0, 8192);
            for (unsigned i = 0; i < 4; i++) {
                memcpy(reference + 0x851c - 4*i, &target, 4);
                memcpy(reference + 0x951c - 4*i, &target, 4);
            }
            if (jump) memcpy(reference+0x9520, tag+3, 4);
            memcpy(actual+0x8000, reference+0x8000, 8192);
            RSChain x = {.code=actual+CODE, .ram=pages};
            x.frame.r[RS_SP] = version == 1 ? target : sp;
            x.frame.r[RS_BP] = shape == 10 ? stk+4095 : sp-4;
            x.frame.r[RS_CX] = 4;
            x.frame.r[RS_AX] = target;
            x.frame.r[RS_DX] = shape == 11 ? start+1 : at;
            x.frame.r[RS_DI] = address;
            x.frame.budget = (trial / 32) & 127;
            RSChain model = x;
            RSFrame *s = &model.frame;
            RSFlags f = {0}, flags = {0};
            unsigned advanced = 0;
            uint32_t pc = start, prev = 0, next = start, before = 0;
            const RSOp *last = NULL;
            for (;;) {
                unsigned j = 0;
                while (j < 4 && tag[j] != pc) ++j;
                if (j == 4 || s->budget < b[j].plan.minimum) break;
                for (unsigned i = 0; i < b[j].count; ++i) {
                    const RSOp *o = b[j].op + i;
                    uint32_t old = pc;
                    bool special = o->kind == RS_FRAME || o->kind == RS_INDIRECT;
                    if (!(special ? dynamic_step(o, s, &model, &pc) : execute(o, s, &f, &pc, &model))) {
                        blocked++;
                        if (i) ++partial;
                        else if (advanced) ++empty;
                        goto compare;
                    }
                    if (!i) ++advanced;
                    before = old;
                    last = o;
                    if (o->kind == RS_RET || o->kind == RS_INDIRECT ||
                        (o->kind == RS_FRAME && o->extra == 2)) {
                        if (pc != b[j].return_hint) { misses++; goto compare; }
                        successes++;
                    }
                }
            }
compare:
            x.ram = test_user_view(pages);
            run(&x);
            const RSOp *got = rs_region_finish(&g, &x, &next, &prev, &flags);
            assert((!got && !last) || (got && last && !memcmp(got, last, sizeof *got)));
            assert(pc == next && before == prev && x.frame.budget == s->budget);
            if (got) assert(x.visits == advanced);
            assert(f.low == flags.low && f.ov == flags.ov);
            assert(!!model.recorded == !!x.recorded && model.prev_sp == x.prev_sp);
            assert(!memcmp(x.frame.r, s->r, sizeof s->r));
            assert(!memcmp(actual + 0x8000, reference + 0x8000, 8192));
            assert(!memcmp(actual + BASE, reference + BASE, 4096));
        }
    }
    memset(pages, 0, sizeof pages);
    assert(successes && misses && blocked && empty && partial);
    printf("RS dynamic visits: %u guards before first operation, %u after a prefix\n", empty, partial);
    printf("RS dynamic edges: %u hits, %u target changes, %u rejected accesses\n",
           successes, misses, blocked);
}

// A nonterminal FF /6 must not reuse the register holding a signed
// branch decision made before the two address guards.
static void push_before_branch(void)
{
    static const uint8_t cmp[] = {0x83,0xf8,0, 0xff,0x37, 0x7c,2};
    static const uint8_t pop[] = {0x5a,0x41,0x46};
    RSBlock b[2] = {{.tag=0xf0000420},{.tag=0xf0000429}};
    const RSBlock *parts[] = {b, b+1};
    rs_decode_block(b, cmp, sizeof cmp, RS_OP32 | RS_AS32);
    rs_decode_block(b+1, pop, sizeof pop, RS_OP32 | RS_AS32);
    assert(b->count == 3 && b[1].count == 3);
    assert(rs_lower_chain(b, &code, RS_USER) && rs_lower_chain(b+1, &code, RS_USER));
    assert(rs_lower_region(parts, 2, &g, &code));
    RSNative run = rs_host_publish(code.words, code.bytes);
    assert(run);
    map(0x10008000, 0x8000, 0x31f);
    pages[8].tag |= rs_direct_permissions(pages[8].flags);
    for (unsigned t = 0; t < 4; ++t) {
        uint32_t value = t & 1;
        memcpy(actual + 0x8110, &value, 4);
        RSChain x = {.code=actual+CODE, .ram=pages};
        x.frame.r[RS_AX] = t & 2 ? UINT32_MAX : 1;
        x.frame.r[RS_SP] = 0x10008200;
        x.frame.r[RS_DI] = 0x10008110;
        x.frame.budget = 100;
        x.ram = test_user_view(pages);
        run(&x);
        assert(x.frame.r[RS_CX] == (t >> 1));
        assert(x.frame.r[RS_DX] == (t & 2 ? value : 0));
        assert(x.frame.r[RS_SP] == (t & 2 ? 0x10008200u : 0x100081fcu));
    }
    memset(pages, 0, sizeof pages);
}

int main(int argc, char **argv)
{
    unsigned requested = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 200000;
    if (argc > 2) seed = (unsigned)strtoul(argv[2], NULL, 0);
    assert(requested && seed && rs_host_can_compile());
    sparse_region();
    dynamic_edges();
    push_before_branch();
    slot_boundaries();
    counted_graph();
    full_graph();
    uint8_t bytes[NODES][RS_MAX_BYTES];
    unsigned size[NODES], disp[NODES], cases = 0, graphs = 0;
    for (unsigned i = 0; i < RS_LOW_SIZE; ++i) reference[i] = actual[i] = (uint8_t)random32();
    while (cases < requested) {
        RSPath path = (RSPath)(RS_REAL + (graphs + skipped) % 6);
        uint32_t base = !rs_paged_path(path) ? BASE : path == RS_V86 ? 0x80420 : 0xf0000420;
        bool call = path < RS_FLAT && random32() % 3 == 0;
        bool i386 = ((graphs + skipped) / 6) & 1;
        unsigned n = call ? 4 : 2 + random32() % (NODES - 1), pc = base;
        for (unsigned j = 0; j < n; j++) {
            size[j] = call ? procedure(bytes[j], disp+j, j) :
                      path < RS_FLAT ? generate16(bytes[j], disp+j) : generate(bytes[j], disp+j, i386);
            nodes[j] = decoded+j;
            decoded[j].tag = pc;
            pc += size[j];
        }
        for (unsigned j = 0; j < n; ++j) {
            RSBlock *b = decoded+j;
            unsigned dst = random32() % (n+1);
            if (call) dst = j == 0 ? 3 : j == 1 ? 0 : j == 2 ? n : (random32() & 1) ? 1 : 2;
            uint32_t target = dst == n ? pc : decoded[dst].tag;
            uint32_t delta = target - b->tag - size[j];
            if (disp[j] == 1 && delta + 128 >= 256u) delta = 0u - size[j];
            memcpy(bytes[j] + size[j] - disp[j], &delta, disp[j]);
            unsigned mode = path < RS_FLAT ? 0 : RS_OP32 | RS_AS32;
            rs_decode_block(b, bytes[j], size[j], mode | (i386 ? RS_386 : 0));
            assert(rs_lower_chain(b, &code, path) && b->plan.count == b->count);
            assert(rs_region_node(b));
            if (call && j == 3) b->return_hint = target;
        }
        if (!rs_lower_region(nodes, n, &g, &code)) { ++skipped; continue; }
        for (unsigned j = 0; j < n; ++j)
            rs_local_slots(local + j, &g, decoded[j].op, decoded[j].plan.count);
        assert(g.low == base && g.span == pc - base && g.path == path);
        RSNative run = rs_host_publish(code.words, code.bytes);
        assert(run);
        for (unsigned i = 0; i < TRIALS && cases < requested; ++i) {
            compare(run, n, graphs, i);
            ++cases;
        }
        assert(!memcmp(reference, actual, sizeof(reference)));
        graphs++;
    }
    assert(skipped < graphs);
    if (cases >= 20000) assert(paged[0] && paged[1] && paged[2] && denied && aliases && changed);
    if (cases >= 20000) assert(segmented[0] && segmented[1] && limits && overlaps);
    if (cases >= 20000) assert(pushes && pops && calls && returns && different && predicted && stack_guards);
    if (cases >= 200000) assert(heads && members && rejected && split_pages && before_write);
    if (cases >= 20000) assert(worker_steps > cases && worker_ram && worker_denied);
    printf("Worker edge steps=%u RAM=%u denied=%u\n", worker_steps, worker_ram, worker_denied);
    printf("Local page checks=%u reused=%u rejected=%u split=%u before_write=%u\n",
           heads, members, rejected, split_pages, before_write);
    printf("Stack pushes=%u pops=%u calls=%u returns=%u matched=%u mismatched=%u guards=%u\n",
           pushes, pops, calls, returns, predicted, different, stack_guards);
    printf("Segmented frames real=%u V86=%u, limits=%u code overlaps=%u IP wraps=%u\n",
           segmented[0], segmented[1], limits, overlaps, wrapped);
    printf("Paged frames user=%u super=%u WP=%u, denied=%u physical aliases=%u remaps=%u\n",
           paged[0], paged[1], paged[2], denied, aliases, changed);
    printf("PASS %u graphs, %u frames, %u nodes, %u backedges, %u data reads, %u stores, "
           "%u guards (%u at joins), %u deadlines, %u invariant (%u declined), %u skipped\n",
           graphs, cases, edges, loops, reads, writes, guards, split, deadlines, saved, bypass, skipped);
    return 0;
}
