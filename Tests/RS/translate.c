// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Differential test. The oracle walks each IR instruction including
// internal branches. It does not use the flag liveness or Arm emitter.
#include "region_edge.h"
#include "cache.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "user-map.h"

RSBlock rs_blocks[RS_ENTRIES], rs_victims[RS_VICTIMS];

static void identity(void)
{
    // Match every legal instruction span including unaligned starts and
    // page ends. A one-byte self-modification anywhere must invalidate it.
    RSBlock block = {0};
    unsigned checked = 0;
    for (unsigned n = 1; n <= RS_MAX_BYTES; ++n) {
        block.size = n;
        for (unsigned i = 0; i < n; ++i) block.original[i] = 131 * i + n;
        for (unsigned offset = 0; offset < 16; ++offset) {
            // The sanitizer redzone starts at the very next byte.
            uint8_t *allocation = malloc(offset + n);
            assert(allocation);
            uint8_t *code = allocation + offset;
            memcpy(code, block.original, n);
            assert(rs_same(&block, code));
            assert(rs_same_span(code, block.original, n));
            for (unsigned i = 0; i < n; ++i) {
                code[i] ^= 1u << (i & 7);
                assert(!rs_same(&block, code));
                assert(!rs_same_span(code, block.original, n));
                code[i] = block.original[i];
                ++checked;
            }
            free(allocation);
        }
    }
    // End the allocation at the limit of the direct fetch. Bytes
    // between the block and that limit must not affect identity.
    unsigned windows = 0;
    for (unsigned i = 0; i < sizeof block.original; ++i) block.original[i] = 31 * i + 11;
    for (unsigned n = 0; n <= RS_MAX_BYTES; ++n) {
        block.size = n;
        for (unsigned room = 0; room <= RS_MAX_BYTES + 32; ++room) {
            unsigned offset = 1 + ((room + n) & 15);
            uint8_t *buf = malloc(room + offset);
            assert(buf);
            uint8_t *code = buf + offset;
            if (n && n <= room) {
                memset(code, 0, room);
                memcpy(code, block.original, n);
                assert(rs_same_window(&block, code, room));
                for (unsigned j = 0; j < room; ++j) {
                    code[j] ^= 1u << (j % 8);
                    assert(rs_same_window(&block, code, room) == (j >= n));
                    code[j] ^= 1u << (j % 8);
                    ++windows;
                }
            } else assert(!rs_same_window(&block, code, room));
            free(buf);
        }
    }
    // The earlier edit must win even when both vectors differ in
    // the same lane, or only the second edit is outside the block.
    uint8_t bytes[32];
    unsigned pairs = 0;
    memcpy(bytes, block.original, sizeof bytes);
    for (unsigned i = 0; i < sizeof bytes; ++i) {
        bytes[i] ^= 0x80;
        for (unsigned j = i + 1; j < sizeof bytes; ++j) {
            bytes[j] ^= 1;
            for (unsigned n = 1; n <= sizeof bytes; ++n) {
                block.size = n;
                assert(rs_same_window(&block, bytes, sizeof bytes) == (i >= n));
                ++pairs;
            }
            bytes[j] ^= 1;
        }
        bytes[i] ^= 0x80;
    }
    printf("User window: %u single edits, %u paired edits and ignored tails OK\n", windows, pairs);
    // Regions may cover more than one block. Include the fallback
    // through the maximum even if RS_MAX_BYTES changes in the future.
    uint8_t original[RS_REGION_BYTES];
    memset(original, 0xa5, sizeof(original));
    for (unsigned n = RS_MAX_BYTES + 1; n <= RS_REGION_BYTES; ++n) {
        uint8_t *code = malloc(n);
        assert(code);
        memcpy(code, original, n);
        assert(rs_same_span(code, original, n));
        for (unsigned i = 0; i < n; ++i) {
            code[i] ^= 1u << (i & 7);
            assert(!rs_same_span(code, original, n));
            code[i] = original[i];
            ++checked;
        }
        free(code);
    }
    printf("Code identity: %u single-byte changes in blocks and regions OK\n", checked);
}

static void collisions(void)
{
    // A one-op collision should not copy 23 stale operations. Check both
    // endpoints as well as the plan, firmware guard and RET hint.
    for (unsigned n = 0; n <= RS_MAX_OPS; ++n) {
        RSBlock src = {.count = n, .padding = true, .return_hint = 0xfff01234,
                       .plan = {.generation = 197, .count = n}};
        RSBlock dst = {0};
        for (unsigned i = 0; i < RS_MAX_OPS; ++i) src.op[i].imm = 0x12340000 + i;
        rs_copy_block(&dst, &src);
        assert(dst.count == n && dst.padding && dst.return_hint == src.return_hint);
        assert(dst.plan.generation == 197 && dst.plan.count == n);
        for (unsigned i = 0; i < RS_MAX_OPS; ++i)
            assert(dst.op[i].imm == (i < n ? src.op[i].imm : 0));
    }
    const uint8_t code[] = {0xb8,0x2a,0,0,0}, modified[] = {0xb8,0x2b,0,0,0};
    uint32_t a = 0x1234, b = a ^ ((uint32_t)RS_ENTRIES << 12);
    RSBlock *hot = rs_slot(a);
    assert(hot == rs_slot(b) && rs_victim(a) != rs_victim(b));
    hot->tag = a;
    rs_decode_block(hot, code, sizeof(code), 3);
    hot->heat = 7;
    assert(!rs_recover(hot, code, sizeof(code), b, 3));
    hot->tag = b;
    rs_decode_block(hot, modified, sizeof(modified), 3);
    hot->heat = 6;
    assert(!rs_recover(hot, modified, sizeof(modified), a, 3));
    assert(!rs_recover(hot, code, sizeof(code)-1, a, 3));
    assert(!rs_recover(hot, code, sizeof(code), a, 0));
    assert(rs_recover(hot, code, sizeof(code), a, 3));
    assert(hot->tag == a && hot->heat == 7 && hot->op[0].imm == 42);
    assert(!rs_recover(hot, modified, sizeof(modified), a, 3));
    assert(rs_recover(hot, modified, sizeof(modified), b, 3));
    assert(hot->tag == b && hot->heat == 6 && hot->op[0].imm == 43);

    // Both hashes collide. Neither half of a swap can be overwritten
    // before the other is copied.
    uint32_t c = 0;
    for (uint32_t i = 1; i < (1u << (32 - RS_INDEX_BITS)); ++i) {
        // Invert key ^ (key >> 12) with the same low index bits.
        uint32_t d = i << RS_INDEX_BITS;
        c = b ^ d ^ (d >> 12) ^ (d >> 24);
        if (rs_victim(b) == rs_victim(c)) break;
    }
    assert(hot == rs_slot(c) && rs_victim(b) == rs_victim(c));
    assert(!rs_recover(hot, code, sizeof(code), c, 3));
    hot->tag = c;
    rs_decode_block(hot, code, sizeof(code), 3);
    hot->heat = 8;
    for (int i = 0; i < 64; ++i) {
        assert(rs_recover(hot, modified, sizeof(modified), b, 3));
        assert(hot->tag == b && hot->heat == 6 && hot->op[0].imm == 43);
        assert(rs_recover(hot, code, sizeof(code), c, 3));
        assert(hot->tag == c && hot->heat == 8 && hot->op[0].imm == 42);
    }

    // Two physical pages alternately back the same linear PC. Change
    // only an immediate, then try a shorter CS, a different default
    // size and a third byte stream. No stale native entry is eligible.
    assert(!rs_recover(hot, modified, sizeof(modified), c, 3));
    rs_decode_block(hot, modified, sizeof(modified), 3);
    hot->heat = 2;
    for (int i = 0; i < 64; ++i) {
        RSBlock *other = rs_recover(hot, code, sizeof(code), c, 3);
        assert(other == rs_victim(c) && other->heat == 8 && other->op[0].imm == 42);
        assert(hot->heat == 2 && hot->op[0].imm == 43);
    }
    hot->heat = 0; // keep the older page for each rejection
    assert(!rs_recover(hot, code, sizeof(code) - 1, c, 3));
    assert(!rs_recover(hot, code, sizeof(code), c, 0));
    assert(!rs_recover(hot, (uint8_t[]){0xb8,0x2a,0,0,1}, sizeof(code), c, 3));
    RSOp op;
    const uint8_t invalidate[] = { 0x0f, 0x01, 0x7c, 0x8d, 0xf8 };
    assert(rs_decode(&op, invalidate, sizeof(invalidate), 3) == 5);
    assert(op.kind == RS_INVLPG && op.seg == RS_SS && op.base == RS_BP &&
           op.index == RS_CX && op.scale == 2 && op.disp == (uint32_t)-8 &&
           !rs_memory(&op));
    assert(rs_decode(&op, invalidate, 4, 3) == 1 && op.kind == RS_SERVICE);
    assert(rs_decode(&op, (uint8_t[]){0x0f, 0x01, 0xf9}, 3, 3) == 1 &&
           op.kind == RS_SERVICE); // RDTSCP, not INVLPG
}

static uint32_t seed = 0x21520001;
static unsigned next(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}

static uint32_t get(RSFrame *s, unsigned reg, unsigned w)
{
    if (w == 1 && reg >= 4) return (s->r[reg-4] >> 8) & 255;
    return s->r[reg] & rs_mask(w);
}

static void set(RSFrame *s, unsigned reg, unsigned w, uint32_t value)
{
    if (w == 1 && reg >= 4) {
        s->r[reg-4] = (s->r[reg-4] & ~0xff00u) | ((value & 255) << 8);
    } else s->r[reg] = (s->r[reg] & ~rs_mask(w)) | (value & rs_mask(w));
}

static uint32_t address(RSFrame *s, const RSOp *op)
{
    uint32_t d = op->disp;
    if (op->base < 8) d += s->r[op->base];
    if (op->index < 8) d += s->r[op->index] << op->scale;
    return op->mode & RS_AS32 ? d : d & 65535;
}

static void oracle(const RSBlock *b, RSFrame *s, RSFlags *f)
{
    const RSPlan *p = &b->plan;
    for (;;) {
        unsigned index[RS_MAX_OPS] = {0};
        uintptr_t first = 0;
        for (unsigned i = 0; i < p->nmem; i++) {
            unsigned j = p->memory[i];
            uint32_t addr = address(s, &b->op[j]);
            RSWindow win = s->window[i];
            if (addr - win.first > win.span) return;
            if (p->promoted) {
                uintptr_t host = win.bias + addr;
                if (!i) first = host;
                int32_t d = (int32_t)(b->op[j].disp - b->op[p->memory[0]].disp);
                if (host != first + d) return;
            }
            index[j] = i;
        }
        if (p->video) s->budget -= (int32_t)s->waits;
        int start = s->budget;
        ++s->iterations;
        s->taken = 0;
        for (unsigned i = 0; i < p->count; i++) {
            const RSOp *o = &b->op[i];
            unsigned k = o->kind, w = o->width, sw = rs_src_width(o);
            if (k >= RS_JMP) {
                if (i + 1 == p->count && !p->escape) {
                    // The serial SMP tail must fall short of this branch,
                    // even when internal jumps skipped expensive loads.
                    assert(start - s->budget >= p->prefix && start - s->budget < p->minimum);
                }
                bool take = true;
                unsigned aw = o->mode & RS_AS32 ? 4 : 2;
                unsigned cx = get(s, RS_CX, aw);
                if (k == RS_JCC) take = rs_condition(o->cc, *f);
                if (k == RS_JCXZ) take = !cx;
                if (k == RS_LOOP) {
                    set(s, RS_CX, aw, cx - 1);
                    take = cx != 1 && (o->cc == 2 || !!(f->low & RS_ZF) == o->cc);
                }
                s->budget -= take ? rs_branch_cost(o) : o->cycles;
                if (p->escape && i == p->escape && take) {
                    s->taken = RS_ESCAPE;
                    return;
                }
                if (i == p->count - 1) s->taken = take;
                else if (take) {
                    unsigned bytes = o->imm;
                    while (bytes) { ++i; assert(i < p->count); bytes -= b->op[i].len; }
                }
                continue;
            }
            assert(s->budget > 0);
            s->budget -= o->cycles;
            if (k == RS_NOP) continue;
            uint32_t x = 0, y = 0, v;
            uint8_t *m = NULL;
            if (rs_memory(o)) m = (uint8_t *)(s->window[index[i]].bias + address(s, o));
            if (o->dst == RS_MEM) memcpy(&x, m, w);
            else x = get(s, o->dst, w);
            if (o->src < 8) y = get(s, o->src, sw);
            else if (o->src == RS_MEM) memcpy(&y, m, sw);
            else if (o->src == RS_IMM) y = o->imm;
            if (k == RS_IMUL && o->opcode != 0x0f) x = o->imm;
            if (k == RS_CURSOR) v = y;
            else if (k == RS_LEA) v = address(s, o);
            else if (k == RS_MOVSX) v = rs_sext(y, sw);
            else if (k == RS_XCHG) { v = y; set(s, o->src, w, x); }
            else if (k == RS_CMOV) v = rs_condition(o->cc, *f) ? y : x;
            else if (k == RS_SET) v = rs_condition(o->cc, *f);
            else if (rs_is_shift(k)) v = rs_shift(o, x, y, f);
            else v = rs_alu(k, w, x, y, f);
            if (k == RS_TEST || k == RS_CMP) continue;
            if (o->dst == RS_MEM) {
                memcpy(m, &v, w);
                if (p->video && s->dirty[index[i]]) {
                    uint8_t *d = (uint8_t *)((uintptr_t)m + s->dirty[index[i]]);
                    for (unsigned j = 0; j < w; ++j) d[j] |= (uint8_t)s->plane_mask;
                }
            }
            else set(s, o->dst, w, v);
            if (k == RS_CURSOR) {
                unsigned aw = o->mode & RS_AS32 ? 4 : 2;
                set(s, o->base, aw, get(s, o->base, aw) + s->direction * w);
            }
        }
        if (!s->taken || !p->loop || s->budget < p->minimum + (int)s->waits) return;
    }
}

// Put a scheduling boundary inside one conditional lap. Compare the
// suffix of this window and the prefix of the next, joined together,
// against one independent, unsplit walk of all live instructions.
static unsigned repaired, repaired_memory, repaired_branch;
static void split_lap(const RSBlock *source, const RSFrame *start, RSFlags f,
                      const uint8_t *bytes, unsigned trial)
{
    const RSPlan *p = &source->plan;
    if (source->mode != 3 || source->padding || !p->loop || !p->conditional || p->bank ||
        p->video || p->escape || p->locked || p->cursor) return;
    RSBlock b = *source;
    b.tag = 0x12345678;
    RSFrame ref = *start;
    ref.budget = p->minimum;
    RSFlags expected = f;
    RSChain x = {.frame = ref};
    uint8_t before[320], after[320];
    memcpy(before, bytes, sizeof(before));
    memcpy(after, bytes, sizeof(after));
    for (unsigned i = 0; i < p->nmem; ++i) {
        ref.window[i].bias = (uintptr_t)before - ref.window[i].first;
        x.frame.window[i].bias = (uintptr_t)after - x.frame.window[i].first;
    }
    oracle(&b, &ref, &expected);
    if (!ref.iterations) return;
    assert(ref.iterations == 1);
    unsigned cut = trial == 0 ? 1 : trial == 1 ? p->prefix : trial == 2 ? p->minimum - 1u :
                   1 + seed % p->minimum;
    x.frame.budget = cut;
    RSEdge edge = {.pc = b.tag, .flags = f};
    bool done = rs_trace_edge(&b, &x, &edge, false);
    assert(done == (x.frame.budget <= 0));
    const RSOp *last = &b.op[p->count - 1];
    // A taken branch may overdraw the first cycle it consumes.
    // Refill beyond that debt so a prefix can actually reach the
    // next entry with a positive budget, as required by prepare().
    enum { REFILL = 16 };
    x.frame.budget += (int32_t)p->minimum + REFILL - (int32_t)cut;
    if (edge.last != last) {
        assert(done && rs_trace_edge(&b, &x, &edge, true) == !!ref.taken);
    } else repaired_branch++;
    assert(edge.last == last && edge.prev == b.tag + p->size - last->len &&
           edge.pc == (ref.taken ? b.tag : b.tag + p->size));
    assert(x.frame.budget == ref.budget + REFILL && !memcmp(x.frame.r, ref.r, sizeof(ref.r)));
    assert(!memcmp(before, after, sizeof(before)) &&
           expected.low == edge.flags.low && expected.ov == edge.flags.ov);
    repaired++;
    repaired_memory += !!p->nmem;
}

static unsigned promoted, strided, imul, overflow, sign, parity, signed_compare;
static unsigned lowered, ram, video, vm_runs, vm_memory, guards, loops, instructions;
static void test(const RSBlock *b, const RSCode *code, RSVirtual *vm)
{
    RSNative fn = rs_host_publish(code->words, code->bytes);
    assert(fn);
    lowered++;
    ram += !!b->plan.nmem;
    promoted += b->plan.promoted;
    strided += b->plan.strided;
    video += b->plan.video;
    loops += b->plan.loop;
    instructions += b->plan.count;
    for (unsigned i = 0; i < b->plan.count; ++i) {
        const RSOp *o = &b->op[i];
        if (o->kind == RS_IMUL) ++imul;
        if (o->kind != RS_SET && o->kind != RS_CMOV && o->kind != RS_JCC) continue;
        if (o->cc < 2) ++overflow;
        else if (o->cc >= 12) ++signed_compare;
        else if (o->cc >= 10) ++parity;
        else if (o->cc >= 8) ++sign;
    }
    for (int n = 0; n < 5; ++n) {
        uint8_t reference[320], actual[320], marks[320] = {0}, expected[320] = {0};
        for (unsigned i = 0; i < sizeof(reference); ++i) actual[i] = reference[i] = next();
        RSFrame s = { .budget = b->plan.minimum + (n == 0 ? 0 : next() % 2400) };
        for (unsigned i = 0; i < 8; ++i)
            s.r[i] = n == 1 ? 0 : n == 2 ? UINT32_MAX : next();
        RSFlags f = {next() & 255, next() & 0x800};
        s.carry = f.low & 1;
        s.direction = n & 1 ? -1 : 1;
        s.zero_value = !(f.low & RS_ZF);
        for (unsigned i = 0; i < b->plan.nmem; i++) {
            unsigned addr = address(&s, &b->op[b->plan.memory[i]]);
            unsigned off = next() % 64;
            // Exercise both coherent windows and deliberately wrong
            // alias relationships. A failed preflight cannot write RAM.
            if (b->plan.promoted && n != 2) {
                int32_t d = (int32_t)(b->op[b->plan.memory[i]].disp - b->op[b->plan.memory[0]].disp);
                if (d >= -32 && d <= 32) off = 63 + d;
            }
            if (addr < off) off = addr;
            unsigned first = addr - off;
            s.window[i] = rs_window((uintptr_t)actual - first, first, n == 4 ? 0 : 245);
        }
        if (b->plan.video) {
            s.waits = next() % 96;
            s.budget += s.waits;
            s.plane_mask = (next() & 1) ? 0x01010101 : 0x02020202;
            for (unsigned i = 0; i < b->plan.nmem; ++i) {
                if (next() & 1) s.dirty[i] = (uintptr_t)marks - (uintptr_t)actual;
            }
        }
        split_lap(b, &s, f, actual, n);
        RSFrame t = s;
        for (unsigned i = 0; i < b->plan.nmem; ++i)
            if (s.dirty[i]) t.dirty[i] = (uintptr_t)expected - (uintptr_t)reference;
        for (unsigned i = 0; i < b->plan.nmem; i++)
            t.window[i].bias = (uintptr_t)reference - t.window[i].first;
        RSFlags want = f;
        oracle(b, &t, &want);
        if (!t.iterations) ++guards;
        if (vm && b->plan.nmem && !b->plan.video && !b->plan.locked && n == 3) {
            assert(rs_vm_memory(vm, code->words, code->bytes, b, &s));
            ++vm_memory;
        } else if (vm && !b->plan.nmem && n == 3) {
            assert(rs_vm_run(vm, code->words, code->bytes, &s, offsetof(RSFrame, window)));
            ++vm_runs;
        } else fn(&s);
        RSFlags got = s.iterations ? rs_trace_flags(b, &s, f) : f;
        if (memcmp(marks, expected, sizeof(marks)) || memcmp(t.r, s.r, sizeof(s.r)) || memcmp(actual, reference, sizeof(actual)) ||
            s.iterations != t.iterations || (s.iterations && s.taken != t.taken) ||
            t.budget != s.budget || want.low != got.low || want.ov != got.ov) {
            fprintf(stderr,"Mismatch on block %u case %d, seed %x, count %d writer %d mode %d\n",
                    lowered,n,seed,b->plan.count,b->plan.writer,b->mode);
            for (unsigned i = 0; i < b->plan.count; i++) {
                const RSOp *o = &b->op[i];
                fprintf(stderr,"%u kind %u w%u %u,%u imm %x cc%u disp %x\n",
                        i,o->kind,o->width,o->dst,o->src,o->imm,o->cc,o->disp);
            }
            for (unsigned i = 0; i < 8; i++) if (t.r[i] != s.r[i])
                fprintf(stderr,"r%u expected %x got %x\n",i,t.r[i],s.r[i]);
            fprintf(stderr,"flags %x/%x ov %x/%x budget %d/%d iter %u/%u taken %u/%u\n",
                    want.low,got.low,want.ov,got.ov,t.budget,s.budget,t.iterations,s.iterations,t.taken,s.taken);
            exit(1);
        }
    }
}

// A complete 16-bit segment can occupy the middle of a larger host
// allocation. The byte past FFFFh is accessible but must never be used.
static void strides(RSVirtual *vm)
{
    RSBlock b;
    RSCode code;
    for (int d = -1; d <= 1; d += 2) {
        uint8_t loop[] = {0x88,0x04, d < 0 ? 0x4e : 0x46, 0xe2,0xfb};
        rs_decode_block(&b, loop, sizeof(loop), 0);
        assert(rs_lower(&b, &code) && b.plan.strided);
        RSNative fn = rs_host_publish(code.words, code.bytes);
        assert(fn);
        uint8_t bytes[65536 + 64] = {0};
        RSFrame s = {.budget = 9000};
        s.r[RS_AX] = 0x5a;
        s.r[RS_SI] = 0x43210000 | (d < 0 ? 5 : 65530);
        s.r[RS_CX] = 0x9876000c;
        s.window[0] = rs_window((uintptr_t)(bytes + 32), 0, 65567);
        fn(&s);
        assert(s.iterations == 12 && !s.taken && s.r[RS_CX] == 0x98760000);
        assert(s.r[RS_SI] == (0x43210000 | (d < 0 ? 65529 : 6)));
        for (int i = -32; i < 65536 + 32; ++i)
            assert(bytes[32+i] == ((i >= 0 && i < 6) || (i >= 65530 && i <= 65535) ? 0x5a : 0));
    }

    // Each memory operand needs its own proof. A failed progression
    // must discard the partial proof for ESI from the same trace.
    uint8_t packed[] = {
        0x0f,0x28,0x06, 0x0f,0x58,0x07, 0x0f,0x29,0x03, // [ESI], [EDI], [EBX]
        0x83,0xc6,16, 0x83,0xef,8, 0x49,0x75,0xee
    };
    for (unsigned step = 8; step <= 16; step += 4) {
        packed[14] = (uint8_t)step;
        rs_decode_block(&b, packed, sizeof(packed), 3);
        assert(rs_lower_target(&b, &code, false, true, false));
        assert(b.plan.loop && b.plan.nmem == 3 && b.plan.strided == (step != 12));
        assert(b.plan.aligned_steps == (step == 8 ? 5 : step == 16 ? 7 : 0));
    }

    // MOV [base+index*scale], INC/DEC/ADD/SUB and LOOP can all
    // contribute to the step. Check narrowing, XCHG and high bytes.
    static const struct { bool fast; unsigned n; uint8_t bytes[24]; } cases[] = {
        {true,  5, {0x8b,0x04,0x8e,0xe2,0xfb}}, // -4 via ECX
        {true,  8, {0x89,0x04,0x8e,0x83,0xee,0x04,0xe2,0xf8}}, // -8
        {true, 16, {0x8b,0x04,0x8e,0x89,0x04,0x8f,0x8b,0x1a,
                    0x83,0xc6,2,0x83,0xc7,8,0xe2,0xf0}}, // -2, +4, invariant
        {true, 10, {0x89,0x1e,0x81,0xc6,0x00,0x08,0,0,0xe2,0xf6}}, // +2048
        // Only an unconditional INC may advance a pointer. A
        // conditional increment or swap of the base is not affine.
        {true, 10, {0x8b,0x06,0x85,0xc0,0x74,1,0x43,0x46,0xe2,0xf6}},
        {false, 10,{0x8b,0x06,0x85,0xc0,0x74,1,0x46,0x46,0xe2,0xf6}},
        {false, 11,{0x8b,0x06,0x85,0xc0,0x74,2,0x87,0xf3,0x46,0xe2,0xf5}},
        {false, 6, {0x8b,0x06,0x66,0x46,0xe2,0xfa}}, // INC SI, not ESI
        {false, 6, {0x8b,0x18,0xfe,0xc4,0xe2,0xfa}}, // INC AH, not ESP
        {false, 6, {0x8b,0x18,0x86,0x21,0xe2,0xfa}}, // XCHG [ECX],AH
        {false, 6, {0x8b,0x06,0x87,0xf3,0xe2,0xfa}}, // XCHG ESI,EBX
        {false, 6, {0x8b,0x04,0x8e,0x46,0xe2,0xfa}}, // -3
        {false, 6, {0x8b,0x04,0x8e,0x67,0xe2,0xfa}}, // LOOP updates only CX
    };
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        rs_decode_block(&b, cases[i].bytes, cases[i].n, 3);
        for (int v = 0; v < 2; ++v) {
            assert(rs_lower_mode(&b, &code, v) && b.plan.loop && b.plan.strided == cases[i].fast);
            for (unsigned j = 0; j < 32; ++j) test(&b, &code, vm);
            if (b.plan.locked) break;
        }
    }
}

// A delay can last far longer than a frame. Vary the deadline by
// individual cycles and compare its registers, flags and fallthrough
// against actual stepping. Check both halves of every byte register.
static void delay_loops(void)
{
    unsigned tests = 0;
    for (unsigned row = 0; row < 8 * 3 * 4 + 5; row++) {
        uint8_t bytes[12];
        unsigned n = 0, d = row & 7, w = 1u << (row / 8 % 3);
        unsigned mode = w == 4 ? 3 : 0;
        if (row < 96) {
            unsigned form = row / 24;
            unsigned group = form < 2 ? form : form == 2 ? 0 : 5;
            bytes[n++] = (form < 2 ? 0xfe : 0x80) + (w != 1);
            bytes[n++] = 0xc0 + 8 * group + d;
            if (form >= 2) {
                bytes[n++] = 1;
                for (unsigned i = 1; i < w; ++i) bytes[n++] = 0;
            }
            bytes[n++] = 0x75;
        } else {
            d = RS_CX;
            mode = row & 2 ? 3 : 0;
            w = !!(row & 1) != !!(mode & RS_AS32) ? 4 : 2;
            if (row & 1) bytes[n++] = 0x67;
            bytes[n++] = row == 100 ? 0xeb : 0xe2;
        }
        bytes[n] = (uint8_t)(-1 - n);
        RSBlock b = {0};
        RSCode code;
        rs_decode_block(&b, bytes, n + 1, mode);
        assert(b.size == n + 1 && rs_lower(&b, &code) && b.plan.loop);
        // All these bodies must lower without any host backedge.
        for (unsigned i = 0; i < code.bytes / 4; ++i)
            assert((code.words[i] & 0xff000000u) != 0x54000000);
        RSNative run = rs_host_publish(code.words, code.bytes);
        assert(run);
        for (unsigned j = 0; j < 256; ++j) {
            uint32_t limit = rs_mask(w);
            uint32_t start = (j & 63) + (j < 64 ? 0 : j < 128 ? limit - 63 :
                             j < 192 ? rs_sign(w) - 32 : 0x55555555u);
            for (unsigned t = 0; t < 33; ++t) {
                RSFrame f = {.budget = b.plan.minimum + (t == 32 ? 4096 : t)};
                for (unsigned k = 0; k < 8; k++) f.r[k] = 0x6aa5cc33u + k;
                set(&f, d, w, start);
                RSFlags flags = {j, (j & 4) ? 0x8000u : 0};
                f.carry = j & 1;
                RSFrame ref = f;
                RSFlags expected = flags;
                oracle(&b, &ref, &expected);
                run(&f);
                RSFlags actual = rs_trace_flags(&b, &f, flags);
                assert(actual.low == expected.low && actual.ov == expected.ov);
                assert(!memcmp(f.r, ref.r, sizeof(f.r)) && f.budget == ref.budget &&
                       f.taken == ref.taken && f.iterations == ref.iterations);
                ++tests;
            }
        }
    }
    printf("Delays: %u deadlines, exit flags, wrap and high bytes OK\n", tests);
}

// Every register ordering, including identical inputs. SETcc observes
// the flags of the full-width result before overwriting a low or high
// byte. DEC then preserves CF while replacing the other arithmetic flags.
static void alu_destinations(void)
{
    uint32_t saved_seed = seed;
    for (unsigned k = 0; k < 8; ++k)
        for (unsigned src = 0; src < 8; ++src)
            for (unsigned dst = 0; dst < 8; ++dst)
                for (unsigned cc = 0; cc < 16; ++cc) {
                    uint8_t loop[] = {
                        1 + (k << 3), 0xc0 + (src << 3) + dst,
                        0x0f, 0x90 + cc, 0xc0 + dst,
                        0x49, 0x75, 0xf8
                    };
                    RSBlock block = {0};
                    RSCode code;
                    rs_decode_block(&block, loop, sizeof(loop), RS_OP32 | RS_AS32);
                    assert(block.count == 4 && rs_lower(&block, &code) && block.plan.loop);
                    test(&block, &code, NULL);
                }
    seed = saved_seed;
    puts("ALU: 8192 register pairs, operations and SETcc combinations OK");
}

static void cached_words(RSVirtual *vm, unsigned count)
{
    for (unsigned t = 0; t < count; ++t) {
        RSBlock b = {.mode = 3};
        RSCode out;
        unsigned words = 1 + next() % RS_MAX_MEMORY;
        bool locked = false;
        for (unsigned i = 0; i < words; ++i) {
            unsigned kind = next() % (RS_MOV + 2);
            if (kind > RS_MOV) { kind = RS_XCHG; locked = true; }
            unsigned reg = next() % 7;
            bool load = (kind <= RS_TEST || kind == RS_MOV) && (next() & 1);
            b.op[b.count++] = (RSOp){.kind=kind, .width=4, .mode=3, .len=1, .cycles=7,
                .dst=load ? reg : RS_MEM, .src=load ? RS_MEM : reg,
                .base=RS_DI, .index=RS_NONE, .disp=(next() & 7) * 4};
        }
        b.op[b.count++] = (RSOp){.kind=RS_DEC, .mode=3, .width=4, .len=1, .cycles=2,
                                 .dst=RS_CX, .src=RS_NONE};
        b.op[b.count++] = (RSOp){.kind=RS_JCC, .mode=3, .width=4, .len=1, .cycles=2,
                                 .dst=RS_NONE, .src=RS_NONE, .imm=0u-words-2, .cc=5};
        assert(rs_lower(&b, &out) && b.plan.loop);
        assert(b.plan.locked == locked && b.plan.promoted == !locked);
        test(&b, &out, vm);
    }
}

static void generate(RSBlock *b)
{
    *b = (RSBlock){0};
    b->mode = next() & 3;
    b->count = 6 + next() % (RS_MAX_OPS - 5);
    int skip = (next() & 1) ? (int)(next() % (b->count - 4)) : -1;
    bool memory = next() & 1;
    for (unsigned i = 0; i < b->count; ++i) {
        unsigned w = 1u << (next() % 3);
        unsigned kind = next() % RS_WIDE;
        if (kind == RS_RCL || kind == RS_RCR) kind = RS_ADD;
        if (i + 2 == b->count) kind = next() % (RS_NEG + 1);
        RSOp o = { .kind = kind, .width = w, .src = next() % 8, .dst = next() % 8,
                   .mode = b->mode, .cycles = 2 + next() % 8, .len = 1,
                   .base = RS_NONE, .index = RS_NONE, .cc = (next() & 1) ? (next() & 15) : 2 + next() % 6 };
        if ((kind <= RS_TEST || kind == RS_MOV) && next() % 3 == 0) {
            o.src = RS_IMM;
            o.imm = next() & rs_mask(w);
        }
        if (kind == RS_LEA || (memory && next() % 3 == 0)) {
            if (kind == RS_LEA) o.src = RS_NONE;
            else if (kind <= RS_TEST || kind == RS_MOV || kind == RS_XCHG ||
                     kind == RS_INC || kind == RS_DEC || kind == RS_SET) {
                if (next() % 2 || kind >= RS_INC) o.dst = RS_MEM;
                else o.src = RS_MEM;
            }
            o.base = next() % 4 ? RS_DI : ((next() & 1) ? RS_CX : RS_NONE);
            if (next() & 1) { o.index = RS_SI; o.scale = next() % 4; }
            o.disp = (next() & 1) ? next() : next() % 31 - 15;
        }
        if (kind == RS_IMUL) {
            o.width = 2u << (next() & 1);
            o.opcode = (next() & 1) ? 0x0f : 0x69;
            o.imm = next() & rs_mask(o.width);
            if (memory && (next() & 1)) o.src = RS_MEM;
        }
        if (kind == RS_BSWAP) o.width = 4;
        if (kind == RS_CMP || kind == RS_TEST) o.cycles = 2;
        if (kind == RS_MOVSX || kind == RS_MOVZX) {
            o.width = 2u << (next() & 1);
            o.extra = next() & 1 ? 1 : 2;
            if (memory && next() & 1) o.src = RS_MEM;
        }
        if (rs_is_shift(kind)) { o.src = RS_IMM; o.imm = next() & 31; }
        if (kind == RS_SET) o.width = 1;
        if (kind == RS_NOP) {
            // Match the decoded form. NOP never has a destination
            // register, so a conditional skip cannot become CSEL.
            o.src = o.dst = o.base = o.index = RS_NONE;
            o.cycles = 2;
        }
        if ((int)i == skip) {
            o.kind = RS_JCC;
            o.imm = 1 + next() % (b->count - i - 3);
            o.cycles = 2;
            o.src = o.dst = RS_NONE;
        }
        if (i + 1 == b->count) {
            o.kind = RS_JMP + next() % 4;
            if (o.kind == RS_LOOP) o.cc = next() % 3;
            o.imm = next() % 6 ? 0u - b->count : 2;
            o.src = o.dst = RS_NONE;
            o.cycles = o.kind == RS_JCC ? 2 : 4;
        }
        b->op[i] = o;
    }
}

// Models only the layout asserted in patch 0057. Vary both permissions
// and validity between invocations of exactly the same native block.
typedef struct {
    uint32_t tag, physical;
    uint8_t *page;
    uint32_t flags;
} TestTLB;
_Static_assert(sizeof(TestTLB) == 24, "V86 test requires the Arm64 TLB layout");

static void page_tag(TestTLB *p)
{
    if (p->tag & 1) p->tag |= rs_direct_permissions(p->flags);
    else p->tag = 0;
}

// Compare against independent per-bit decisions, including combinations
// that the upstream page walker never actually emits.
static void permissions(void)
{
    for (unsigned flags = 0; flags < 1024; ++flags) {
        unsigned tag = rs_direct_permissions(flags);
        assert(!(tag & ~RS_TLB_DIRECT_MASK));
        for (unsigned k = 0; k < 5; ++k) {
            bool expected = (flags & (1u << k)) && (flags & (k < 2 ? 256 : 512));
            assert(!!(tag & (1u << rs_direct_bit(k))) == expected);
        }
    }
}

// Run the emitted stack plans directly. The expected frame is computed
// from the old register values, including the unmodified SP slot. A
// split page, code alias on the last byte or read-only mapping must not
// commit any part of a failed instruction, including the clock charge.
// Simulate a paged user block with forwarding between GPRs, XMM
// registers and memory. Reuse one translation while changing both TLB
// permissions, addresses and aliases of the executing code.
// Embed a multiply whose flags must be overwritten, including both
// halves of EDX:EAX, between a live integer prefix and a counted exit.
static void region_products(void)
{
    const uint32_t saved = seed;
    const uint8_t head[] = {0x01,0xf7,0x74,0x52}; // ADD EDI,ESI / JZ outside
    const uint8_t tail[] = {0xc1,0xfa,3,0x89,0xd0,0xc1,0xe8,31,0x01,0xc2,0x49,0x75,0};
    const uint8_t multiply[][4] = {{2,0xf7,0xe3}, {2,0xf7,0xeb}, {3,0x0f,0xaf,0xd3},
                                   {3,0x6b,0xd3,0x81}, {1,0x99}};
    uint8_t bytes[32];
    RSCode code;
    for (unsigned k = 0; k < sizeof multiply / sizeof *multiply; ++k) {
        unsigned len = multiply[k][0] + sizeof tail;
        memcpy(bytes, head, sizeof head);
        memcpy(bytes+4, multiply[k]+1, multiply[k][0]);
        memcpy(bytes+4+multiply[k][0], tail, sizeof tail);
        bytes[4+len-1] = (uint8_t)-len;
        RSBlock a = {.tag = 0x4510}, b = {.tag = 0x4514};
        const RSBlock *nodes[] = {&a, &b};
        rs_decode_block(&a, bytes, sizeof head, RS_OP32|RS_AS32);
        rs_decode_block(&b, bytes+4, len, RS_OP32|RS_AS32);
        assert(rs_lower_chain(&a, &code, RS_USER));
        assert(rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM) && b.count == b.plan.count);
        RSRegion region = {0};
        assert(rs_lower_region(nodes, 2, &region, &code));
        RSNative run = rs_host_publish(code.words, code.bytes);
        assert(run);
        for (unsigned j = 0; j < 4096; ++j) {
            RSChain x = {.pc = a.tag, .code = bytes};
            RSFlags f = {next() & 255u, next()}, found = f;
            for (unsigned i = 0; i < 8; ++i) x.frame.r[i] = next();
            x.frame.r[RS_CX] = 1 + j % 9;
            if (!(j % 31)) x.frame.r[RS_DI] = -x.frame.r[RS_SI];
            x.frame.budget = j & 1 ? 9999 : 1 + j % 100;
            x.frame.carry = f.low & RS_CF;
            x.frame.zero_value = !(f.low & RS_ZF);
            RSFrame ref = x.frame;
            uint32_t *r = ref.r;
            uint32_t pc = a.tag, prev = 0;
            while (pc == a.tag || pc == b.tag) {
                const RSBlock *leaf = pc == a.tag ? &a : &b;
                if (ref.budget < leaf->plan.minimum) break;
                for (unsigned i = 0; i < leaf->count; ++i) {
                    const RSOp *o = leaf->op + i;
                    prev = pc;
                    pc += o->len;
                    ref.budget -= o->cycles;
                    if (o->kind == RS_JCC) {
                        if (rs_take(o, f, r[RS_CX])) {
                            pc += o->imm;
                            ref.budget -= (int)rs_branch_cost(o) - o->cycles;
                        }
                    } else if (o->kind == RS_SIGN) r[RS_DX] = 0u - (r[RS_AX] >> 31);
                    else if (o->kind == RS_WIDE) {
                        uint64_t m = rs_product(4, o->extra & 1, r[RS_AX], r[RS_BX], &f);
                        r[RS_AX] = (uint32_t)m;
                        r[RS_DX] = m >> 32;
                    } else if (rs_is_shift(o->kind)) r[o->dst] = rs_shift(o, r[o->dst], o->imm, &f);
                    else {
                        uint32_t lhs = o->kind == RS_IMUL && o->opcode != 0x0f ? o->imm : r[o->dst];
                        r[o->dst] = rs_alu(o->kind, 4, lhs, o->src < 8 ? r[o->src] : o->imm, &f);
                    }
                }
            }
            run(&x);
            assert(!!x.last == !!prev);
            if (prev) {
                uint32_t end, last;
                assert(rs_region_finish(&region, &x, &end, &last, &found));
                assert(end == pc && last == prev && f.low == found.low && f.ov == found.ov);
            }
            assert(ref.budget == x.frame.budget && !memcmp(r, x.frame.r, sizeof ref.r));
        }
        if (k != 4) {
            b.op[1].kind = RS_ADC; // CF observed before full replacement
            assert(!rs_region_node(&b));
        }
    }
    seed = saved;
}

// A long user trace can also be linked at the first Jcc. Test the
// prefix itself, including its early fault. The flag writer after
// the internal join must never supply flags for the first branch.
static void chain_branch(void)
{
    const uint32_t saved = seed;
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t page[4096] = {0};
    RSCode code;
    uint8_t bytes[] = {
        0x01,0xd0,          // ADD EAX,EDX
        0x8b,0x1e,          // MOV EBX,[ESI]
        0x39,0xd8,          // CMP EAX,EBX
        0x74,0x02,          // Jcc join
        0x89,0xd9,          // MOV ECX,EBX
        0x01,0xca,          // join: ADD EDX,ECX
        0x89,0xd1,          // MOV ECX,EDX
        0x31,0xc0           // XOR EAX,EAX
    };
    for (unsigned cc = 0; cc < 16; ++cc) {
        bytes[6] = 0x70 + cc;
        RSBlock b = {.tag = 0x3100};
        rs_decode_block(&b, bytes, sizeof bytes - 2, RS_OP32 | RS_AS32);
        assert(rs_lower(&b, &code) && b.plan.conditional && b.plan.count == 7);
        assert(!rs_link_candidate(&b, RS_USER, RS_CHAIN_AFP));
        rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
        assert(rs_lower(&b, &code) && b.plan.conditional && b.plan.count == 8);
        assert(!rs_link_candidate(&b, RS_USER, RS_CHAIN_SCALAR));
        assert(!rs_link_candidate(&b, RS_SUPER, RS_CHAIN_AFP));
        assert(rs_link_candidate(&b, RS_USER, RS_CHAIN_XMM));
        assert(rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.path == RS_USER && b.plan.count == 4 && b.plan.size == 8);
        RSNative fn = rs_host_publish(code.words, code.bytes);
        assert(fn);
        unsigned outcomes = 0;
        for (unsigned i = 0; i < 1024; ++i) {
            const bool miss = !(i & 3);
            map[4] = (TestTLB){0x4001, 0, page, miss ? 0u : 0x31fu};
            page_tag(map + 4);
            RSFlags entry = {next() & 255u, next()}, f = entry;
            RSChain x = {.code = bytes, .ram = test_user_view(map)};
            for (unsigned j = 0; j < 8; ++j) x.frame.r[j] = next();
            x.frame.r[RS_SI] = 0x4ffc;
            x.frame.carry = f.low & RS_CF;
            x.frame.zero_value = !(f.low & RS_ZF);
            x.frame.budget = b.plan.minimum;
            RSFrame ref = x.frame;
            ref.r[RS_AX] = rs_alu(RS_ADD, 4, ref.r[RS_AX], ref.r[RS_DX], &f);
            uint32_t data = (i & 4) ? ref.r[RS_AX] : next();
            memcpy(page + 4092, &data, 4);
            if (!miss) {
                ref.r[RS_BX] = data;
                rs_alu(RS_CMP, 4, ref.r[RS_AX], data, &f);
                outcomes |= 1u << rs_condition(cc, f);
            }
            unsigned count = miss ? 1 : 4;
            for (unsigned j = 0; j < count; ++j) ref.budget -= b.op[j].cycles;
            fn(&x);
            RSProgress done = rs_unpack(x.frame.iterations);
            RSFlags got = rs_exit_flags(&b, &x.frame, entry, done.writer);
            assert(done.count == count && done.size == 2 * count);
            assert(ref.budget == x.frame.budget && !memcmp(ref.r, x.frame.r, sizeof ref.r));
            assert(got.low == f.low && got.ov == f.ov);
            assert(miss || rs_condition(cc, got) == rs_condition(cc, f));
        }
        assert(outcomes == 3);
    }
    seed = saved;
    puts("User Jcc links: 16384 first branches, prior flag writers and load faults OK");
}

// A short user block can be the whole instruction stream or fall
// through to an operation that the next plan has to handle separately.
// Feed the same code different virtual aliases of the executing page.
static void chain_short(void)
{
    const uint32_t saved = seed;
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t page[4096], expected[4096];
    RSCode code;
    for (unsigned k = 0; k < 8; ++k) {
        bool prefix = k & 4, store = k & 2, pair = k & 1;
        uint8_t bytes[7];
        unsigned n = 0;
        if (store && pair) { bytes[n++] = 0x01; bytes[n++] = 0xd0; } // ADD EAX,EDX
        bytes[n++] = store ? 0x89 : 0x8b;
        bytes[n++] = store ? 0x07 : 0x06; // MOV [EDI],EAX or MOV EAX,[ESI]
        if (!store && pair) { bytes[n++] = 0x11; bytes[n++] = 0xc3; } // ADC EBX,EAX
        if (prefix) { bytes[n++] = 15; bytes[n++] = 0x9a; bytes[n++] = 0xc1; } // SETP CL
        RSBlock b = {.tag = 0x3100};
        rs_decode_block(&b, bytes, n, RS_OP32 | RS_AS32);
        assert(b.count == 1 + pair + prefix);
        assert(!rs_lower_chain(&b, &code, RS_USER));
        assert(!rs_lower_chain_target(&b, &code, RS_SUPER, RS_CHAIN_AFP));
        b.mode |= RS_386;
        assert(!rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
        b.mode &= ~RS_386;
        assert(rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.count == 1 + pair && b.plan.size == n - 3 * prefix);
        assert(b.plan.minimum == (pair ? b.op[0].cycles + 1 : 1));
        RSNative fn = rs_host_publish(code.words, code.bytes);
        assert(fn);
        unsigned hit = 0, denied = 0;
        for (unsigned i = 0; i < 4096; ++i) {
            unsigned offset = i % 12, pos = offset < 4 ? 4092 + offset :
                offset < 10 ? 252 + offset - 4 : 256 + n - (offset & 1);
            bool permitted = !!(i & 16);
            uint32_t value = next();
            memset(page, 0xa5, sizeof page);
            if (pos <= 4092) memcpy(page + pos, &value, sizeof value);
            memcpy(page + 256, bytes, n);
            memcpy(expected, page, sizeof page);
            map[4] = (TestTLB){0x4001, 0, page, permitted ? 0x31fu : store ? 0x103u : 0u};
            page_tag(map + 4);
            RSFlags f = {next() & 255u, next()}, initial = f;
            RSChain x = {.code = page + 256, .ram = test_user_view(map)};
            for (unsigned j = 0; j < 8; ++j) x.frame.r[j] = next();
            x.frame.r[store ? RS_DI : RS_SI] = 0x4000 + pos;
            x.frame.budget = i & 32 ? 100 : b.plan.minimum;
            x.frame.carry = f.low & RS_CF;
            x.frame.zero_value = !(f.low & RS_ZF);
            RSFrame ref = x.frame;
            if (store && pair)
                ref.r[RS_AX] = rs_alu(RS_ADD, 4, ref.r[RS_AX], ref.r[RS_DX], &f);
            bool valid = permitted && pos <= 4092 && !(store && pos + 4 > 256 && pos < 256 + n);
            if (valid) {
                if (store) memcpy(expected + pos, ref.r + RS_AX, 4);
                else {
                    memcpy(ref.r + RS_AX, expected + pos, 4);
                    if (pair) ref.r[RS_BX] = rs_alu(RS_ADC, 4, ref.r[RS_BX], ref.r[RS_AX], &f);
                }
                hit++;
            } else denied++;
            unsigned count = valid ? 1 + pair : store && pair;
            for (unsigned j = 0; j < count; ++j) ref.budget -= b.op[j].cycles;
            fn(&x);
            RSProgress done = rs_unpack(x.frame.iterations);
            RSFlags got = rs_exit_flags(&b, &x.frame, initial, done.writer);
            assert(done.count == count && done.size == 2 * count);
            assert(ref.budget == x.frame.budget && got.low == f.low && got.ov == f.ov);
            assert(!memcmp(ref.r, x.frame.r, sizeof ref.r) && !memcmp(expected, page, sizeof page));
        }
        assert(hit && denied);
    }
    // The existing XMM-to-x87 transition remains valid. Other short
    // vector fragments stay on their original path.
    static const uint8_t mixed[] = {0x0f,0x28,0xd0, 0xd9,0xe8}; // MOVAPS XMM2,XMM0 / FLD1
    RSBlock b = {0};
    rs_decode_block(&b, mixed, 3, RS_OP32 | RS_AS32);
    assert(!rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
    rs_decode_block(&b, mixed, sizeof mixed, RS_OP32 | RS_AS32);
    assert(rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
    assert(b.plan.count == 1 && b.plan.bank == 16);
    seed = saved;
    puts("Short user links: 32768 complete blocks and partial exits, flags, aliases and faults OK");
}

// Directly exercise the linked emitter, including faults before and
// after an aliased operand. Compare exact NP2 carry and OV encodings,
// preserved flags, both implicit registers and the retirement prefix.
static void chain_products(void)
{
    const uint32_t saved = seed;
    static const uint32_t edges[] = {0,1,2,0x7fffffff,0x80000000,0xfffffffe,0xffffffff};
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t page[4096];
    RSCode native;
    for (unsigned n = 0; n < 24; ++n) {
        const bool pair = n < 16, memory = pair && n % 4 == 3;
        const unsigned group = pair ? 4 + n / 4 : 5;
        const bool cdq = n == 20, before = n >= 20;
        unsigned r = pair ? n % 4 : RS_CX;
        uint8_t bytes[24];
        unsigned size = 0;
        if (before) { bytes[size++] = 0x01; bytes[size++] = 0xf7; } // ADD EDI,ESI
        if (cdq) bytes[size++] = 0x99;
        if (pair || before) {
            bytes[size++] = 0xf7;
            bytes[size++] = ((cdq ? 7 : n == 21 ? 6 : group) << 3) |
                            (memory ? RS_SI : 0xc0 + r);
        } else if (n & 1) {
            bytes[size++] = 0x6b; bytes[size++] = 0xc1; bytes[size++] = 0x81;
        } else {
            bytes[size++] = 0x0f; bytes[size++] = 0xaf; bytes[size++] = 0xc1;
        }
        if (n >= 22) {
            // Keep both multi-bit shifts only when the ADD must run.
            bytes[size++] = 0xc1; bytes[size++] = 0xfa; bytes[size++] = 3;
            bytes[size++] = 0x89; bytes[size++] = 0xd0;
            bytes[size++] = 0xc1; bytes[size++] = 0xe8; bytes[size++] = 31;
            bytes[size++] = 0x01; bytes[size++] = n == 22 ? 0xc2 : 0x06;
        } else {
            bytes[size++] = 0x0f; bytes[size++] = 0x92; bytes[size++] = 0xc3;
            bytes[size++] = 0x0f; bytes[size++] = 0x94; bytes[size++] = 0xc7;
        }
        RSBlock block = {0};
        rs_decode_block(&block, bytes, size, RS_OP32 | RS_AS32);
        assert(!rs_lower_chain_target(&block, &native, RS_USER, RS_CHAIN_SCALAR));
        bool ok = rs_lower_chain_target(&block, &native, RS_USER, RS_CHAIN_XMM);
        // In the last case the final ADD through memory can fault.
        // Only the first ADD may retire. IMUL must stay outside the
        // short prefix so an exit can recover that ADD's flags.
        unsigned limit = n == 23 ? 1 : block.count;
        assert(ok && block.plan.count == limit);
        RSNative run = rs_host_publish(native.words, native.bytes);
        assert(run);
        for (unsigned j = 0; j < 4096; ++j) {
            RSChain x = {.ram = map, .code = bytes};
            RSFlags init = {next() & 255u, next()}, f = init;
            for (unsigned i = 0; i < 8; ++i) x.frame.r[i] = next();
            if (j < 343) for (unsigned i = 0, k = j; i < 3; ++i, k /= 7)
                x.frame.r[i] = edges[k % 7];
            x.frame.carry = f.low & RS_CF;
            x.frame.zero_value = !(f.low & RS_ZF);
            x.frame.budget = 999;
            uint32_t *g = x.frame.r;
            bool miss = memory && !(j & 7);
            g[RS_SI] = 0x4ffc;
            map[4] = (TestTLB){0x4001, 0, page, miss ? 0u : 0x31fu};
            page_tag(map + 4);
            memcpy(page + 4092, g + RS_CX, 4);
            RSFrame ref = x.frame;
            g = ref.r;
            unsigned count = 0, span = 0;
            for (; count < limit; ++count) {
                const RSOp *o = block.op + count;
                if (o->kind == RS_WIDE) {
                    if (miss) break;
                    uint32_t v = memory ? g[RS_CX] : g[r];
                    if (o->extra >= 6) {
                        if (!rs_divide(4, o->extra & 1, g[RS_DX], g[RS_AX], v,
                                       g + RS_AX, g + RS_DX)) break;
                    } else {
                        uint64_t m = rs_product(4, o->extra & 1, g[RS_AX], v, &f);
                        g[RS_AX] = (uint32_t)m;
                        g[RS_DX] = (uint32_t)(m >> 32);
                    }
                } else if (o->kind == RS_SIGN) g[RS_DX] = 0u - (g[RS_AX] >> 31);
                else if (o->kind == RS_SET) {
                    uint32_t shift = o->dst == RS_BX ? 0 : 8;
                    unsigned val = !!(f.low & (shift ? RS_ZF : RS_CF));
                    g[RS_BX] = (g[RS_BX] & ~(255u << shift)) | (val << shift);
                } else if (o->kind == RS_MOV) g[o->dst] = g[o->src];
                else if (rs_is_shift(o->kind))
                    g[o->dst] = rs_shift(o, g[o->dst], o->imm, &f);
                else {
                    uint32_t lhs = o->opcode == 0x6b ? o->imm : g[o->dst];
                    g[o->dst] = rs_alu(o->kind, 4, lhs, g[o->src], &f);
                }
                span += o->len;
                ref.budget -= o->cycles;
            }
            x.ram = test_user_view(map);
            run(&x);
            RSProgress done = rs_unpack(x.frame.iterations);
            RSFlags got = rs_exit_flags(&block, &x.frame, init, done.writer);
            assert(done.count == count && done.size == span && ref.budget == x.frame.budget);
            assert(!memcmp(g, x.frame.r, sizeof ref.r));
            assert(got.low == f.low && got.ov == f.ov);
        }
    }
    seed = saved;
    puts("chain: 94208 exact multiply, CDQ, quotient and guarded divide frames OK");
}

// Count LDR [Xn, Wm, UXTW] without fixing the register allocation.
// The user-map load uses a scaled index and must not match here.
static unsigned indexed_reads(const RSCode *code, unsigned width)
{
    assert(width == 1 || width == 2 || width == 4 || width == 8);
    uint32_t load = width == 1 ? 0x38604800u : width == 2 ? 0x78604800u :
                    width == 4 ? 0xb8604800u : 0xf8604800u;
    unsigned count = 0;
    for (unsigned i = 0; i < code->bytes / sizeof(code->words[0]); ++i)
        count += (code->words[i] & 0xffe0fc00u) == load;
    return count;
}

// FLD [EDI], FSTP [ESI], FLD [EBX], FSTP [EDX]. The middle pair
// uses two guest pages backed by the same RAM. An exact alias must see
// the pending store, a partial alias must retry the entire transaction,
// and even a forwarded read needs its own live permission.
static void user_x87_spans(RSUserMap *pages)
{
    uint8_t src[4096], middle[4096], dst[4096], expected[4096], result[4096];
    const uint32_t in = 0xfffff000, first = 0x70001000, second = 0x80002000, out = 0x3000;
    const unsigned at = 37;
    unsigned cases = 0;
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = 0x30 + (i & 15);
    for (unsigned w = 4; w <= 8; w += 4) {
        uint8_t op = w == 4 ? 0xd9 : 0xdd;
        uint8_t bytes[] = {op, 7, op, 0x1e, op, 3, op, 0x1a};
        RSBlock block = {0};
        rs_decode_block(&block, bytes, sizeof bytes, RS_OP32 | RS_AS32);
        assert(block.count == 4 && block.size == sizeof bytes);
        block.plan.count = block.count;
        block.plan.size = block.size;
        RSCode code;
        RSX87Plan plan;
        assert(rs_lower_x87(&block, w == 4 ? 24 : 53, &code, &plan));
        // Only the first read can fold the address. The second needs
        // its full pointer for comparison with the outstanding store.
        assert(indexed_reads(&code, w) == 1);
        RSNative fn = rs_host_publish(code.words, code.bytes);
        assert(fn);
        for (unsigned mask = 0; mask < 16; ++mask) {
            rs_user_grant(pages, in     | 1 | (mask & 1 ? 0x010 : 0), src);
            rs_user_grant(pages, first  | 1 | (mask & 2 ? 0x400 : 0), middle);
            rs_user_grant(pages, second | 1 | (mask & 4 ? 0x010 : 0), middle);
            rs_user_grant(pages, out    | 1 | (mask & 8 ? 0x400 : 0), dst);
            for (unsigned kind = 0; kind < 3; ++kind) {
                unsigned delta = kind == 2 ? w : kind;
                for (unsigned pos = 0; pos < 4096; ++pos) {
                    memset(middle, 0x52, sizeof middle);
                    memset(dst, 0xa5, sizeof dst);
                    memcpy(expected, middle, sizeof middle);
                    memcpy(result, dst, sizeof dst);
                    RSChain x = {.ram = pages, .code = bytes, .fp_status = UINT32_MAX};
                    x.frame.r[RS_DI] = in + pos;
                    x.frame.r[RS_SI] = first + at;
                    x.frame.r[RS_BX] = second + at + delta;
                    x.frame.r[RS_DX] = out + 4096 - w;
                    bool ok = mask == 15 && pos <= 4096 - w && delta != 1;
                    if (ok) {
                        memcpy(expected + at, src + pos, w);
                        memcpy(result + 4096 - w, expected + at + delta, w);
                    }
                    fn(&x);
                    assert((x.fp_status != UINT32_MAX) == ok);
                    assert(!memcmp(middle, expected, sizeof middle));
                    assert(!memcmp(dst, result, sizeof dst));
                    ++cases;
                }
            }
        }
    }
    rs_user_revoke(pages, in >> 12);
    rs_user_revoke(pages, first >> 12);
    rs_user_revoke(pages, second >> 12);
    rs_user_revoke(pages, out >> 12);
    printf("User x87: %u page-end reads, store aliases and access masks OK\n", cases);
}

// Exhaust the page offset, including the very last page of the linear
// address space. Code and operands alias through distinct guest pages.
// The restricted byte at 0457h must still take the device-aware path.
static void user_spans(void)
{
    static RSUserMap pages;
    static const uint32_t bases[] = {0, 0x7ffff000, 0x80000000, 0xfffff000};
    // MOVLPS and MOVHPS replace just one lane. MOVSS and MOVSD from
    // memory clear the upper bytes even when the source ends at 0xfff.
    static const struct {
        uint8_t width, prefix, load, store, offset;
        bool xmm, clear_upper;
    } moves[] = {
        { 1,    0, 0x8a, 0x88, 0, false, false}, // AL
        { 2, 0x66, 0x8b, 0x89, 0, false, false}, // AX
        { 4,    0, 0x8b, 0x89, 0, false, false}, // EAX
        {16,    0, 0x10, 0x11, 0, true,  false}, // MOVUPS
        { 8,    0, 0x12, 0x13, 0, true,  false}, // MOVLPS
        { 8,    0, 0x16, 0x17, 8, true,  false}, // MOVHPS
        { 4, 0xf3, 0x10, 0x11, 0, true,  true }, // MOVSS
        { 8, 0xf2, 0x10, 0x11, 0, true,  true }, // MOVSD
    };
    uint8_t page[4096], expected[4096];
    unsigned cases = 0;
    for (unsigned k = 0; k < sizeof moves / sizeof *moves; ++k) for (unsigned write = 0; write < 2; ++write) {
        uint8_t bytes[8];
        unsigned w = moves[k].width, n = 0;
        if (moves[k].prefix) bytes[n++] = moves[k].prefix;
        if (moves[k].xmm) bytes[n++] = 0x0f;
        bytes[n++] = write ? moves[k].store : moves[k].load;
        bytes[n++] = 7; // [EDI] and register 0
        bytes[n++] = 0x89; bytes[n++] = 0xc9; // MOV ECX,ECX
        bytes[n++] = 0x89; bytes[n++] = 0xd2; // MOV EDX,EDX
        RSBlock b = {.tag = 0x3199};
        rs_decode_block(&b, bytes, n, RS_OP32 | RS_AS32);
        RSCode code;
        assert(b.count == 3 && rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.count == 3);
        // A plain scalar read consumes the linear address directly.
        // Stores need the complete pointer for the code overlap check.
        if (!moves[k].xmm) assert(indexed_reads(&code, w) == !write);
        RSNative fn = rs_host_publish(code.words, code.bytes);
        assert(fn);
        unsigned cycles = b.op[0].cycles + b.op[1].cycles + b.op[2].cycles;
        // Vary UR and UW independently, including the transition from
        // read-only to write-only without an intervening invalidation.
        for (unsigned j = 0; j < 4; ++j) for (unsigned mask = 0; mask < 4; ++mask) {
            uint32_t base = bases[j];
            unsigned vpn = base >> 12;
            uint32_t tag = base | 1 | (mask & 1 ? 1u << 4 : 0) | (mask & 2 ? 1u << 10 : 0);
            bool allow = (mask & (1u << write)) != 0;
            rs_user_grant(&pages, tag, page);
            for (unsigned pos = 0; pos < 4096; ++pos) {
                const unsigned pc = 0x199;
                memset(page, 0x56, sizeof page);
                memcpy(page + pc, bytes, n);
                memcpy(expected, page, sizeof page);
                RSChain x = {.ram = &pages, .code = page + pc};
                x.frame.r[RS_DI] = base + pos;
                x.frame.r[RS_AX] = 0x89abcdef;
                memset(x.frame.vectors, 0x82, sizeof x.frame.vectors);
                for (unsigned i = 0; i < 16; ++i) ((uint8_t *)x.frame.vectors)[i] = 0x80 + i;
                x.frame.budget = 100;
                RSFrame want = x.frame;
                bool ok = allow && pos <= 4096 - w &&
                    !(write && ((w == 1 && pos == 0x457) || (pos < pc + n && pos + w > pc)));
                if (ok) {
                    uint8_t *reg = moves[k].xmm ? (uint8_t *)want.vectors + moves[k].offset : (uint8_t *)want.r;
                    if (write) memcpy(expected + pos, reg, w);
                    else {
                        memcpy(reg, expected + pos, w);
                        if (moves[k].clear_upper) memset(reg + w, 0, 16 - w);
                    }
                    want.budget -= cycles;
                }
                fn(&x);
                RSProgress out = rs_unpack(x.frame.iterations);
                assert(out.count == (ok ? 3 : 0) && out.size == (ok ? n : 0));
                assert(!out.writer && x.frame.budget == want.budget);
                assert(!memcmp(x.frame.r, want.r, sizeof want.r));
                assert(!memcmp(x.frame.vectors, want.vectors, sizeof want.vectors));
                assert(!memcmp(page, expected, sizeof page));
                ++cases;
            }
            if (mask == 3) {
                rs_user_grant(&pages, tag, NULL);
                assert(!pages.read[vpn] && !pages.write[vpn]);
                rs_user_grant(&pages, tag, page);
                rs_user_revoke(&pages, vpn);
                assert(!pages.read[vpn] && !pages.write[vpn]);
            }
        }
    }
    printf("User mappings: %u exact spans, code aliases, permissions and address wraps OK\n", cases);
    user_x87_spans(&pages);
}

static void chain_vectors(void)
{
    uint32_t old = seed;
    _Alignas(16) uint8_t in[4096], out[4096], wanted[4096];
    TestTLB map[RS_TLB_COUNT] = {0};
    RSCode native;
    for (unsigned aligned = 0; aligned < 2; ++aligned) {
        uint8_t bytes[] = {
            0x01,0xc3,                 // ADD EBX,EAX
            0x0f,0x10,0x0e,            // MOVUPS XMM1,[ESI]
            0x0f,0x57,0xc8,            // XORPS XMM1,XMM0
            0x0f,0x50,0xd1,            // MOVMSKPS EDX,XMM1
            0x0f,0x11,0x0f,            // MOVUPS [EDI],XMM1
            0x66,0x0f,0x6e,0xda,       // MOVD XMM3,EDX
            0x66,0x0f,0x7e,0xd8,       // MOVD EAX,XMM3
            0x0f,0x95,0xc1             // SETNE CL
        };
        if (aligned) { bytes[3] = 0x28; bytes[12] = 0x29; }
        RSBlock b = {.tag = 0x3100};
        rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
        assert(b.count == 8);
        assert(!rs_lower_chain_target(&b, &native, RS_SUPER, RS_CHAIN_AFP));
        assert(!rs_lower_chain(&b, &native, RS_USER));
        b.mode |= RS_386;
        assert(!rs_lower_chain_target(&b, &native, RS_USER, RS_CHAIN_AFP));
        b.mode &= ~RS_386;
        assert(rs_lower_chain_target(&b, &native, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.count == 8 && b.plan.bank == 16 && rs_region_node(&b));
        RSNative fn = rs_host_publish(native.words, native.bytes);
        assert(fn);
        for (unsigned j = 0; j < 8192; ++j) {
            unsigned src = (next() % 247) * 16 + 48;
            unsigned dst = (next() % 247) * 16 + 48;
            map[4] = (TestTLB){0x4001, 0, in, 0x31f};
            map[5] = (TestTLB){0x5001, 0, out, 0x31f};
            RSChain x = {.pc = b.tag, .ram = map, .code = bytes};
            unsigned end = 8;
            switch (j % 16) {
            case 0: map[4].tag = 0; end = 1; break;
            case 1: map[4].flags &= ~2u; end = 1; break;
            case 2: map[5].flags &= ~16u; end = 4; break;
            case 3: map[5].flags &= ~0x200u; end = 4; break;
            case 4: map[5].tag ^= 0x1000; end = 4; break;
            case 5: src = 4081 + next() % 15; end = 1; break;
            case 6: dst = 4081 + next() % 15; end = 4; break;
            case 7: src += 1 + next()%15; if (aligned) end = 1; break;
            case 8: dst += 1 + next()%15; if (aligned) end = 4; break;
            case 9: x.code = out + dst + 15; end = 4; break;
            case 10: x.code = out + dst + 1 - sizeof bytes; end = 4; break;
            case 11: x.code = out + dst + 16; break;
            case 12: x.code = out + dst - sizeof bytes; break;
            case 13: src = dst = 4080; break;
            }
            page_tag(map+4);
            page_tag(map+5);
            for (unsigned i = 0; i < 8; ++i) x.frame.r[i] = next();
            if (j & 16) x.frame.r[RS_BX] = -x.frame.r[RS_AX];
            x.frame.r[RS_SI] = 0x4000 + src;
            x.frame.r[RS_DI] = 0x5000 + dst;
            x.frame.budget = 5000;
            for (unsigned i = 0; i < sizeof x.frame.vectors; ++i)
                ((uint8_t *)x.frame.vectors)[i] = next();
            for (unsigned i = 0; i < 16 && src+i < 4096; ++i) in[src+i] = next();
            memset(out, 0x5a, sizeof out);
            memcpy(wanted, out, sizeof out);
            RSFrame ref = x.frame;
            ref.r[RS_BX] += ref.r[RS_AX];
            if (end > 1) {
                uint8_t *r = (uint8_t *)&ref.vectors[1];
                uint8_t *z = (uint8_t *)&ref.vectors[0];
                for (unsigned i = 0; i < 16; ++i) r[i] = z[i] ^ in[src+i];
                unsigned bits = (r[3] >> 7) | ((r[7] >> 7) << 1) |
                                ((r[11] >> 7) << 2) | ((r[15] >> 7) << 3);
                ref.r[RS_DX] = bits;
                if (end > 4) {
                    memcpy(wanted + dst, r, 16);
                    memset(&ref.vectors[3], 0, 16);
                    memcpy(&ref.vectors[3], &bits, 4);
                    ref.r[RS_AX] = bits;
                    ref.r[RS_CX] = (ref.r[RS_CX] & ~255u) | !!ref.r[RS_BX];
                }
            }
            unsigned used = 0, size = 0;
            for (unsigned i = 0; i < end; ++i) {
                used += b.op[i].cycles;
                size += b.op[i].len;
            }
            x.ram = test_user_view(map);
            fn(&x);
            RSProgress p = rs_unpack(x.frame.iterations);
            assert(p.count == end && p.size == size && p.writer == 1);
            assert(x.frame.budget == 5000 - (int)used);
            assert(!memcmp(x.frame.r, ref.r, sizeof ref.r));
            assert(!memcmp(x.frame.vectors, ref.vectors, sizeof ref.vectors));
            assert(!memcmp(out, wanted, sizeof out));
        }
    }
    seed = old;
    puts("chain: 16384 GPR/XMM transfers, page/alignment/alias exits and flags OK");
}

// An exit before the divide must preserve the guest's sticky flags.
// An exit on the following store must keep the divide's result, even
// though no output reaches RAM. In both cases restore the host FP state.
static void chain_fp_exit(void)
{
    const uint8_t code[] = {
        0x0f,0x28,0xd0,    // MOVAPS XMM2,XMM0
        0x0f,0x5e,0x16,    // DIVPS XMM2,[ESI]
        0x0f,0x11,0x17,    // MOVUPS [EDI],XMM2
        0x0f,0x28,0xea     // MOVAPS XMM5,XMM2
    };
    RSBlock b = {.tag = 0x3100};
    RSCode native;
    rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
    assert(!rs_lower_chain_target(&b, &native, RS_USER, RS_CHAIN_XMM));
    assert(rs_lower_chain_target(&b, &native, RS_USER, RS_CHAIN_AFP));
    assert(b.plan.count == 4 && b.plan.bank == 16 && b.plan.floating);
    RSNative fn = rs_host_publish(native.words, native.bytes);
    assert(fn);
    TestTLB map[RS_TLB_COUNT] = {0};
    _Alignas(16) uint8_t page[4096] = {0};
    map[4] = (TestTLB){0x4001, 0, page, 0x31f};
    page_tag(map + 4);
    const uint32_t in[] = {0x3f800000, 0xbf800000, 0x40000000, 0x40400000};
    const uint32_t by[] = {0, 0, 0x40000000, 0x3f000000};
    const uint32_t result[] = {0x7f800000, 0xff800000, 0x3f800000, 0x40c00000};
    const uint8_t zeroes[16] = {0};
    memcpy(page, by, sizeof by);
    for (unsigned i = 0; i < 3; ++i) {
        RSChain x = {.pc = b.tag, .ram = map, .code = code};
        x.frame.r[RS_SI] = 0x4000 + (i == 0);
        x.frame.r[RS_DI] = i == 1 ? 0x4ff1 : 0x4023;
        x.frame.budget = 1000;
        memcpy(x.frame.vectors, in, sizeof in);
        x.frame.guest_fpsr = 16; // prior inexact
        uint64_t save0, save1, now0, now1;
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(save0), "=r"(save1));
        x.ram = test_user_view(map);
        fn(&x);
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(now0), "=r"(now1));
        assert(save0 == now0 && save1 == now1);
        assert(rs_unpack(x.frame.iterations).count == (i == 2 ? 4 : i+1));
        assert(rs_fp_status(x.frame.guest_fpsr) == (RSF_PE | (i ? RSF_ZE : 0)));
        assert(!memcmp(&x.frame.vectors[2], i ? result : in, 16));
        assert(!memcmp(&x.frame.vectors[5], i == 2 ? (const void *)result : zeroes, 16));
        assert(!memcmp(page+35, i == 2 ? (const void *)result : zeroes, 16));
    }
    // Retain the guest environment over several blocks, including
    // a failed first memory guard and a failure after DIVPS. No C
    // floating-point operation is permitted inside this private span.
    for (unsigned sample = 0; sample < 4096; ++sample) {
        RSChain x = {.pc = b.tag, .code = code};
        x.ram = test_user_view(map);
        RSFrame *s = &x.frame;
        s->budget = 10000;
        s->guest_fpcr = ((sample >> 8) & 3) << 22;
        s->guest_fpsr = (sample & 16) | ((sample >> 10) & 1);
        s->fp_scope = 1;
        memcpy(s->vectors, in, sizeof in);
        uint32_t expected = s->guest_fpsr;
        uint64_t f0, f1, s0, s1;
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f0), "=r"(s0) :: "memory");
        for (unsigned j = 0; j < 5; ++j) {
            unsigned selector = (sample >> (2*j)) & 3;
            s->r[RS_SI] = 0x4000 + (selector == 0);
            s->r[RS_DI] = selector == 1 ? 0x4ff1 : 0x4023;
            rs_hold_xmm(&x);
            fn(&x);
            if (selector) expected |= 2;
            __asm__ volatile("msr fpsr, %0" :: "r"((uint64_t)0x9f) : "memory");
            if ((sample >> (j+5)) & 1) rs_release_xmm(&x);
            if (s->fp_scope == 1) assert(s->guest_fpsr == expected);
            unsigned retired = rs_unpack(s->iterations).count;
            assert(retired == (selector == 0 ? 1 : selector == 1 ? 2 : 4));
        }
        rs_release_xmm(&x);
        rs_release_xmm(&x);
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f1), "=r"(s1) :: "memory");
        assert(f0 == f1 && s0 == s1 && s->fp_scope == 1 && s->guest_fpsr == expected);
    }
    puts("chain: 4096 repeated AFP saves, partial divides and sticky status cases OK");
}

// Interleave the no-status reciprocal instructions with a guest
// compare. A page split must stop before a scalar operand too.
static void region_masks(void)
{
    static const uint8_t bytes[] = {
        0x85,0xdb,0x75,0x40,     // TEST EBX,EBX / JNZ outside
        0x0f,0x53,0x16,          // RCPPS XMM2,[ESI]
        0x0f,0xc2,0x55,0,1,      // CMPLTPS XMM2,[EBP]
        0xf3,0x0f,0x52,0x17,     // RSQRTSS XMM2,[EDI]
        0x0f,0x50,0xd2,          // MOVMSKPS EDX,XMM2
        0x49,0x75,0xee           // DEC ECX / JNZ RCPPS
    };
    RSBlock a = {.tag = 0x3100}, b = {.tag = 0x3104};
    const RSBlock *nodes[] = {&a,&b};
    RSRegion graph = {0};
    RSCode code;
    rs_decode_block(&a, bytes, 4, RS_OP32 | RS_AS32);
    rs_decode_block(&b, bytes + 4, sizeof bytes - 4, RS_OP32 | RS_AS32);
    assert(rs_lower_chain(&a, &code, RS_USER));
    assert(rs_lower_chain_target(&b, &code, RS_USER, RS_CHAIN_AFP));
    assert(b.plan.count == 6 && b.plan.bank == 16 && b.plan.floating);
    RSNative leaf = rs_host_publish(code.words, code.bytes);
    assert(leaf && rs_lower_region(nodes, 2, &graph, &code));
    assert(graph.vectors && graph.floating && graph.span == sizeof bytes);
    RSNative region = rs_host_publish(code.words, code.bytes);
    assert(region);
    TestTLB map[RS_TLB_COUNT] = {0};
    _Alignas(16) uint8_t page[4096] = {0};
    map[4] = (TestTLB){0x4001, 0, page, 0x31f};
    page_tag(map+4);
    const uint32_t inputs[] = {0,0xbf800000,0x40000000,0x3f800000};
    const uint32_t rhs[] = {0x7fc00001,0,0x40000000,0x3f800000};
    const uint32_t expected[][4] = {
        {1,2,3,4}, {0x7f800000,0xbf800000,0x3f000000,0x3f800000},
        {0,UINT32_MAX,UINT32_MAX,0}, {0x3f000000,UINT32_MAX,UINT32_MAX,0}
    };
    memcpy(page, inputs, 16);
    memcpy(page+16, rhs, 16);
    const uint32_t four = 0x40800000;
    memcpy(page+4092, &four, 4);
    for (unsigned loop = 0; loop < 2; ++loop)
    for (unsigned i = 0; i < 4; ++i) {
        RSChain x = {.pc = loop ? a.tag : b.tag, .ram = map, .code = bytes};
        RSFrame *f = &x.frame;
        f->r[RS_CX] = loop ? 17 : 1;
        f->r[RS_SI] = 0x4000 + (i == 0);
        f->r[RS_BP] = 0x4010 + (i == 1);
        f->r[RS_DI] = 0x4ffc + (i == 2);
        f->budget = 10000;
        f->guest_fpcr = 1u << 22;
        f->guest_fpsr = 16;
        memcpy(f->vectors+2, expected[0], 16);
        uint64_t f0, f1, s0, s1;
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f0), "=r"(s0));
        x.ram = test_user_view(map);
        (loop ? region : leaf)(&x);
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f1), "=r"(s1));
        assert(f0 == f1 && s0 == s1);
        if (loop) {
            assert(x.last == (i < 3 ? i + 2 : 8));
            assert(!!x.vector_visit == (i > 0) && !!x.math_visit == (i > 1));
        } else assert(rs_unpack(f->iterations).count == (i < 3 ? i : 6));
        assert(!memcmp(f->vectors+2, expected[i], 16));
        assert(f->r[RS_DX] == (i == 3 ? 6 : 0));
        assert(rs_fp_status(f->guest_fpsr) == (RSF_PE | (i > 1 ? RSF_IE : 0)));
    }
}

// One scalar entry, one vector loop. A rejected memory access can
// leave the guest before the first XMM instruction, between a vector
// transfer and a divide, or between the divide and the store.
static void region_vectors(void)
{
    static const uint8_t bytes[] = {
        0x85,0xdb,            // TEST EBX,EBX
        0x75,0x28,            // JNZ outside
        0x0f,0x28,0x16,       // MOVAPS XMM2,[ESI]
        0x0f,0x50,0xd2,       // MOVMSKPS EDX,XMM2
        0x0f,0x5e,0x55,0,     // DIVPS XMM2,[EBP]
        0x0f,0x11,0x17,       // MOVUPS [EDI],XMM2
        0x66,0x0f,0x6e,0xda,  // MOVD XMM3,EDX
        0x49,                 // DEC ECX
        0x75,0xec             // JNZ MOVAPS
    };
    RSBlock head = {.tag = 0x3100}, body = {.tag = 0x3104};
    const RSBlock *nodes[] = {&head, &body};
    RSRegion graph = {0};
    RSCode native;
    rs_decode_block(&head, bytes, 4, RS_OP32 | RS_AS32);
    rs_decode_block(&body, bytes + 4, sizeof(bytes) - 4, RS_OP32 | RS_AS32);
    assert(rs_lower_chain(&head, &native, RS_USER));
    assert(rs_lower_chain_target(&body, &native, RS_USER, RS_CHAIN_AFP));
    assert(head.plan.count == 2 && body.plan.count == 7);
    assert(rs_lower_region(nodes, 2, &graph, &native));
    assert(graph.vectors && graph.floating && graph.span == sizeof(bytes) && graph.base == RS_NONE);
    RSNative fn = rs_host_publish(native.words, native.bytes);
    assert(fn);
    TestTLB map[RS_TLB_COUNT] = {0};
    _Alignas(16) uint8_t page[4096] = {0};
    const uint32_t in[4] = {0x3f800000, 0xbf800000, 0x40000000, 0x40400000};
    const uint32_t by[4] = {0, 0, 0x40000000, 0x3f000000};
    const uint32_t result[4] = {0x7f800000, 0xff800000, 0x3f800000, 0x40c00000};
    const uint32_t mask[4] = {2,0,0,0}, old[4] = {9,8,7,6};
    memcpy(page, in, 16);
    memcpy(page+16, by, 16);
    for (unsigned i = 0; i < 2048; ++i) {
        unsigned trial = i % 16, loops = 1 + i % 73;
        RSChain x = {.pc = head.tag, .ram = map, .code = bytes,
                     .vector_visit = 123, .math_visit = 123};
        RSFrame *s = &x.frame;
        s->r[RS_CX] = loops;
        s->r[RS_DX] = 99;
        s->r[RS_SI] = 0x4000;
        s->r[RS_BP] = 0x4010;
        s->r[RS_DI] = 0x4023;
        s->guest_fpsr = 16;
        s->budget = 100000;
        memcpy(&s->vectors[2], old, 16);
        memcpy(&s->vectors[3], old, 16);
        memcpy(page+35, old, 16);
        map[4] = (TestTLB){0x4001, 0, page, 0x31f};
        unsigned last = 9;
        switch (trial) {
        case 0: s->budget = head.plan.minimum - 1; last = 0; break;
        case 1: s->r[RS_BX] = 1; last = RS_REGION_TAKEN | 2; break;
        case 2: s->budget = head.plan.minimum; last = 2; break;
        case 3: s->r[RS_SI]++; last = 2; break;
        case 4: s->r[RS_SI] = 0x4ff1; last = 2; break;
        case 5: map[4].flags &= ~2u; last = 2; break;
        case 6: map[4].tag ^= 0x1000; last = 2; break;
        case 7: s->r[RS_BP]++; last = 4; break;
        case 8: s->r[RS_BP] = 0x5000; last = 4; break;
        case 9: s->r[RS_DI] = 0x4ff1; last = 5; break;
        case 10: map[4].flags &= ~16u; last = 5; break;
        case 11: x.code = page + 35 + 15; last = 5; break;
        case 12: x.code = page + 35 - sizeof(bytes) + 1; last = 5; break;
        case 13: x.code = page + 35 + 16; break;
        case 14: x.code = page + 35 - sizeof(bytes); break;
        }
        page_tag(map+4);
        uint64_t f0, f1, s0, s1;
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f0), "=r"(s0));
        x.ram = test_user_view(map);
        s->fp_scope = (i >> 4) & 1;
        rs_hold_xmm(&x);
        fn(&x);
        rs_release_xmm(&x);
        __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(f1), "=r"(s1));
        assert(f0 == f1 && s0 == s1);
        unsigned end = last & 255;
        assert(x.last == last && x.writer == (end == 9 ? 8 : !!end));
        assert(!!x.vector_visit == (end >= 4) && !!x.math_visit == (end >= 5));
        assert(s->r[RS_DX] == (end >= 4 ? 2 : 99));
        assert(s->r[RS_CX] == (end == 9 ? 0 : loops));
        assert(!memcmp(&s->vectors[2], end >= 5 ? result : end >= 4 ? in : old, 16));
        assert(!memcmp(&s->vectors[3], end == 9 ? mask : old, 16));
        assert(!memcmp(page+35, end == 9 ? result : old, 16));
        assert(rs_fp_status(s->guest_fpsr) == (RSF_PE | (end >= 5 ? RSF_ZE : 0)));
        if (end == 9) assert(x.visits == loops + 1 && x.math_visit == x.visits);
    }
    puts("region: 2048 gated XMM loops, precise AFP status, partial stores and host FP state OK");
}

// Windows flat SS. A saved local address cannot survive a PUSH, and
// the return address on the stack can differ from the recorded hint.
static void flat_call_region(void)
{
    const uint32_t start = 0x81000020u;
    const uint8_t call[] = {0x8b,0x14,0x24, 0x50, 0x8b,0x1c,0x24, 0xe8,8,0,0,0};
    const uint8_t body[] = {0x51,0x5e, 0x8b,0x44,0x24,4, 0x89,0x3c,0x24, 0xc2,4,0};
    const uint8_t end[] = {0x01,0xd8, 0x85,0xf6, 0x75,0x40};
    const uint32_t back = start + sizeof call;
    RSBlock a = {.tag = start}, b = {.tag = back + 8}, c = {.tag = back};
    const RSBlock *list[] = {&a, &b, &c};
    RSCode bin;
    RSRegion g = {0};
    rs_decode_block(&a, call, sizeof call, RS_OP32 | RS_AS32);
    rs_decode_block(&b, body, sizeof body, RS_OP32 | RS_AS32);
    rs_decode_block(&c, end, sizeof end, RS_OP32 | RS_AS32);
    assert(rs_lower_chain(&a, &bin, RS_USER) && a.plan.count == 4);
    assert(rs_lower_chain(&b, &bin, RS_USER) && b.plan.count == 5);
    assert(rs_lower_chain(&c, &bin, RS_USER) && c.plan.count == 3);
    b.return_hint = back;
    assert(rs_lower_region(list, 3, &g, &bin));
    assert(g.stack && !g.vectors && g.base == RS_NONE);
    RSNative fn = rs_host_publish(bin.words, bin.bytes);
    assert(fn);
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t page[4096];
    for (unsigned i = 0; i < 4096; ++i) {
        RSChain x = {.ram = map, .code = call};
        RSFrame *s = &x.frame;
        x.control[1] = 0xabcd1234; // never a CS base
        s->budget = 1000;
        s->r[RS_AX] = 0x12340000 + i;
        s->r[RS_CX] = (i & 16) == 0;
        s->r[RS_DI] = back;
        unsigned sp = 0x4800;
        map[4] = (TestTLB){0x4001, 0, page, 0x31f};
        unsigned last = 12 | (s->r[RS_CX] ? RS_REGION_TAKEN : 0);
        switch (i & 15) {
        case 0: map[4].tag = 0; last = 0; break;
        case 1: map[4].flags &= ~16u; last = 1; break;
        case 2: sp = 0x4004; last = 3; break;
        case 3: sp = 0x4008; last = 4 | RS_REGION_TAKEN; break;
        case 4: x.code = page + 0x7ff; last = 1; break;
        case 5: x.code = page + 0x7fc - g.span; last = 3; break;
        case 6: x.code = page + 0x7f8 - g.span; last = 4 | RS_REGION_TAKEN; break;
        case 7: s->r[RS_DI] = 0x90001234; last = 9; break;
        case 8: s->budget = a.plan.minimum; last = 4 | RS_REGION_TAKEN; break;
        case 9: sp = 0x4ffe; last = 0; break;
        default: sp += i & 1023; break;
        }
        page_tag(map + 4);
        s->r[RS_SP] = sp;
        memset(page, 0x42, sizeof page);
        x.ram = test_user_view(map);
        fn(&x);
        unsigned n = last & 255;
        assert(x.last == last && !!x.recorded == (n >= 4));
        assert(s->r[RS_SP] == sp - (n == 3 ? 4 : n == 4 ? 8 : 0));
        assert(s->r[RS_DX] == (n ? 0x42424242 : 0));
        assert(s->r[RS_BX] == (n >= 3 ? 0x12340000 + i : 0));
        assert(s->r[RS_AX] == (0x12340000 + i) * (n == 12 ? 2u : 1u));
        assert(s->r[RS_SI] == (n >= 9 ? s->r[RS_CX] : 0));
        if (n >= 4) {
            uint32_t word;
            memcpy(&word, page+(sp&4095)-8, 4);
            assert(x.prev_sp == sp - (n == 4 ? 4 : 8));
            assert(word == (n == 4 ? back : s->r[RS_DI]));
        }
        RSFlags f = {0};
        uint32_t pc = start, prev = start;
        rs_region_finish(&g, &x, &pc, &prev, &f);
        if (n == 4) assert(pc == b.tag && prev == back - 5);
        if (n == 9) assert(pc == s->r[RS_DI] && prev == b.tag + sizeof body - 3);
        if (n == 12) assert(pc == back + sizeof end + (s->r[RS_CX] ? 64 : 0));
    }
    puts("region: 4096 paged SS calls, return predictions, stack aliases and side exits OK");
}

static void register_frames(void)
{
    uint32_t saved_seed = seed;
    uint8_t *ram = calloc(1, RS_LOW_SIZE);
    assert(ram);
    TestTLB map[RS_TLB_COUNT] = {0};
    unsigned cases = 0;
    const uint8_t ops[] = {0x60, 0x61, 0xc9};
    for (unsigned path = RS_REAL; path <= RS_SUPER_WP; ++path) {
        bool flat = path >= RS_FLAT, paged = rs_paged_path(path);
        unsigned w = flat ? 4 : 2;
        for (unsigned t = 0; t < sizeof(ops); ++t) {
            RSBlock block = {.tag = 0x4231};
            RSCode out;
            rs_decode_block(&block, &ops[t], 1, flat ? 3 : 0);
            assert(rs_lower_chain(&block, &out, path) && block.plan.count == 1);
            RSNative run = rs_host_publish(out.words, out.bytes);
            assert(run);
            bool save = t == 0, leave = t == 2;
            unsigned n = leave ? w : 8 * w;
            for (unsigned i = 0; i < 1024; ++i) {
                bool alias = (i & 7) == 0, split = (i & 7) == 1, blocked = (i & 7) == 2;
                unsigned addr = alias ? block.tag - n + 1 : split ? 0x5001 - n : 0x4400 + next() % 2944;
                map[4] = (TestTLB){0x4001, 0, ram + 0x4000, blocked ? 0x11f : 0x31f};
                page_tag(&map[4]);
                RSChain x = {0};
                x.ram = paged ? (const void *)map : ram;
                x.code = ram + block.tag;
                x.base[RS_SS] = flat ? 0 : 0x4000;
                RSFrame *f = &x.frame;
                f->budget = 35;
                for (unsigned r = 0; r < 8; ++r) f->r[r] = next();
                f->r[leave ? RS_BP : RS_SP] = addr - x.base[RS_SS] + (save ? n : 0) +
                                             (flat ? 0 : 0xc1350000u);
                uint32_t regs[8], sp = f->r[RS_SP], mask = rs_mask(w);
                memcpy(regs, f->r, sizeof(regs));
                uint8_t bytes[34];
                for (unsigned j = 0; j < n + 2; ++j) bytes[j] = next();
                memcpy(ram + addr - 1, bytes, n + 2);
                bool ok = !(alias && save) && !(paged && (split || (blocked && save)));
                if (ok) {
                    for (unsigned j = 0; j < n; j += w) {
                        unsigned reg = leave ? RS_BP : 7 - j / w;
                        if (save) memcpy(bytes + 1 + j, &regs[reg], w);
                        else if (reg != RS_SP) memcpy(&regs[reg], bytes + 1 + j, w);
                    }
                    regs[RS_SP] = (sp & ~mask) | ((addr - x.base[RS_SS] + (save ? 0 : n)) & mask);
                }
                if (path == RS_USER) x.ram = test_user_view(map);
                run(&x);
                RSProgress stop = rs_unpack(f->iterations);
                assert(stop.count == ok && stop.prev == ok && stop.size == ok);
                assert(f->budget == 35 - (ok ? block.op[0].cycles : 0));
                assert(!ok || x.prev_sp == sp);
                assert(!memcmp(f->r, regs, sizeof(regs)));
                assert(!memcmp(ram + addr - 1, bytes, n + 2));
                cases++;
            }
        }
    }
    free(ram);
    seed = saved_seed;
    printf("PUSHA, POPA and LEAVE: %u frame and side-exit checks OK\n", cases);
}

// Every frame has a different real-mode caller. Exercise the full
// return IP wrap and immediate SP cleanup, including stack values
// which alias the last byte of the cached call instruction.
static void far_links(void)
{
    uint32_t saved_seed = seed;
    uint8_t *ram = calloc(1, RS_LOW_SIZE);
    assert(ram);
    const uint8_t insn[][5] = {{0x9a,0xcd,0xab,0x34,0x12}, {0xcb}, {0xca,0xcd,0xfe}};
    unsigned cases = 0;
    for (unsigned t = 0; t < 3; ++t) {
        unsigned n = t == 0 ? 5 : t == 1 ? 1 : 3;
        bool call = t == 0;
        RSBlock block = {.tag = 0x1fffb};
        RSCode out;
        rs_decode_block(&block, insn[t], n, 0);
        assert(!rs_lower_chain(&block, &out, RS_V86));
        assert(rs_lower_chain(&block, &out, RS_REAL) && block.plan.count == 1);
        assert(!!(block.plan.chain_ram & RS_FAR_STACK) == call);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned i = 0; i < 4096; ++i) {
            unsigned sp = !(i & 31) ? 0 : (i & 31) == 1 ? 0xffff :
                          (i & 31) == 2 ? 0xffff - 3 : next() & 0xffff;
            RSChain x = {0};
            x.ram = ram;
            x.selector[RS_CS] = 0x1000 + i;
            x.pc = block.tag - 16 * x.selector[RS_CS];
            x.base[RS_SS] = 0x10000;
            RSFrame *f = &x.frame;
            f->r[RS_SP] = 0x71230000u | sp;
            f->budget = 26;
            uint32_t addr = x.base[RS_SS] + (uint16_t)(sp - (call ? 4 : 0));
            uint32_t before = next(), value;
            memcpy(ram + addr, &before, 4);
            bool ok = call ? sp >= 4 && addr + 4 <= block.tag : sp <= 0xfffc;
            run(&x);
            RSProgress stop = rs_unpack(f->iterations);
            assert(stop.count == ok && stop.prev == (ok && !call) && stop.size == n * ok);
            assert(f->budget == 26 - (ok ? call ? 13 : 15 : 0));
            if (ok && !call) assert(x.prev_sp == (0x71230000u | sp));
            unsigned delta = call ? -4 : 4 + (t == 2 ? 0xfecd : 0);
            if (ok) assert(f->taken == (call ? 0x1234abcdu : before));
            assert(f->r[RS_SP] == (0x71230000u | (uint16_t)(sp + delta * ok)));
            memcpy(&value, ram + addr, 4);
            uint32_t ret = (uint32_t)x.selector[RS_CS] << 16 | (uint16_t)(x.pc + 5);
            assert(value == (call && ok ? ret : before));
            cases++;
        }
    }
    free(ram);
    seed = saved_seed;
    printf("CALL FAR and RETF: %u checks of live CS, IP and stack OK\n", cases);
}

// The emitted INT probe must see a changed IVT entry on every call.
// It returns a span for the host to fill after computing lazy flags.
// An overlap anywhere in the six bytes leaves SP untouched. The
// preceding INC still completes, with its flags and clock charge.
static void interrupt_frames(void)
{
    uint32_t saved_seed = seed;
    uint8_t *ram = calloc(1, RS_LOW_SIZE);
    assert(ram);
    unsigned cases = 0;
    for (unsigned v = 0; v <= 256; ++v) {
        bool ret = v == 256;
        uint8_t bytes[] = {0x40, ret ? 0xcf : 0xcd, (uint8_t)v};
        unsigned n = ret ? 2 : 3;
        RSBlock block = {.tag = 0x4321};
        RSCode out;
        rs_decode_block(&block, bytes, n, 0);
        assert(!rs_lower_chain(&block, &out, RS_V86));
        assert(rs_lower_chain(&block, &out, RS_REAL) && block.plan.count == 2);
        assert(!!(block.plan.chain_ram & RS_LOW_IVT) != ret);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned i = 0; i < 256; ++i) {
            unsigned index = (uint8_t)v * 4u;
            int delta = (int)(i & 15) - 7;
            unsigned off = (i & 48) == 0 ? index + delta :
                           (i & 48) == 16 ? block.tag + delta :
                           (i & 48) == 32 ? 0xfffbu + delta : next();
            unsigned sp = (uint16_t)(off + (ret ? 0 : 6));
            unsigned addr = (uint16_t)off;
            bool overlaps = (addr + 5 >= block.tag && addr < block.tag + n) ||
                            (addr + 5 >= index && addr < index + 4);
            bool ok = ret ? sp <= 0xfffa : sp >= 6 && !overlaps;
            uint32_t target = next();
            uint16_t restore = (uint16_t)next();
            memcpy(ram + (ret ? addr : index), &target, 4);
            if (ret) memcpy(ram + addr + 4, &restore, 2);
            RSChain x = {0};
            x.ram = ram;
            x.pc = block.tag;
            x.interrupt = UINT32_MAX;
            RSFrame *f = &x.frame;
            unsigned carry = (i >> 6) & 1;
            f->carry = carry;
            f->r[RS_AX] = 0xfedc7fff;
            f->r[RS_SP] = 0x88330000u | sp;
            f->budget = 31;
            run(&x);
            RSProgress stop = rs_unpack(f->iterations);
            assert(stop.count == 1u + ok && stop.prev == ok && stop.size == (ok ? n : 1));
            assert(f->budget == 31 - block.op[0].cycles - (ok ? ret ? 22 : 57 : 0));
            assert(f->r[RS_AX] == 0xfedc8000 && stop.writer == 1);
            RSFlags flags = rs_exit_flags(&block, f, (RSFlags){carry | 2, 0}, stop.writer);
            assert(flags.ov && (flags.low & 0xd5) == (0x94 | carry));
            if (ok) {
                assert(x.prev_sp == (0x88330000u | sp));
                assert(f->taken == target && x.interrupt == (ret ? restore : addr));
            } else assert(x.interrupt == UINT32_MAX);
            assert(f->r[RS_SP] == (0x88330000u | (uint16_t)(sp + (ok ? ret ? 6 : -6 : 0))));
            cases++;
        }
    }
    free(ram);
    seed = saved_seed;
    printf("INT and IRET: %u live vectors, flags, frame and alias checks OK\n", cases);
}

// A register-indirect near call pushes the return IP while observing
// the old target (even SP). If the stack is not directly writable, or
// aliases the call, stop before changing it or charging the instruction.
static void register_calls(void)
{
    uint32_t saved_seed = seed;
    uint8_t *ram = calloc(1, RS_LOW_SIZE);
    assert(ram);
    TestTLB map[RS_TLB_COUNT] = {0};
    for (unsigned path = RS_REAL; path <= RS_SUPER_WP; ++path) {
        bool flat = path >= RS_FLAT, paged = rs_paged_path(path);
        unsigned w = flat ? 4 : 2;
        for (unsigned reg = 0; reg < 8; ++reg) {
            uint8_t code[] = {0xff, 0xd0 + reg};
            RSBlock b = {.tag = 0x4231};
            RSCode out;
            rs_decode_block(&b, code, sizeof(code), flat ? 3 : 0);
            assert(b.count == 1 && rs_call_reg(&b.op[0]));
            assert(rs_lower_chain(&b, &out, path) && b.plan.count == 1);
            RSNative run = rs_host_publish(out.words, out.bytes);
            assert(run);
            for (unsigned i = 0; i < 512; ++i) {
                bool alias = !(i & 7), blocked = paged && (i & 7) == 1;
                unsigned address = alias ? b.tag : 0x4400 + next() % 3000;
                map[4] = (TestTLB){0x4001, 0, ram + 0x4000, blocked ? 0x11f : 0x31f};
                page_tag(&map[4]);
                RSChain x = {0};
                x.ram = paged ? (const void *)map : ram;
                x.code = ram + b.tag;
                x.pc = flat ? b.tag : b.tag - 0x4000;
                x.base[RS_SS] = flat ? 0 : 0x4000;
                RSFrame *f = &x.frame;
                for (unsigned r = 0; r < 8; ++r) f->r[r] = next();
                uint32_t sp = flat ? address + w : 0xc1350000u + address - 0x4000 + w;
                f->r[RS_SP] = sp;
                f->budget = 17;
                uint32_t target = f->r[reg] & rs_mask(w);
                memset(ram + address - 1, 0xcc, w + 2);
                if (path == RS_USER) x.ram = test_user_view(map);
                run(&x);
                RSProgress stop = rs_unpack(f->iterations);
                bool ok = !alias && !blocked;
                assert(stop.count == ok && stop.prev == ok && stop.size == 2u * ok);
                assert(f->budget == (ok ? 10 : 17) && f->r[RS_SP] == sp - w * ok);
                if (ok) assert(x.prev_sp == sp && f->taken == target);
                uint32_t value = 0;
                memcpy(&value, ram + address, w);
                assert(value == ((ok ? x.pc + 2 : 0xccccccccu) & rs_mask(w)));
                assert(ram[address - 1] == 0xcc && ram[address + w] == 0xcc);
            }
        }
    }
    free(ram);
    seed = saved_seed;
    puts("CALL: 24576 old register, stack permission and code-alias cases OK");
}

// FF /2 and FF /6 use two independently checked translations. The
// value at [ESP-4] may be the target itself, and the stack may have a
// second linear mapping to the last byte of the executing code.
static void memory_stack(void)
{
    uint32_t saved = seed;
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t stack[8192], data[8192], expected[8192];
    unsigned total = 0;
    for (int group = 2; group <= 6; group += 4) {
        // The emitter has no separate memory-stack path for narrow
        // transfers, unpaged addressing or non-flat segment overrides.
        uint8_t code[] = {0x66, 0xff, group << 3};
        RSBlock block = {0};
        RSCode out;
        rs_decode_block(&block, code, sizeof(code), 3);
        assert(!rs_lower_chain(&block, &out, RS_USER));
        code[0] = 0x64;
        rs_decode_block(&block, code, sizeof(code), 3);
        assert(!rs_lower_chain(&block, &out, RS_SUPER));
        rs_decode_block(&block, code+1, 2, 3);
        assert(!rs_lower_chain(&block, &out, RS_FLAT));
        rs_decode_block(&block, code+1, 2, 0);
        assert(!rs_lower_chain(&block, &out, RS_REAL) && !rs_lower_chain(&block, &out, RS_V86));
    }
    for (unsigned path = RS_USER; path <= RS_SUPER_WP; ++path)
    for (int call = 0; call < 2; ++call)
    for (int addressing = 0; addressing < 4; ++addressing) {
        // INC EAX; CALL/PUSH [ESI+2*EDI+8], [ESP-4], [ESP+4] or
        // [5001h]. After PUSH, confirm a second guarded load sees it.
        uint8_t code[16] = {0x40, 0xff, call ? 0x54 : 0x74, 0x7e, 8};
        int same = addressing == 1 || addressing == 2;
        unsigned n = 5;
        if (same) {
            code[3] = 0x24;
            code[4] = addressing == 1 ? 0xfc : 4;
        } else if (addressing == 3) {
            code[2] = call ? 0x15 : 0x35;
            code[3] = 1;
            code[4] = 0x50;
            n = 7;
        }
        if (!call) {
            code[n++] = 0x8b;
            code[n++] = 0x14;
            code[n++] = 0x24;
        }
        RSBlock block = {.tag = 0x2080};
        RSCode out;
        rs_decode_block(&block, code, n, RS_OP32 | RS_AS32);
        assert(block.count == (call ? 2 : 3) && rs_stack_memory(block.op + 1));
        assert(rs_call_indirect(block.op + 1) == call);
        assert(rs_lower_chain(&block, &out, path) && block.plan.count == block.count);
        assert(block.plan.chain_ram == (rs_access(same ? RS_SS : RS_DS, false) |
                 rs_access(RS_SS, true) | (call ? 0 : rs_access(RS_SS, false))));
        assert(rs_region_node(&block) == (path == RS_USER));
        RSNative fn = rs_host_publish(out.words, out.bytes);
        assert(fn);
        for (unsigned t = 0; t < 1024; ++t) {
            unsigned offset = 128 + next() % 3500, src = 64 + next() % 3910;
            TestTLB *s = map + 4, *d = map + 5;
            *s = (TestTLB){0x4001, 0, stack, 0x31f};
            *d = (TestTLB){0x5001, 0, data, 0x31f};
            TestTLB *from = same ? s : d;
            RSChain x = {0};
            x.code = code;
            x.pc = block.tag;
            x.ram = map;
            x.prev_sp = 0x76543210;
            int ok = 0;
            switch (t & 15) {
            case 0: from->tag = 0; break;
            case 1: from->flags &= ~0x100u; break;
            case 2: from->flags &= ~(1u << rs_page_key(path, false)); break;
            case 3: from->tag ^= 0x10000000; break;
            case 4: s->flags &= ~(1u << rs_page_key(path, true)); break;
            case 5: s->flags &= ~0x200u; break;
            case 6: s->tag = 0; break;
            case 7: offset = 4093 + next() % 3; break;
            case 8: x.code = stack + offset + 3; break;
            case 9: x.code = stack + offset + 1 - n; break;
            case 10: src = 4093 + next() % 3; ok = addressing != 0; break;
            case 11: x.code = stack + offset + 4; ok = 1; break;
            case 12: x.code = stack + offset - n; ok = 1; break;
            case 13: offset = addressing == 2 ? 4084 : 4092; ok = 1; break;
            default: ok = 1; break;
            }
            page_tag(s);
            page_tag(d);
            if (same) src = offset + (addressing == 1 ? 0 : 8);
            if (addressing == 3) src = 1;
            uint32_t target = next(), sp = 0x4004 + offset;
            memset(stack, 0xa5, sizeof(stack));
            memcpy(from->page + src, &target, 4);
            memcpy(expected, stack, sizeof(expected));
            uint32_t result = call ? block.tag + n : target;
            if (ok) memcpy(expected + offset, &result, 4);
            RSFrame *f = &x.frame;
            f->budget = 31;
            f->carry = t & 1;
            f->r[RS_AX] = 0x7fffffff;
            f->r[RS_DX] = 0x89abcdef;
            f->r[RS_DI] = 19;
            f->r[RS_SI] = 0x5000 + src - 46;
            f->r[RS_SP] = sp;
            if (path == RS_USER) x.ram = test_user_view(map);
            fn(&x);
            RSProgress p = rs_unpack(f->iterations);
            if (p.count != (ok ? block.count : 1) || p.size != (ok ? n : 1)) {
                fprintf(stderr, "memory stack path=%u call=%d form=%d trial=%u expected=%d got=%u/%u\n",
                        path, call, addressing, t, ok, p.count, p.size);
                abort();
            }
            assert(p.writer == 1 && f->r[RS_AX] == 0x80000000u);
            RSFlags flags = rs_exit_flags(&block, f, (RSFlags){2 | (t & 1), 0}, p.writer);
            assert(flags.ov && (flags.low & 0xd5) == (0x94 | (t & 1)));
            assert(p.prev == (ok && call) && x.prev_sp == (ok && call ? sp : 0x76543210));
            assert(f->r[RS_SP] == sp - 4 * ok);
            assert(f->r[RS_DX] == (ok && !call ? target : 0x89abcdef));
            assert(!ok || !call || f->taken == target);
            assert(!memcmp(stack, expected, sizeof(stack)));
            int clocks = block.op[0].cycles;
            if (ok) for (unsigned j = 1; j < block.count; ++j) clocks += block.op[j].cycles;
            assert(f->budget == 31 - clocks);
            ++total;
        }
    }
    seed = saved;
    printf("PUSH/CALL memory: %u two-page, overlap, flags and restart checks OK\n", total);
}

// Decode register transfers with every Mod value (including values
// that would require a SIB or displacement for normal instructions).
// CPL guards must survive compilation even when no RAM is needed.
// INVLPG computes the exact linear address without dereferencing it.
static void control_transfers(void)
{
    uint32_t saved = seed;
    unsigned writes = 0, pages = 0;
    for (unsigned path = RS_FLAT; path <= RS_SUPER_WP; ++path) {
        RSBlock b = {0};
        RSCode out;
        for (unsigned cr = 0; cr < 4; ++cr) {
            if (cr == 1) continue;
            for (unsigned i = 0; i < 512; ++i) {
                unsigned dst = i & 7, src = (i >> 3) & 7, write = 2 + (i >> 8);
                unsigned mod = i & 0xc0;
                uint8_t code[] = {
                    0x66, 0x0f, 0x20, mod | cr*8 | dst,
                    0x0f, 0x22, (mod ^ 0xc0) | write*8 | src,
                    0x40
                };
                rs_decode_block(&b, code, sizeof(code), 3);
                assert(b.size == 7 && b.count == 2);
                assert(b.op[0].kind == RS_READ_CR && b.op[0].width == 4);
                assert(b.op[1].kind == RS_WRITE_CR && b.op[1].extra == write);
                assert(!rs_lower(&b, &out));
                bool compiled = rs_lower_chain(&b, &out, path);
                if (path == RS_USER) { assert(!compiled); continue; }
                assert(compiled && b.plan.count == 2 && b.plan.chain_ram == RS_PRIVILEGED);
                RSNative run = rs_host_publish(out.words, out.bytes);
                assert(run);
                for (unsigned t = 0; t < 8; ++t) {
                    RSChain x = {0};
                    uint32_t expect[8], values[4];
                    for (unsigned r = 0; r < 8; ++r) expect[r] = x.frame.r[r] = next();
                    for (unsigned c = 0; c < 4; ++c) values[c] = x.control[c] = next();
                    x.frame.budget = 12;
                    expect[dst] = values[cr];
                    run(&x);
                    RSProgress stop = rs_unpack(x.frame.iterations);
                    assert(stop.count == 2 && stop.size == 7 && !stop.writer);
                    assert(x.frame.budget == -10 && x.frame.taken == expect[src]);
                    assert(!memcmp(x.frame.r, expect, sizeof(expect)));
                    assert(!memcmp(x.control, values, sizeof(values)));
                    writes++;
                }
            }
        }
        for (unsigned sib = 0; sib < 256; ++sib) {
            uint8_t code[] = {0x0f, 0x01, 0x7c, sib, 0xe1};
            rs_decode_block(&b, code, sizeof(code), 3);
            assert(b.size == sizeof(code) && b.count == 1 && !rs_lower(&b, &out));
            bool compiled = rs_lower_chain(&b, &out, path);
            if (path == RS_USER) { assert(!compiled); continue; }
            unsigned base = sib & 7, index = (sib >> 3) & 7;
            unsigned seg = base == RS_SP || base == RS_BP ? RS_SS : RS_DS;
            assert(compiled && b.plan.chain_ram == (RS_PRIVILEGED | rs_access(seg, false)));
            RSNative run = rs_host_publish(out.words, out.bytes);
            assert(run);
            for (unsigned t = 0; t < 16; ++t) {
                RSChain x = {0}; // no RAM or valid translation
                uint32_t expect[8];
                for (unsigned r = 0; r < 8; ++r) expect[r] = x.frame.r[r] = next();
                x.frame.budget = 1;
                uint32_t address = expect[base] - 31;
                if (index != RS_SP) address += expect[index] << (sib >> 6);
                run(&x);
                RSProgress stop = rs_unpack(x.frame.iterations);
                assert(stop.count == 1 && stop.size == 5 && !stop.writer);
                assert(x.frame.budget == -10 && x.frame.taken == address);
                assert(!memcmp(x.frame.r, expect, sizeof(expect)));
                pages++;
            }
        }
    }
    seed = saved;
    assert(writes == 36864 && pages == 12288);
    printf("System: %u CR transfers, %u INVLPG addresses OK\n", writes, pages);
}

static void virtual_dos(void)
{
    const uint8_t dos[] = {
        0x50, 0x5b, 0x46,       // push ax, pop bx, inc si
        0x67,0x89,0x1f,         // mov [edi],bx
        0x67,0x8b,0x07,         // mov ax,[edi]
        0x49, 0x75,0xf4         // dec cx, jnz
    };
    RSBlock b = {0};
    RSCode out;
    rs_decode_block(&b, dos, sizeof(dos), 0);
    assert(rs_lower_chain(&b, &out, RS_V86) && b.plan.path == RS_V86 && b.plan.count == 7);
    RSNative run = rs_host_publish(out.words, out.bytes);
    assert(run);
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t stack[4096], data[4096], clean[4096];
    memset(clean, 0xcc, sizeof(clean));
    for (unsigned t = 0; t < 32768; ++t) {
        memcpy(stack, clean, 4096);
        memcpy(data, clean, 4096);
        unsigned index = next() % RS_TLB_COUNT;
        // Different tag, same slot regardless of the configured TLB size.
        unsigned address = (RS_TLB_COUNT + index) * 4096;
        unsigned slot = (index + 3) & RS_TLB_MASK;
        unsigned offset = 64 + (next() % 3900);
        TestTLB *d = &map[index], *s = &map[slot];
        *d = (TestTLB){address | 1, 0, data, 0x312};
        *s = (TestTLB){slot*4096u | 1, 0, stack, 0x312};
        RSChain x = {0};
        RSFrame *f = &x.frame;
        x.ram = map;
        x.base[RS_SS] = slot * 4096;
        x.base[RS_DS] = address;
        x.code = clean;
        f->budget = 200;
        f->r[RS_AX] = 0x52539821;
        f->r[RS_BX] = 0x1357abcd;
        f->r[RS_SI] = 0x7fff;
        f->r[RS_CX] = 2;
        f->r[RS_DI] = offset;
        f->r[RS_SP] = 0xa53c0200;
        unsigned want = 3;
        switch (t & 31) {
        case 0: d->tag &= ~1u; break;
        case 1: d->tag ^= 0x40000; break;
        case 2: d->flags &= ~0x200u; break;
        case 3: d->flags &= ~0x10u; break;
        case 4: d->flags &= ~2u; want = 4; break;
        case 5: d->flags &= ~0x100u; want = 4; break;
        case 6: f->r[RS_DI] = 4095; break;
        case 7: f->r[RS_DI] = UINT32_MAX; break;
        case 8: f->r[RS_DI] += 0x40000; d->tag += 0x40000; break;
        case 9: x.code = data + offset + 1; break;
        case 10: x.code = data + offset; break;
        case 11: x.code = data + offset - (sizeof(dos) - 1); break;
        case 12: x.code = data + offset + 2; want = 7; break;
        case 13: x.code = data + offset - sizeof(dos); want = 7; break;
        case 14: s->tag = 0; want = 0; break;
        case 15: s->flags &= ~0x10u; want = 0; break;
        case 16: s->flags &= ~2u; want = 1; break;
        case 17: x.code = stack + 511; want = 0; break;
        case 18: d->page = NULL; d->flags = 0; break;
        default: want = 7; break;
        }
        page_tag(d);
        page_tag(s);
        run(&x);
        RSProgress stop = rs_unpack(f->iterations);
        assert(stop.count == want && stop.writer == (want >= 6 ? 6 : want >= 3 ? 3 : 0));
        assert(f->r[RS_BX] == (want > 1 ? 0x13579821 : 0x1357abcd));
        assert(f->r[RS_SP] == (want == 1 ? 0xa53c01fe : 0xa53c0200));
        assert(f->r[RS_SI] == (want >= 3 ? 0x8000 : 0x7fff));
        assert(f->r[RS_CX] == (want == 7 ? 1 : 2));
        unsigned cycles = 0;
        for (unsigned j = 0; j < want; ++j) cycles += b.op[j].cycles;
        assert(f->budget == (int)(200 - cycles));
        if (want) { clean[510] = 0x21; clean[511] = 0x98; }
        assert(!memcmp(stack, clean, sizeof(clean)));
        clean[510] = clean[511] = 0xcc;
        if (want >= 4) { clean[offset] = 0x21; clean[offset+1] = 0x98; }
        assert(!memcmp(data, clean, sizeof(clean)));
        clean[offset] = clean[offset+1] = 0xcc;
    }
    const uint8_t privileged[] = {0x9c, 0x9d, 0xc3};
    for (unsigned i = 0; i < 2; ++i) {
        rs_decode_block(&b, privileged+i, sizeof(privileged)-i, 0);
        assert(rs_lower_chain(&b, &out, RS_V86) && b.plan.requires_if);
    }
    const uint8_t disable[] = {0x40,0xfa,0xfc,0x9c,0xc3};
    rs_decode_block(&b, disable, sizeof(disable), 0);
    assert(rs_lower_chain(&b, &out, RS_V86) && b.plan.requires_if && b.plan.count == 3);
    assert(rs_lower_chain(&b, &out, RS_REAL) && !b.plan.requires_if && b.plan.count == 3);
    assert(rs_lower_chain(&b, &out, RS_SUPER) == false);
    const uint8_t popfd[] = {0x5a,0x9d,0x42};
    rs_decode_block(&b, popfd, sizeof(popfd), RS_OP32 | RS_AS32);
    assert(rs_lower_chain(&b, &out, RS_USER) && !b.plan.requires_if && b.plan.count == 2);
    puts("V86: 32768 guarded stack, descriptor, physical alias and page cases OK");
}

// A store followed by a load of the very same physical word through
// another window. Induce an unexpected VM exit *after* the stores.
static void check_rollback(RSVirtual *vm)
{
    const uint8_t alias[] = {0x89,0x07, 0x8b,0x17, 0x43,0x49, 0x75,0xf8};
    RSBlock b = {0};
    RSCode code;
    rs_decode_block(&b, alias, sizeof(alias), 0);
    assert(rs_lower(&b, &code) && b.plan.nmem == 2 && b.plan.loop);
    uint8_t ram[64] = {0}, expect[64] = {0};
    RSFrame s = { .r = {0x1234,5,0,16}, .budget = 4000 };
    s.window[0] = rs_window((uintptr_t)ram, 0, 62);
    s.window[1] = rs_window((uintptr_t)ram, 8, 48);
    RSFrame original = s;
    unsigned ret = code.bytes / 4 - 1;
    assert(code.words[ret] == 0xd65f03c0);
    code.words[ret] = 0xd4000022; // HVC #1
    assert(!rs_vm_memory(vm, code.words, code.bytes, &b, &s));
    assert(!memcmp(ram, expect, sizeof(ram)) && !memcmp(&s, &original, sizeof(s)));
    code.words[ret] = 0xd65f03c0;
    assert(rs_vm_memory(vm, code.words, code.bytes, &b, &s));
    for (unsigned i = 16; i < 21; ++i) expect[i] = 0x34;
    expect[21] = 0x12;
    assert(!memcmp(ram, expect, sizeof(ram)) && s.r[RS_DX] == 0x1234 && s.iterations == 5);
}

// The same code and DTLB values must be interpreted differently by the
// kernel with and without CR0.WP, and by user tasks at the same address.
// Vary access bits independently of the frame, including invalid or
// non-direct pages whose host pointer must not be used.
static void flat_protected(void)
{
    const uint8_t program[] = {
        0x50, 0x5b, 0x46,       // push eax, pop ebx, inc esi
        0x89,0x5f,0x04,         // mov [edi+4],ebx
        0x8b,0x57,0x04,         // mov edx,[edi+4]
        0x49,                   // dec ecx
        0xe8,0x40,0,0,0         // call pc+15+64
    };
    const uint8_t epilogue[] = {
        0x9c, 0x5a,             // pushfd, pop edx
        0xc2, 0x80, 0x00        // ret 128
    };
    RSBlock b = {0}, end = {0};
    RSCode out;
    uint32_t saved_seed = seed;
    uint8_t stack[4096], data[4096], clean[4096];
    TestTLB map[RS_TLB_COUNT] = {0};
    for (unsigned path = RS_USER; path <= RS_SUPER_WP; ++path) {
        unsigned write = path == RS_USER ? 16 : path == RS_SUPER ? 4 : 8;
        unsigned read = path == RS_USER ? 2 : 1;
        rs_decode_block(&b, program, sizeof(program), RS_OP32 | RS_AS32);
        assert(rs_lower_chain(&b, &out, path) && b.plan.path == path && b.plan.count == 7);
        RSNative run = rs_host_publish(out.words, out.bytes);
        rs_decode_block(&end, epilogue, sizeof(epilogue), RS_OP32 | RS_AS32);
        assert(rs_lower_chain(&end, &out, path) && end.plan.count == 3);
        RSNative ret = rs_host_publish(out.words, out.bytes);
        assert(run && ret);
        for (unsigned i = 0; i < 32768; ++i) {
            memset(clean, 0xcc, sizeof(clean));
            memcpy(stack, clean, sizeof(stack));
            memcpy(data, clean, sizeof(data));
            unsigned frame = next() & ~4095u, offset = 32 + next() % 4000;
            unsigned top = frame + 3 * 4096;
            TestTLB *d = &map[frame >> 12 & RS_TLB_MASK], *s = &map[top >> 12 & RS_TLB_MASK];
            *d = (TestTLB){frame | 1, 0, data, 0x300 | read | write};
            *s = (TestTLB){top | 1, 0, stack, 0x300 | read | write};
            RSChain x = {0};
            x.ram = map;
            x.code = clean;
            x.pc = next();
            RSFrame *f = &x.frame;
            uint32_t value = next(), base = top + 0x800;
            f->r[RS_AX] = value;
            f->r[RS_CX] = 2;
            f->r[RS_SI] = 0x7fffffff;
            f->r[RS_DI] = frame + offset - 4;
            f->r[RS_SP] = base;
            f->carry = next() & 1;
            f->budget = 97;
            unsigned want = 3;
            switch (i & 31) {
            case 0: d->tag &= ~1u; break;
            case 1: d->tag ^= 0x10000000; break;
            case 2: d->flags &= ~0x200u; break;
            case 3: d->flags = 0x31f & ~write; break;
            case 4: d->flags = 0x31f & ~read; want = 4; break;
            case 5: d->flags &= ~0x100u; want = 4; break;
            case 6: f->r[RS_DI] = frame + 4090; break;
            case 7:
                // [EDI+4] starts on the following page. Do not let
                // an earlier trial leave a valid tag for that mapping.
                map[((frame >> 12) + 1) & RS_TLB_MASK].tag = 0;
                f->r[RS_DI] = frame + 4093;
                break;
            case 8: x.code = data + offset + 3; break;
            case 9: x.code = data + offset - (sizeof(program) - 1); break;
            case 10: x.code = data + offset + 4; want = 7; break;
            case 11: x.code = data + offset - sizeof(program); want = 7; break;
            case 12: s->tag = 0; want = 0; break;
            case 13: s->flags = 0x31f & ~write; want = 0; break;
            case 14: s->flags = 0x31f & ~read; want = 1; break;
            case 15: x.code = stack + 0x7fd; want = 0; break;
            case 16: d->page = NULL; d->flags = 0; break;
            default: want = 7; break;
            }
            page_tag(d);
            page_tag(s);
            if (path == RS_USER) x.ram = test_user_view(map);
            run(&x);
            RSProgress stop = rs_unpack(f->iterations);
            assert(stop.count == want && stop.writer == (want == 7 ? 6 : want >= 3 ? 3 : 0));
            assert(f->r[RS_BX] == (want > 1 ? value : 0) && f->r[RS_DX] == (want == 7 ? value : 0));
            assert(f->r[RS_SP] == base - ((want == 1 || want == 7) ? 4 : 0));
            assert(f->r[RS_SI] == 0x7fffffffu + (want >= 3));
            assert(f->r[RS_CX] == (want == 7 ? 1 : 2));
            unsigned cycles = 0;
            for (unsigned j = 0; j < want; ++j) cycles += b.op[j].cycles;
            assert(f->budget == (int)(97 - cycles));
            uint32_t word = want == 7 ? x.pc + sizeof(program) : value;
            if (want) memcpy(clean + 0x7fc, &word, 4);
            assert(!memcmp(stack, clean, sizeof(clean)));
            memset(clean + 0x7fc, 0xcc, 4);
            if (want >= 4) memcpy(clean + offset, &value, 4);
            assert(!memcmp(data, clean, sizeof(clean)));
            if (want == 7) {
                assert(stop.prev && x.prev_sp == base);
                x.push_flags = next();
                ret(&x);
                assert(rs_unpack(f->iterations).count == 3);
                assert(f->taken == word && f->r[RS_SP] == base + 128);
                assert(f->r[RS_DX] == x.push_flags && x.prev_sp == base - 4);
            }
        }
    }
    seed = saved_seed;
    puts("PM32: 98304 user, supervisor, WP, stack and alias cases OK");
}

// On a non-direct supervisor mapping only the precise physical ID
// register can be sampled from the current CPU. Exercise both outcomes
// of the same native guard, alternating CPU identities and CR0.WP.
static void local_id(void)
{
    const uint8_t program[] = {
        0x8b,0x47,0x20,       // mov eax,[edi+20h]
        0xc1,0xe8,0x18,       // shr eax,24
        0x01,0xc1,            // add ecx,eax
        0xeb,0x00             // jmp next
    };
    RSBlock block = {0};
    RSCode out;
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t data[4096] = {0};
    data[0x23] = 0x45;
    const uint32_t local = 0xfee00000u;
    for (unsigned path = RS_USER; path <= RS_SUPER_WP; ++path) {
        rs_decode_block(&block, program, sizeof(program), RS_OP32 | RS_AS32);
        assert(rs_lower_chain(&block, &out, path) && block.plan.count == 4);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned i = 0; i < 32768; ++i) {
            uint32_t base = (i * 181u) << 12;
            TestTLB *d = &map[(base >> 12) & RS_TLB_MASK];
            *d = (TestTLB){base | 1, local, NULL, 3};
            RSChain x = { .ram = map, .local_address = local + 0x20, .local_value = (i >> 4 & 7) << 24 };
            RSFrame *f = &x.frame;
            f->r[RS_DI] = base;
            f->r[RS_AX] = 0x12345678;
            f->r[RS_CX] = 17;
            f->budget = 65;
            bool accept = false;
            uint32_t value = x.local_value >> 24;
            switch (i & 15) {
            case 0: d->tag &= ~1u; break;
            case 1: d->tag ^= 0x80000000; break;
            case 2: d->flags = 0; break;
            case 3: x.local_address = 0; break;
            case 4: d->physical = 0xfec00000; break;
            case 5: d->physical += 4096; break;
            case 6: f->r[RS_DI] += 0x370; break; // timer
            case 7: f->r[RS_DI] += 1; break;
            case 8: d->physical = x.local_address = 0; f->r[RS_DI] -= 0x20; break;
            case 9: d->physical = 0; d->page = data; d->flags |= 256; value = 0x45; accept = true; break;
            case 10: d->page = data; d->flags |= 256; f->r[RS_DI] += 4093 - 0x20; break;
            case 11: x.local_value = UINT32_MAX; value = 255; accept = path != RS_USER; break;
            default: accept = path != RS_USER; break;
            }
            unsigned clocks = 0;
            if (accept) for (unsigned j = 0; j < 4; ++j) clocks += block.op[j].cycles;
            page_tag(d);
            if (path == RS_USER) x.ram = test_user_view(map);
            run(&x);
            assert(rs_unpack(f->iterations).count == (accept ? 4 : 0));
            assert(f->budget == 65 - (int)clocks);
            assert(f->r[RS_AX] == (accept ? value : 0x12345678));
            assert(f->r[RS_CX] == 17 + (accept ? value : 0));
        }
    }
    puts("xAPIC: 98304 physical ID, read permission, remap and device guards OK");
}

// A block may be entered with A20 on, off, then on again. Exercise
// both banks, unaligned accesses, device holes, partial writes to code,
// and a failed access after an earlier flag writer.
static void flat_hma(void)
{
    static uint8_t ram[0x110004], ext[0x160004];
    const uint8_t program[] = {0x46, 0x8b,0x1f, 0x89,0x07, 0x49, 0x75,0xf8};
    const uint32_t bases[] = {0, 0x9f000, 0xa0000, 0xff000, 0x100000, 0x108000,
                              0x110000, 0x120000, 0x130000, 0x140000, 0x150000, 0x160000,
                              0x200000, 0xfee00000, 0xfffffffc};
    const uint32_t tags[] = {0x2000, 0x100b12, 0x108013, 0x11002c, 0x137050};
    uint32_t devices[] = {0, 3, 0, 0, 0};
    uint32_t count = 0;
    for (unsigned k = 0; k < sizeof(tags)/sizeof(tags[0]); ++k) {
        RSBlock block = { .tag = tags[k] };
        RSCode out;
        rs_decode_block(&block, program, sizeof(program), RS_OP32 | RS_AS32);
        assert(rs_lower_chain(&block, &out, RS_FLAT) && block.plan.count == 5);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned i = 0; i < 8; ++i) {
            devices[3] = (i & 4) ? 0x80000000u : 0;
            for (unsigned j = 0; j <= sizeof(bases)/sizeof(bases[0]); ++j) {
                uint32_t base = j == sizeof(bases)/sizeof(bases[0]) ? block.tag : bases[j];
                for (int d = -1024; d <= 1024; ++d) {
                    RSChain x = { .ram = ram, .pc = block.tag, .hma = (i & 1) ? 0x100000u : 0u,
                                  .banks = (i & 2) ? 5 : 0, .devices = devices, .extended = ext };
                    uint32_t addr = base + d, first = 0x1f32acc1, value = 0x45ab9876;
                    bool mapped = addr <= 0xa0000-4 ||
                        ((i & 1) && addr >= 0x100000 && addr <= 0x110000-4) ||
                        ((i & 2) && addr >= 0x110000 && addr <= 0x160000-4 &&
                         !devices[(addr - 0x110000) >> 16] && (addr >> 16) == ((addr+3) >> 16));
                    uint8_t *mem = addr >= 0x110000 ? ext : ram;
                    bool store = mapped && (addr + 4 <= block.tag || addr >= block.tag + block.size);
                    unsigned want = store ? 5 : mapped ? 2 : 1;
                    if (addr <= 0x160000) memcpy(mem + addr, &first, 4);
                    RSFrame *f = &x.frame;
                    f->r[RS_DI] = addr;
                    f->r[RS_AX] = value;
                    f->budget = 77;
                    run(&x);
                    RSProgress stop = rs_unpack(f->iterations);
                    assert(stop.count == want && stop.writer == (store ? 4 : 1));
                    assert(f->r[RS_BX] == (mapped ? first : 0) && f->r[RS_SI] == 1);
                    assert(f->r[RS_CX] == (store ? UINT32_MAX : 0));
                    unsigned clocks = 0;
                    for (unsigned n = 0; n < want; ++n) clocks += block.op[n].cycles;
                    assert(f->budget == 77 - (int)clocks);
                    if (addr <= 0x160000) assert(!memcmp(mem + addr, store ? &value : &first, 4));
                    count++;
                }
            }
        }
    }
    printf("PM32: %u A20, HMA, XMS, device and code-alias guards OK\n", count);
}

// Only paged supervisor loads can borrow a direct kernel FS page.
// Keep a completed register move on a miss, but never retire the load
// or use the user mapping or the CPU-local ID in place of ordinary RAM.
static void supervisor_segment(void)
{
    const uint8_t code[] = {
        0x89,0xca, 0x64,0xa1,0x20,0,0,0, 0x89,0xc3
    };
    TestTLB map[RS_TLB_COUNT] = {0};
    uint8_t data[4096] = {0};
    RSBlock block = {.tag = 0x5000};
    RSCode out;
    for (unsigned path = RS_SUPER; path <= RS_SUPER_WP; ++path) {
        rs_decode_block(&block, code, sizeof code, RS_OP32 | RS_AS32);
        assert(block.count == 3 && rs_lower_chain(&block, &out, path));
        assert(block.plan.count == 3 && block.plan.chain_ram == RS_PAGED_FS_R);
        assert(!rs_region_node(&block));
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        unsigned clocks = 0;
        for (unsigned j = 0; j < 3; ++j) clocks += block.op[j].cycles;
        for (unsigned i = 0; i < 4096; ++i) {
            uint32_t addr = (i * 181u << 12) + 0x20;
            switch (i & 15) {
            case 1: addr += 1; break;
            case 2: addr += 4092 - 0x20; break;
            case 3: addr = 4; break; // linear sum wraps to the first page
            case 4: addr += 4093 - 0x20; break;
            case 5: addr = 0xffffffff; break;
            }
            TestTLB *p = &map[(addr >> 12) & RS_TLB_MASK];
            *p = (TestTLB){(addr & ~4095u) | 1, 0, data, 0x101};
            bool hit = (i & 15) < 4 || (i & 15) >= 10;
            switch (i & 15) {
            case 6: p->tag ^= 0x80000000; break;
            case 7: p->tag = 0; break;
            case 8: p->flags = 0x102; break; // user only
            case 9: p->flags = 1; p->physical = 0xfee00000; p->page = NULL; break;
            }
            page_tag(p);
            RSChain x = { .ram = map, .fs_base = addr - 0x20,
                          .local_address = 0xfee00020, .local_value = 0xa5000000 };
            RSFrame *s = &x.frame;
            uint32_t v = 0x32100000 + i;
            if (hit) memcpy(data + (addr & 4095), &v, 4);
            s->budget = 100;
            s->r[RS_CX] = i + 1;
            s->r[RS_AX] = 0x6789;
            s->r[RS_BX] = 0x9876;
            run(&x);
            assert(rs_unpack(s->iterations).count == (hit ? 3 : 1));
            assert(s->r[RS_DX] == i + 1);
            assert(s->r[RS_AX] == (hit ? v : 0x6789));
            assert(s->r[RS_BX] == (hit ? v : 0x9876));
            assert(s->budget == 100 - (int)(hit ? clocks : block.op[0].cycles));
        }
        block.op[1].disp = 4092;
        assert(rs_lower_chain(&block, &out, path));
        block.op[1].disp = 4093;
        assert(!rs_lower_chain(&block, &out, path));
        block.op[1].disp = 0;
        block.op[1].base = RS_SI;
        assert(!rs_lower_chain(&block, &out, path));
        block.op[1].base = RS_NONE;
        block.op[1].src = RS_AX;
        block.op[1].dst = RS_MEM;
        assert(!rs_lower_chain(&block, &out, path));
    }
    puts("chain: 8192 paged supervisor FS reads, MMIO and partial exits");
}

// Read-only, write-only and mixed chains need distinct FS guards.
static void user_segment(void)
{
    const uint8_t code[] = {
        0x64,0xa1,0,0,0,0, 0x89,0xca,
        0x64,0x89,0x15,0xfc,0x0f,0,0, 0x8b,0xc8
    };
    RSBlock b = {.tag = 0x5000};
    RSCode out;
    for (unsigned write = 0; write < 2; ++write) {
        unsigned start = write ? 8 : 0, size = write ? sizeof code - start : 8;
        rs_decode_block(&b, code + start, size, RS_OP32 | RS_AS32);
        // The modern user path links two-instruction fragments.
        assert(b.count == 2 && rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.count == 2);
        assert(b.plan.chain_ram == (write ? RS_PAGED_FS_W : RS_PAGED_FS_R));
        assert(!rs_region_node(&b));
    }
    rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
    assert(b.count == 4 && !rs_lower_chain(&b, &out, RS_SUPER));
    assert(rs_lower_chain(&b, &out, RS_USER) && b.plan.count == 4);
    assert(b.plan.chain_ram == RS_PAGED_FS && !rs_region_node(&b));
    RSNative fn = rs_host_publish(out.words, out.bytes);
    assert(fn);
    static RSUserMap pages;
    uint8_t ram[3][4096] = {0}, original[4096] = {0};
    for (unsigned i = 0; i < 3; ++i)
        rs_user_grant(&pages, (i+1) * 4096 | rs_user_bits(), ram[i]);
    rs_user_grant(&pages, 0x5000 | rs_user_bits(), original);
    for (unsigned i = 0; i < 1024; ++i) {
        unsigned slot = i % 3;
        RSChain x = {.ram = &pages, .fs_base = (slot + 1) * 4096, .code = original};
        x.frame.r[RS_CX] = 0x32100000 + i;
        x.frame.budget = 500;
        uint32_t a = 0x11110000 + i, z = 0;
        memcpy(ram[slot], &a, 4);
        memset(ram[slot] + 4092, 0, 4);
        if (i & 4) x.fs_base += 1;
        if (i & 8) x.fs_base = 0x4000; // no read permission
        if (i & 16) x.fs_base = 0x1ffe; // initial read crosses the page
        if (i & 32) {
            x.fs_base = (slot + 1) * 4096;
            x.code = ram[slot] + 4092; // exact alias of the destination
        }
        fn(&x);
        RSProgress p = rs_unpack(x.frame.iterations);
        memcpy(&z, ram[slot] + 4092, 4);
        if (i & 32) assert(p.count == 2 && x.frame.r[RS_AX] == a && z == 0);
        else if (i & 24) assert(!p.count && z == 0);
        else if (i & 4) assert(p.count == 2 && z == 0);
        else assert(p.count == 4 && x.frame.r[RS_CX] == a && z == 0x32100000 + i);
    }
    b.op[0].disp = 4093;
    assert(!rs_lower_chain(&b, &out, RS_USER));
    b.op[0].disp = 0;
    b.op[0].index = RS_SI;
    assert(!rs_lower_chain(&b, &out, RS_USER));
    puts("chain: 1024 paged user segment changes, aliases and partial exits");
}

// Cross the zero-count path with carry/zero consumers, high bytes,
// self-shifts, an incoming writer, and a rejected following data read.
static void count_shifts(void)
{
    uint32_t saved_seed = seed;
    unsigned cases = 0;
    for (unsigned w = 1; w <= 4; w *= 2)
    for (unsigned preset = 0; preset <= RS_386; preset += RS_386)
    for (unsigned group = 4; group < 8; ++group)
    for (unsigned dst = 0; dst < 8; ++dst)
    for (unsigned prior = 0; prior < 2; ++prior) {
        uint8_t bytes[24] = {0x39,0xd0}; // cmp eax,edx
        unsigned n = prior ? 2 : 0;
        if (w == 2) bytes[n++] = 0x66;
        bytes[n++] = w == 1 ? 0xd2 : 0xd3;
        bytes[n++] = 0xc0 | (group << 3) | dst;
        if (prior) {
            bytes[n++] = 0x83; bytes[n++] = 0xd7; bytes[n++] = 0; // adc edi,0
        } else {
            const uint8_t tail[] = {
                0x0f,0x92,0xc3, 0x0f,0x94,0xc7, // setb bl, sete bh
                0x8b,0x3d,0,0,0x0a,0            // mov edi,[a0000h] (guard)
            };
            memcpy(bytes+n, tail, sizeof(tail));
            n += sizeof(tail);
        }
        RSBlock b = {0};
        RSCode out;
        rs_decode_block(&b, bytes, n, RS_OP32 | RS_AS32 | preset);
        assert(rs_lower_chain(&b, &out, RS_FLAT) && b.plan.count == b.count);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned j = 0; j < 1024; ++j) {
            RSChain x = {0};
            RSFrame *s = &x.frame;
            for (unsigned i = 0; i < 8; i++) s->r[i] = next();
            s->r[RS_CX] = (s->r[RS_CX] & ~255u) | (j & 255);
            RSFlags f = {next() & 0xff, (next() & 1) << 15}, expected = f;
            s->carry = f.low & RS_CF;
            s->zero_value = !(f.low & RS_ZF);
            s->budget = 128;
            RSFrame ref = *s;
            if (prior) rs_alu(RS_CMP, 4, ref.r[RS_AX], ref.r[RS_DX], &expected);
            uint32_t value = rs_shift(b.op + prior, get(&ref, dst, w), ref.r[RS_CX], &expected);
            set(&ref, dst, w, value);
            if (prior) ref.r[RS_DI] = rs_alu(RS_ADC, 4, ref.r[RS_DI], 0, &expected);
            else {
                set(&ref, 3, 1, expected.low & RS_CF);
                set(&ref, 7, 1, !!(expected.low & RS_ZF));
            }
            run(&x);
            RSProgress stop = rs_unpack(s->iterations);
            assert(stop.count == 3 && stop.size == n - (prior ? 0 : 6));
            f = rs_exit_flags(&b, s, f, stop.writer);
            assert(f.low == expected.low && f.ov == expected.ov);
            assert(!memcmp(ref.r, s->r, sizeof(ref.r)));
            int32_t clocks = b.op[0].cycles + b.op[1].cycles + b.op[2].cycles + (j & 31);
            assert(s->budget == 128 - clocks);
            ++cases;
        }
    }
    seed = saved_seed;
    printf("CL: %u counts, carry, zero, high bytes and guarded exits OK\n", cases);
}

static void bios_hooks(void)
{
    const uint32_t edges[] = {0xc8000, 0xd8000, 0xf8000, 0x100000, 0xfffe0, 0};
    for (unsigned i = 0; i < sizeof(edges) / sizeof(*edges); i++)
    for (int d = -RS_MAX_BYTES; d <= RS_MAX_BYTES; ++d) {
        uint32_t pc = edges[i] + d;
        bool rom = false, pci = false;
        for (unsigned n = 1; n <= RS_MAX_BYTES; ++n) {
            uint32_t p = pc + n - 1;
            rom |= (p >= 0xc8000 && p < 0xd8000) || (p >= 0xf8000 && p < 0x100000);
            pci |= p + 1 == 0xfffe0;
            assert(rs_rom_padding(pc, n) == !rom);
            assert(rs_pci_padding(pc, n, 0xfffe0) == !pci);
            assert(rs_pci_padding(pc, n, 0));
        }
    }
    RSBlock block;
    RSCode code;
    const uint8_t pad[] = {0x90,0x90,0x90,0x41,0x4a,0x75,0xf9};
    for (unsigned m = 0; m < 4; m++) {
        rs_decode_block(&block, pad, sizeof(pad), m);
        assert(block.padding && block.count == 6 && !block.op[0].cycles);
        assert(rs_lower(&block, &code) && block.plan.loop);
        for (int i = 0; i < 64; ++i) test(&block, &code, NULL);
        const uint8_t pause[] = {0xf3,0x90};
        rs_decode_block(&block, pause, sizeof(pause), m);
        assert(!block.padding && block.op[0].kind == RS_SERVICE);
    }
}

// Never depend on the code size distribution of the random sample
// to exercise arena rollover. Publish a real, bounded translation with
// trailing zero padding if the sample still fits in one generation.
static void exercise_rollover(void)
{
    if (rs_host_generation() != 1) return;
    const uint8_t bytes[] = {0x89,0xd8, 0x01,0xc8, 0x83,0xef,1, 0x75,0xf7};
    RSBlock b = {0};
    RSCode code = {0};
    rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
    assert(rs_lower(&b, &code) && b.plan.loop);
    unsigned limit = (128u * 1024u * 1024u) / sizeof code.words;
    RSNative fn = NULL;
    while (rs_host_generation() == 1 && limit) {
        --limit;
        fn = rs_host_publish(code.words, sizeof code.words);
        assert(fn);
    }
    assert(fn && rs_host_generation() == 2);
    RSFrame frame = {.r = {[RS_BX] = 4, [RS_CX] = 13, [RS_DI] = 5}, .budget = 500};
    fn(&frame);
    assert(frame.r[RS_DI] == 0 && frame.r[RS_AX] == 17 && frame.iterations == 5);
}

// The same FMUL cannot cost six clocks merely because its displacement
// straddles the translator's byte limit. A real truncated fetch continues
// to use the ordinary bus service. Also check a whole final instruction.
static void capped_decode(void)
{
    const uint8_t move[] = {0x8b,0x05,1,0,0,0};
    const uint8_t mul[] = {0xd8,0x0d,2,0,0,0};
    uint8_t code[RS_MAX_BYTES + sizeof mul];
    for (unsigned left = 1; left <= sizeof mul; ++left) {
        unsigned n = 0, offset = RS_MAX_BYTES - left, count = 0;
        while (n + sizeof move <= offset) {
            memcpy(code + n, move, sizeof move);
            n += sizeof move;
            ++count;
        }
        while (n < offset) { code[n++] = 0x40; ++count; } // INC EAX
        assert(count < RS_MAX_OPS);
        memcpy(code + offset, mul, sizeof mul);
        for (unsigned issue = 0; issue < 2; ++issue) {
            RSBlock b = {0};
            rs_decode_profile(&b, code, n + sizeof mul, 3, issue);
            if (left < sizeof mul) {
                assert(b.count == count && b.size == offset);
                rs_decode_profile(&b, code, RS_MAX_BYTES, 3, issue);
                assert(b.count == count + 1 && b.op[count].kind == RS_SERVICE);
                rs_decode_profile(&b, code + n, sizeof mul, 3, issue);
                assert(b.count == 1 && b.size == sizeof mul);
            } else assert(b.count == count + 1 && b.size == RS_MAX_BYTES);
            const RSOp *op = b.op + b.count - 1;
            assert(op->kind == RS_X87 && op->cycles == (issue ? 1 : 6));
        }
    }
}

// Exit reconstruction must match the scalar ALU, including the bit
// position of OF. Cover all byte pairs and the wrap/sign boundaries
// at each wider width, with both possible input carry states.
static void writer_operands(void)
{
    const unsigned kinds[] = {RS_TEST, RS_AND, RS_CMP, RS_SUB, RS_ADD};
    RSFrame s = {0};
    for (unsigned w = 1; w <= 4; w *= 2) {
        unsigned mask = rs_mask(w), sign = rs_sign(w);
        const unsigned edge[] = {0, 1, 15, 16, sign - 1, sign, sign + 1, mask - 1, mask};
        unsigned count = w == 1 ? 256 : sizeof edge / sizeof edge[0];
        for (unsigned j = 0; j < count; ++j) {
            for (unsigned k = 0; k < count; ++k) {
                s.lhs = w == 1 ? j : edge[j];
                s.rhs = w == 1 ? k : edge[k];
                for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; ++i) {
                    RSOp op = {.kind = kinds[i], .width = w};
                    for (unsigned c = 0; c < 2; ++c) {
                        RSFlags expected = {0xd4 | c, sign};
                        RSFlags got = rs_writer_flags(&op, &s, expected);
                        rs_alu(op.kind, w, s.lhs, s.rhs, &expected);
                        assert(got.low == expected.low && got.ov == expected.ov);
                    }
                }
            }
        }
    }
    puts("RS ALU exit flags: all byte operands and wide sign/carry boundaries OK");
}

int main(int argc, char **argv)
{
    writer_operands();
    capped_decode();
    identity();
    collisions();
    unsigned count = 40000;
    bool hv = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--vm")) hv = true;
        else count = (unsigned)strtoul(argv[i], NULL, 10);
    }
    assert(rs_host_can_compile());
    // Only the 32-bit RS-CPU profile changes timing. Check unchanged
    // bus costs and unstretched branches as well as the fallback modes.
    {
        RSBlock b = {0};
        const uint8_t code[] = {0x8b, 0x10, 0xd8, 0x0b, 0x75, 0xfa};
        for (unsigned m = 0; m < 4; ++m) {
            unsigned mode = m == 3 ? 3 : m == 2 ? 3 | RS_386 : m;
            rs_decode_profile(&b, code, sizeof(code), mode, true);
            assert(b.count == 3);
            assert(b.op[0].cycles == (m == 3 ? 1 : 5));
            assert(b.op[1].cycles == (m == 3 ? 1 : 6));
            assert(b.op[2].cycles == (m == 3 ? 1 : 2));
            assert(rs_branch_cost(&b.op[2]) == (m == 3 ? 1 : 7));
        }
        const uint8_t bus[] = {0xf0, 0x01, 0x10, 0xf3, 0xa5};
        rs_decode_profile(&b, bus, sizeof(bus), 3, true);
        assert(b.count && rs_locked(b.op) && b.op[0].cycles == 7);
        rs_decode_profile(&b, bus + 3, 2, 3, true);
        assert(b.count == 1 && b.op[0].kind == RS_STRING && !b.op[0].cycles);
    }
    count_shifts();
    user_segment();
    supervisor_segment();
    {
        // IMUL leaves the incoming ZF alone on the baseline path.
        // An Intel 386 must supply its own ZF or leave the trace.
        static const uint8_t bytes[] = {
            0x31,0xc0, 0x6b,0xc3,1, 0x0f,0x94,0xc2, 0x83,0xef,1, 0x75,0xf3
        };
        RSBlock b = {0};
        RSCode out;
        rs_decode_block(&b, bytes, sizeof(bytes), RS_OP32 | RS_AS32);
        assert(rs_lower(&b, &out) && b.plan.loop);
        rs_decode_block(&b, bytes, sizeof(bytes), RS_OP32 | RS_AS32 | RS_386);
        assert(!rs_lower(&b, &out) || b.plan.count < 3);
        RSChain x = {0};
        x.frame.r[RS_BX] = 106;
        RSEdge edge = {.flags = {RS_ZF, 0}};
        assert(rs_edge_op(&b.op[1], &x, &edge, NULL));
        assert(x.frame.r[RS_AX] == 106 && !(edge.flags.low & RS_ZF));
    }
    delay_loops();
    alu_destinations();
    bios_hooks();
    permissions();
    chain_short();
    chain_branch();
    chain_products();
    region_products();
    user_spans();
    chain_vectors();
    chain_fp_exit();
    region_vectors();
    region_masks();
    flat_call_region();
    control_transfers();
    virtual_dos();
    register_calls();
    memory_stack();
    register_frames();
    far_links();
    interrupt_frames();
    flat_protected();
    local_id();
    flat_hma();
    RSVirtual *vm = hv ? rs_vm_create() : NULL;
    if (hv) {
        assert(rs_vm_attach(vm, true));
        check_rollback(vm);
    }
    RSBlock block;
    RSCode code;
    const uint8_t sample[] = { 0x01,0xd0, 0xd1,0xc0, 0x13,0xf0, 0x49, 0x75,0xf7 };
    for (int m = 0; m < 4; m++) {
        rs_decode_block(&block, sample, sizeof(sample), m);
        assert(rs_lower(&block, &code) && block.plan.loop && block.plan.writer == 4);
        test(&block, &code, vm);
    }
    // A common compiler alignment pattern. No data page is mapped at
    // the encoded operand. The NOP consumes cycles but cannot fault.
    const uint8_t aligned[] = {0x66,0x66,0x66,0x66,0x66,0x2e,
                               0x0f,0x1f,0x84,0x00,0x10,0,0xc0,0xfe,
                               0x01,0xd8,0x49,0x75,0xed};
    rs_decode_block(&block, aligned, sizeof(aligned), 3);
    assert(rs_lower(&block, &code) && block.plan.loop && block.plan.count == 4 && !block.plan.nmem);
    for (int i = 0; i < 128; ++i) test(&block, &code, vm);
    // Every exit must reconstruct the flags of CMP (not the final
    // DEC), preserve completed writes and skip the rest of this lap.
    for (unsigned cc = 0; cc < 16; ++cc)
    for (unsigned m = 0; m < 4; ++m)
    for (unsigned kind = 0; kind < 3; ++kind) {
        uint8_t mem = m & RS_AS32 ? 7 : 5;
        const uint8_t early[] = {
            kind == 1 ? 0x85 : 0x39, kind == 2 ? (0x18 | mem) : 0xd8,
            (uint8_t)(0x70+cc), 0x40, 0x40, 0x89,mem, 0x47,0x49, 0x75,0xf5
        };
        rs_decode_block(&block, early, sizeof(early), m);
        assert(rs_lower(&block, &code) && block.plan.loop && block.plan.escape);
        for (int j = 0; j < 16; ++j) test(&block, &code, vm);
    }
    for (unsigned cc = 0; cc < 16; ++cc)
    for (unsigned m = 0; m < 4; ++m)
    for (unsigned sign = 0; sign < 2; ++sign) {
        const uint8_t find[] = {
            0x0f, sign ? 0xbe : 0xb6, 0x37, 0x39,0xf0, (uint8_t)(0x70+cc),0x24,
            m & RS_AS32 ? 0x47 : 0x43, 0x4a, 0x75,0xf5
        };
        rs_decode_block(&block, find, sizeof(find), m);
        assert(rs_lower(&block, &code) && block.plan.loop && block.plan.escape == 2);
        assert(block.plan.escape_pc == 5 && block.plan.writer == 5 && !block.plan.promoted);
        for (int j = 0; j < 32; ++j) test(&block, &code, vm);
    }
    // RMWs are never eligible for private host or hypervisor copies.
    // Exercise every direct one-byte family and all three operand sizes.
    for (unsigned m = 0; m < 4; ++m)
    for (unsigned size = 0; size < 2; ++size)
    for (unsigned k = 0; k < 12; ++k) {
        uint8_t mem = m & RS_AS32 ? 7 : 5;
        uint8_t op = k < 7 ? k * 8 : k == 7 ? 0x86 : k < 10 ? 0xfe : 0xf6;
        uint8_t reg = k < 8 ? 5 : k - 8;
        const uint8_t rmw[] = {0xf0,op | size,mem | reg << 3,0xe2,0xfb};
        rs_decode_block(&block, rmw, sizeof(rmw), m);
        assert(rs_lower(&block, &code) && block.plan.locked && block.plan.loop);
        assert(!block.plan.promoted && !block.plan.video && !block.plan.path);
        assert(!rs_lower_chain(&block, &code, RS_FLAT));
        assert(rs_lower(&block, &code));
        for (int j = 0; j < 16; ++j) test(&block, &code, NULL);
    }
    // Store and reload through ES, including aliased planes. Compare
    // the early exit, dirty map, wait clocks and the first failed guard.
    for (unsigned cc = 0; cc < 16; ++cc)
    for (unsigned m = 0; m < 4; ++m) {
        uint8_t mem = m & RS_AS32 ? 7 : 5;
        const uint8_t readback[] = {
            0x26,0x89,mem, 0x26,0x8b,0x18|mem, 0x39,0xc3, (uint8_t)(0x70+cc),0x24,
            0x40,0x47, 0xe2,0xf2
        };
        rs_decode_block(&block, readback, sizeof(readback), m);
        assert(rs_lower_mode(&block, &code, true) && block.plan.video && block.plan.loop);
        assert(block.plan.escape == 3 && block.plan.nmem == 2 && !block.plan.promoted);
        for (int j = 0; j < 16; ++j) test(&block, &code, vm);
        const uint8_t skipped[] = {
            0x26,0x89,mem, 0x39,0xc3, (uint8_t)(0x70+cc),0x24,
            0x26,0x8b,0x18|mem, 0x40,0x47, 0xe2,0xf2
        };
        rs_decode_block(&block, skipped, sizeof(skipped), m);
        assert(rs_lower_mode(&block, &code, true) && block.plan.loop && !block.plan.video);
        assert(block.plan.escape == 2 && !rs_fixed_accesses(&block.plan));
    }
    // Conditional pairs have a real data dependency and must charge
    // the skipped cycles exactly once, including when both writes alias.
    for (unsigned cc = 0; cc < 16; ++cc) {
        for (unsigned alias = 0; alias < 2; ++alias) {
            const uint8_t pair[] = {
                0x39,0xd8, (uint8_t)(0x70+cc),0x04, 0x31,0xc2, 0x01,alias ? 0xc2 : 0xd7,
                0x39,0xc3, 0x0f,(uint8_t)(0x40+cc),0xd8, 0x49, 0x75,0xf0
            };
            rs_decode_block(&block, pair, sizeof(pair), RS_OP32|RS_AS32);
            assert(rs_lower(&block, &code) && block.plan.loop && block.plan.count == 8);
            test(&block, &code, vm);
        }
    }
    const uint8_t needs_product_carry[] = {0x6b,0xc0,0x7f, 0x11,0xc2, 0x49, 0x75,0xf8};
    rs_decode_block(&block, needs_product_carry, sizeof(needs_product_carry), RS_OP32|RS_AS32);
    assert(!rs_lower(&block, &code));
    // Both address sizes, all widths, DF in both directions. These
    // include a zero-sized guard and register wrap on the second lap.
    for (unsigned m = 0; m < 4; ++m)
    for (unsigned op = 0xaa; op <= 0xad; ++op)
    for (unsigned v = 0; v < 2; ++v) {
        const uint8_t cursor[] = {op, 0x01,0xd0, 0x49, 0x75,0xfa};
        rs_decode_block(&block, cursor, sizeof(cursor), m);
        assert(rs_lower_mode(&block, &code, v) && block.plan.loop && block.plan.cursor &&
               block.plan.nmem == 1 && !block.plan.promoted);
        test(&block, &code, vm);
    }
    // LOOP updates ECX implicitly. The first guard can be hoisted,
    // but [ecx] must be checked before every store, including wrapping.
    const uint8_t dynamic[] = {0x8b,0x07, 0x89,0x01, 0xe2,0xfa};
    rs_decode_block(&block, dynamic, sizeof(dynamic), RS_OP32|RS_AS32);
    assert(rs_lower(&block, &code) && block.plan.nmem == 2 && block.plan.loop);
    test(&block, &code, vm);
    const uint8_t cached[] = {
        0x01,0x07, 0x8b,0x5f,0x04, 0x33,0x17, 0x89,0x57,0x04, 0x49, 0x75,0xf3
    };
    rs_decode_block(&block, cached, sizeof(cached), RS_OP32|RS_AS32);
    assert(rs_lower(&block, &code) && block.plan.promoted);
    test(&block, &code, vm);
    block.op[1].disp = 2; // partial overlap, retain ordered loads and stores
    assert(rs_lower(&block, &code) && !block.plan.promoted);
    test(&block, &code, vm);
    const uint8_t crossing[] = {0x89,0xc7, 0x89,0x15, 0x49, 0x75,0xf9};
    rs_decode_block(&block, crossing, sizeof(crossing), 0);
    assert(!rs_lower(&block, &code)); // address depends on a prior write
    for (unsigned i = 0; i < count; i++) {
        generate(&block);
        if (block.mode == (RS_OP32 | RS_AS32) && (i & 8))
            for (unsigned j = 0; j < block.count; ++j)
                block.op[j].cycles = rs_issue_cost(&block.op[j]);
        if (rs_lower_mode(&block, &code, next() & 1)) test(&block, &code, vm);
    }
    cached_words(vm, count / 32);
    strides(vm);
    if (count >= 40000) exercise_rollover();
    printf("Conditional splits=%u memory=%u last-branch=%u\n", repaired, repaired_memory, repaired_branch);
    assert(repaired && repaired_memory);
    printf("%u blocks (%u instructions), %u frames, %u loops, %u memory, %u video, "
           "%u rejected entries, HVF %u + %u RAM TSO %u, arena generation %u\n",
           lowered,instructions,lowered*5,loops,ram,video,guards,vm_runs,vm_memory,
           rs_vm_has_tso(vm),rs_host_generation());
    printf("RAM promotion %u, strided %u, IMUL %u, overflow %u, sign %u, parity %u, signed compare %u\n",
           promoted,strided,imul,overflow,sign,parity,signed_compare);
    if (count >= 10000) {
        assert(imul > count / 50 && signed_compare > count / 100);
        assert(overflow > count / 200 && sign > count / 200 && parity > count / 200);
    }
    assert(!hv || count < 10000 || vm_memory > count / 100);
    assert(lowered > count / 3);
    assert(count < 10000 || video > count / 100);
    if (count >= 40000) assert(loops && guards && ram && rs_host_generation() > 1);
    if (vm) { assert(vm_runs); rs_vm_destroy(vm); }
    return 0;
}
