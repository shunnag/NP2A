// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "idle.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint8_t code[1024], data[1024];
    unsigned miss, reads;
    bool readonly;
} Image;

static const uint8_t *borrow(const void *context, unsigned seg, uint32_t at, unsigned n, bool store)
{
    Image *m = (Image *)context;
    if (seg == RS_FS) at += 128;
    if (++m->reads == m->miss || at > 1024 - n || (store && m->readonly)) return NULL;
    return (seg == RS_CS ? m->code : m->data) + at;
}

static void word(Image *m, uint32_t at, uint32_t value)
{
    memcpy(m->data + at, &value, 4);
}

static void intervals(void)
{
    RSIdleRead r[] = {
        {0x1000, 0, 4, 1}, {0xff8, 0, 8, 1}, {0xfff, 0, 1, 1},
        {0x1004, 0, 4, 2}, {0x1001, 0, 7, 1}, {0x1009, 0, 4, 1},
        {UINT32_MAX - 3, 0, 4, 1}, {0, 0, 4, 1}, {0x1007, 0, 1, 1}
    };
    assert(!rs_idle_compact(r, 0, 4096));
    assert(rs_idle_compact(r, sizeof(r) / sizeof(r[0]), 4096) == 6);
    assert(!r[0].linear && r[0].size == 4);
    assert(r[1].linear == 0xff8 && r[1].size == 8);
    assert(r[2].linear == 0x1000 && r[2].size == 8 && r[2].access == 1);
    assert(r[3].linear == 0x1009 && r[3].size == 4);
    assert(r[4].linear == UINT32_MAX - 3 && r[4].size == 4);
    assert(r[5].linear == 0x1004 && r[5].size == 4 && r[5].access == 2);

    // Compare exact byte coverage with a bitmap, including interleaved
    // code, data and stack accesses and the maximum number of reads.
    uint32_t seed = 1;
    for (unsigned trial = 0; trial < 1024; ++trial) {
        RSIdleRead spans[3 * RS_IDLE_LIMIT];
        uint8_t map[3][256] = {{0}};
        unsigned n = 1 + trial % (3 * RS_IDLE_LIMIT);
        for (unsigned j = 0; j < n; ++j) {
            seed = 1664525 * seed + 1013904223;
            unsigned a = seed >> 24, access = seed % 3;
            unsigned size = access ? 4 : 15;
            if ((a & 63) + size > 64) size = 64 - (a & 63);
            memset(map[access] + a, 1, size);
            spans[j] = (RSIdleRead){a, 0, (uint16_t)size, (int)access};
        }
        unsigned m = rs_idle_compact(spans, n, 64);
        for (unsigned j = 0; j < m; ++j) {
            const RSIdleRead *s = spans + j;
            assert((s->linear & 63) + s->size <= 64);
            for (unsigned k = 0; k < s->size; ++k) {
                uint8_t *p = &map[s->access][s->linear + k];
                assert(*p == 1);
                *p = 0;
            }
        }
        assert(!memcmp(map, (uint8_t[3][256]){{0}}, sizeof(map)));
    }
}

static void spans(void)
{
    // Independent oracle: retire the body and taken branch separately,
    // adding a new idle period only after the previous budget is spent.
    for (unsigned cost = 2; cost < 80; cost += 3) {
        for (unsigned branch = 1; branch < cost; branch += 3) {
            // Long SIMD bodies may cross several idle periods. Only
            // the branch is indivisible in this one-clock body model.
            for (unsigned ticks = branch; ticks < cost + 55; ticks += 5) {
                for (unsigned budget = 1; budget <= 128; budget += 5) {
                    const unsigned last = 57;
                    unsigned room = 19 * ticks + 1, runs = 0;
                    RSIdleSpan expected = {0, 0};
                    unsigned body = cost - branch;
                    int left = (int)budget;
                    for (unsigned k = 0; k <= room / ticks; ++k) {
                        while (left > 0 && runs < last) {
                            if (body) {
                                unsigned step = body < (unsigned)left ? body : (unsigned)left;
                                body -= step;
                                left -= (int)step;
                                continue;
                            }
                            left -= (int)branch;
                            ++runs;
                            body = cost - branch;
                            if (k && left <= 0) expected = (RSIdleSpan){k, runs};
                        }
                        left += (int)ticks;
                    }
                    RSIdleSpan span = rs_idle_span(budget, ticks, room, cost, branch, last);
                    assert(span.runs == expected.runs && span.periods == expected.periods);
                }
            }
        }
    }
    assert(!rs_idle_span(12, 48, 47, 15, 7, 20).runs);
    assert(!rs_idle_span(12, 48, 48, 15, 7, 3).runs);
    assert(rs_idle_span(12, 48, 48, 15, 7, 4).runs == 4);
    assert(!rs_idle_span(1, 16, UINT32_MAX, 16, 7, UINT32_MAX).runs);
    assert(rs_idle_span(16, 16, 1 << 20, 16, 7, UINT32_MAX).periods == 65536);
}

int main(void)
{
    for (unsigned ticks = 0; ticks < 80; ++ticks)
        for (unsigned ahead = 0; ahead < 1026; ahead += 7)
            for (unsigned limit = 0; limit <= 1024; ++limit) {
                unsigned n = rs_idle_group(ticks, ahead, limit);
                if (!ticks || ahead >= limit) assert(!n);
                else assert(ahead + n*ticks <= limit && ahead + (n+1)*ticks > limit);
            }
    assert(rs_idle_group(1, 0, UINT32_MAX) == UINT32_MAX);
    intervals();
    spans();
    Image m = {0};
    RSIdleView v = {.pc = 256, .flags = {RS_PF | RS_ZF, 0}, .context = &m, .borrow = borrow};
    v.reg[RS_SP] = 512;
    v.reg[RS_BX] = 24;
    v.reg[RS_CX] = 32;
    v.reg[RS_DX] = 71;
    v.reg[RS_DI] = 20;
    const uint8_t loop[] = {
        0x8d,0x4b,8, 0xff,0x11, 0xf3,0x90,                 // lea ecx,[ebx+8], call [ecx], pause
        0x90,0x90,0x90,0x90,0x90,0x90,0x90, 0xfb,0x90,  // sti + shadow
        0x90,0xfa, 0x83,0x3f,0, 0x74,0xe9, 0xf4          // cli, cmp [edi],0, je back
    };
    const uint8_t poll[] = {
        0x64,0x8b,0x15,4,0,0,0, 0x3b,0x51,4, 0x76,1, 0xf4,0xc3
    };
    memcpy(m.code + 240, loop, sizeof(loop));
    memcpy(m.code + 640, poll, sizeof(poll));
    word(&m, 32, 640);
    word(&m, 508, 245);
    word(&m, 132, 71);
    word(&m, 36, 71);
    assert(rs_idle_period(&v) == 59);
    // CLI + STI, indirect CALL, RET, two taken branches, LEA, MOV
    // and both CMPs must charge the same clocks as a real idle slice.
    v.issue = true;
    m.reads = 0;
    assert(rs_idle_period(&v) == 2 + 2 + 11 + 2 + 6);
    v.issue = false;
    // Miss any code page, input, saved return address or stack permission.
    unsigned reads = m.reads;
    for (m.miss = 1; m.miss <= reads; m.miss++) {
        m.reads = 0;
        assert(!rs_idle_period(&v));
    }
    m.miss = 0;
    m.readonly = true;
    assert(!rs_idle_period(&v));
    m.readonly = false;
    for (unsigned i = 0; i < 5; i++) {
        unsigned at = (unsigned[]){132, 20, 32, 36, 508}[i];
        m.data[at] ^= 1;
        assert(!rs_idle_period(&v));
        m.data[at] ^= 1;
    }
    v.flags.ov = 1;
    assert(!rs_idle_period(&v));
    v.flags.ov = 0;
    v.pci_entry = 256;
    assert(!rs_idle_period(&v));
    v.pci_entry = 0;
    // A BIOS entry, any effectful instruction, endless branch, second
    // shadow, unbalanced stack or changed load destination must decline.
    for (unsigned i = 0; i < 8; ++i) {
        m.code[255] = (uint8_t[]){0xfa,0xfb,0x9d,0xee,0xf4,0xcc,0x40,0xf3}[i];
        assert(!rs_idle_period(&v));
    }
    m.code[255] = 0x90;
    m.code[262] = 0xfe;
    assert(!rs_idle_period(&v));
    m.code[262] = 0xe9;
    assert(rs_idle_period(&v) == 59);
    for (unsigned i = 0; i < 256; ++i) {
        // Run mutations under ASan and UBSan, including alternative
        // instruction lengths, branches, SIB addressing and prefixes.
        for (unsigned j = 0; j < sizeof(loop) + sizeof(poll); j++) {
            unsigned pos = j < sizeof(loop) ? 240 + j : 640 + j - sizeof(loop);
            uint8_t old = m.code[pos];
            m.code[pos] = (uint8_t)i;
            (void)rs_idle_period(&v);
            m.code[pos] = old;
        }
    }
    puts("RS idle: fixed point, access misses, non-idempotent exits and code mutations OK");
}
