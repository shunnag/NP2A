// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Generate small control-flow graphs from actual x86 bytes. Compare
// direct Arm branches against one-at-a-time RS semantics, including
// partial progress, exact cycle debt, high bytes and lazy flag exits.
#include "region.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BASE = 0x18000, NODES = 9, TRIALS = 64 };
static RSBlock decoded[NODES];
static const RSBlock *nodes[NODES];
static RSRegion g;
static RSCode code;
static uint8_t reference[RS_LOW_SIZE], actual[RS_LOW_SIZE];
static uint32_t seed = 0x9821babe;
static unsigned edges, reads, writes, guards, split, skipped, loops, deadlines, saved, bypass;

static uint32_t random32(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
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

static bool execute(const RSOp *o, RSFrame *s, RSFlags *f, uint32_t *pc)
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
    } else if (k != RS_NOP) {
        unsigned sw = rs_src_width(o);
        uint32_t addr = o->disp, data = 0;
        if (o->base < 8) addr += s->r[o->base];
        if (o->index < 8) addr += s->r[o->index] << o->scale;
        if (!(o->mode & RS_AS32)) addr &= 65535;
        if (rs_memory(o)) {
            if (addr > RS_LOW_SIZE - 4 || (rs_stores(o) &&
                ((addr == 0x457 && w == 1) || (addr >= BASE - 3 && addr < BASE + g.span)))) {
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

static const RSOp *scalar(unsigned n, RSFrame *s, RSFlags *f, uint32_t *pc, uint32_t *prev)
{
    const RSOp *last = NULL;
    for (;;) {
        unsigned j = 0;
        while (j < n && decoded[j].tag != *pc) ++j;
        if (j == n) return last;
        const RSBlock *b = decoded + j;
        if (s->budget < b->plan.minimum) { deadlines++; return last; }
        edges++;
        for (unsigned i = 0; i < b->plan.count; ++i) {
            const RSOp *o = b->op + i;
            uint32_t p = *pc;
            if (!execute(o, s, f, pc)) {
                if (last && !i) split++;
                return last;
            }
            last = o;
            *prev = p;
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
    s->r[RS_CX] = (s->r[RS_CX] & 0xffffff00u) | trial;
    s->budget = trial == 0 ? 1 : trial == 1 ? decoded[0].plan.minimum : random32() % 1400 + 1;
    RSFlags f = {random32() & 255, (random32() & 1) << 7};
    x.overflow = f.ov;
    s->carry = f.low & RS_CF;
    s->zero_value = !(f.low & RS_ZF);
    RSFrame ref = *s;
    RSFlags expected = f;
    uint32_t before = BASE, next = BASE, prev = 0, previous = 0;
    const RSOp *last = NULL;
    if (entry_ok(s, n)) last = scalar(n, &ref, &expected, &before, &previous);
    else bypass++;
    run(&x);
    const RSOp *got = rs_region_finish(&g, &x, &next, &prev, &f);
    bool same = next == before && previous == prev && ref.budget == s->budget &&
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

static unsigned generate(uint8_t *bytes, unsigned *disp)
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
    body[RS_REGION_NODES-1].tag++;
    assert(!rs_lower_region(all, RS_REGION_NODES, &g, &code));
}

int main(int argc, char **argv)
{
    unsigned requested = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 200000;
    if (argc > 2) seed = (unsigned)strtoul(argv[2], NULL, 0);
    assert(requested && seed && rs_host_can_compile());
    full_graph();
    uint8_t bytes[NODES][RS_MAX_BYTES];
    unsigned size[NODES], disp[NODES], cases = 0, graphs = 0;
    for (unsigned i = 0; i < RS_LOW_SIZE; ++i) reference[i] = actual[i] = (uint8_t)random32();
    while (cases < requested) {
        unsigned n = 2 + random32() % (NODES - 1), pc = BASE;
        for (unsigned j = 0; j < n; j++) {
            size[j] = generate(bytes[j], disp+j);
            nodes[j] = decoded+j;
            decoded[j].tag = pc;
            pc += size[j];
        }
        for (unsigned j = 0; j < n; ++j) {
            RSBlock *b = decoded+j;
            unsigned dst = random32() % (n+1);
            uint32_t target = dst == n ? pc : decoded[dst].tag;
            uint32_t delta = target - b->tag - size[j];
            if (disp[j] == 1 && delta + 128 >= 256u) delta = 0u - size[j];
            memcpy(bytes[j] + size[j] - disp[j], &delta, disp[j]);
            rs_decode_block(b, bytes[j], size[j], RS_OP32 | RS_AS32);
            assert(rs_lower_chain(b, &code, RS_FLAT) && b->plan.count == b->count);
            assert(rs_region_node(b));
        }
        if (!rs_lower_region(nodes, n, &g, &code)) { ++skipped; continue; }
        assert(g.low == BASE && g.span == pc - BASE);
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
    printf("PASS %u graphs, %u frames, %u nodes, %u backedges, %u data reads, %u stores, "
           "%u guards (%u at joins), %u deadlines, %u invariant (%u declined), %u skipped\n",
           graphs, cases, edges, loops, reads, writes, guards, split, deadlines, saved, bypass, skipped);
    return 0;
}
