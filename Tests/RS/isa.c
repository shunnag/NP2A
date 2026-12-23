// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "integer.h"
#include "bits.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t seed = 0x9821;
static uint32_t next(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}

static void arithmetic(unsigned k, unsigned w, uint32_t a, uint32_t b, unsigned carry)
{
    int64_t m = INT64_C(1) << (8 * w), sign = m / 2;
    int64_t lhs = a >= sign ? a - m : a;
    int64_t rhs = b >= sign ? b - m : b;
    int64_t c = (k == RS_ADC || k == RS_SBB) ? carry : 0;
    bool sub = k == RS_SBB || k == RS_SUB;
    int64_t math = sub ? (lhs - rhs - c) : (lhs + rhs + c);
    uint32_t value = (uint32_t)((math + 2*m) % m);
    unsigned ones = 0;
    for (unsigned bit = 0; bit < 8; bit++) ones += (value >> bit) & 1;
    unsigned flags = (ones % 2 == 0 ? RS_PF : 0) | (value >= sign ? RS_SF : 0) |
                     (value == 0 ? RS_ZF : 0);
    if (sub ? a < b + c : (int64_t)a + b + c >= m) flags |= RS_CF;
    if (sub ? a % 16 < b % 16 + c : a % 16 + b % 16 + c >= 16) flags |= RS_AF;
    RSFlags f = {carry | 0xd6, 1};
    assert(rs_alu(k, w, a, b, &f) == value);
    assert(f.low == flags);
    assert(!!f.ov == (math < -sign || math >= sign));
    if (k == RS_SUB) {
        assert(rs_condition(2, f) == (a < b));
        assert(rs_condition(4, f) == (a == b));
        assert(rs_condition(6, f) == (a <= b));
        assert(rs_condition(12, f) == (lhs < rhs));
        assert(rs_condition(14, f) == (lhs <= rhs));
    }
}

// Independent bit-at-a-time oracle. Include non-zero multiples of the
// carry-ring length, where only the machine's choice of OF can change.
static void rotates(void)
{
    for (unsigned w = 1; w <= 4; w *= 2) {
        for (unsigned k = RS_ROL; k <= RS_RCR; k++) {
            bool left = k == RS_ROL || k == RS_RCL;
            bool carry = k == RS_RCL || k == RS_RCR;
            for (unsigned i = 0; i < 256; ++i) {
                unsigned a = w == 1 ? i : next() & rs_mask(w);
                for (unsigned initial = 0; initial <= 1; ++initial) {
                    unsigned r = a, cf = initial;
                    for (unsigned n = 1; n <= 31; ++n) {
                        unsigned out = left ? !!(r & rs_sign(w)) : r & 1;
                        unsigned in = carry ? cf : out;
                        unsigned prev = r;
                        r = left ? ((r << 1) | in) & rs_mask(w) :
                                   (r >> 1) | (in * rs_sign(w));
                        cf = out;
                        RSOp op = { .kind = k, .width = w, .opcode = 0xc0 };
                        RSFlags f = { 0xd6 | initial, 1 };
                        assert(rs_shift(&op, a, n, &f) == r);
                        assert(f.low == (0xd6 | cf));
                        if (n == 1 || w == 1) assert(!!f.ov == !!((r ^ prev) & rs_sign(w)));
                        else assert(f.ov == 0);
                        op.mode = RS_386;
                        f = (RSFlags){0xd6 | initial, 1};
                        assert(rs_shift(&op, a, n, &f) == r);
                        assert(f.low == (0xd6 | cf));
                        assert(!!f.ov == !!((r ^ prev) & rs_sign(w)));
                    }
                }
            }
        }
    }
}

static void shifts_386(void)
{
    for (unsigned w = 1; w <= 4; w *= 2)
    for (unsigned k = RS_SHL; k <= RS_SAR; ++k)
    for (unsigned i = 0; i < 256; ++i) {
        unsigned a = w == 1 ? i : next() & rs_mask(w), r = a, carry8 = 0;
        bool left = k == RS_SHL || k == RS_SAL;
        RSOp op = {.kind = k, .width = w, .mode = RS_386};
        for (unsigned count = 1; count <= 32; ++count) {
            RSFlags f = {RS_CF, 1};
            if (count == 32) {
                assert(rs_shift(&op, a, count, &f) == a && f.low == RS_CF && f.ov == 1);
                continue;
            }
            unsigned old = r;
            unsigned cf = left ? !!(old & rs_sign(w)) : old & 1;
            if (left) r = (r * 2) & rs_mask(w);
            else r = old / 2 + (k == RS_SAR ? old & rs_sign(w) : 0);
            if (count == 8) carry8 = cf;
            unsigned ov = !!((old ^ r) & rs_sign(w));
            if (w == 1 && k != RS_SAR && (count == 16 || count == 24)) {
                cf = carry8;
                ov = left && carry8;
            }
            assert(rs_shift(&op, a, count, &f) == r);
            assert(f.low == (rs_szp(r, w) | cf | RS_AF));
            assert(!!f.ov == ov);
        }
    }
}

static void extended(void)
{
    for (unsigned i = 0; i < 100000; i++) {
        uint32_t x = next(), y = next();
        uint32_t out = 0, in = 0;
        unsigned n = 0;
        for (unsigned j = 0; j < 32; j++) {
            if ((y >> j) & 1) {
                if ((x >> n) & 1) out |= 1u << j;
                if ((x >> j) & 1) in |= 1u << n;
                n++;
            }
        }
        assert(rs_permute(x, y, true) == out);
        assert(rs_permute(x, y, false) == in);
        uint64_t drop = (uint64_t)x >> (y % 64);
        unsigned keep = (y >> 8) % 64;
        uint32_t mask = (uint32_t)((UINT64_C(1) << keep) - 1);
        assert(rs_bextr(x, (y % 64) | (keep << 8)) == (drop & mask));
        assert(rs_bzhi(x, keep) == (x & mask));
        RSFlags f = { next() & 255, next() & 0x80 }, orig = f;
        bool of = i & 1;
        uint64_t sum = (uint64_t)x + y + (of ? !!f.ov : f.low & 1);
        assert(rs_adx(x, y, of, &f) == (uint32_t)sum);
        if (of) assert(f.low == orig.low && f.ov == sum >> 32);
        else assert(f.ov == orig.ov && f.low == ((orig.low & ~1u) | (sum >> 32)));
        unsigned w = 1u << (i % 3);
        unsigned crc = x;
        for (unsigned j = 0; j < w; j++) {
            crc ^= (y >> (j * 8)) & 255;
            for (unsigned bit = 0; bit < 8; bit++)
                crc = (crc & 1) ? (crc >> 1) ^ 0x82f63b78u : crc >> 1;
        }
        assert(crc == rs_crc32c(x, y, w));
    }
}

static void decoder(void)
{
    RSOp x;
    const uint8_t code[] = {0x66,0x66,0x67,0x01,0x44,0x8d,0x80};
    for (unsigned i = 0; i < 4; ++i) assert(!rs_decode(&x, code, i, 0));
    for (unsigned i = 4; i < sizeof(code); ++i) {
        assert(rs_decode(&x, code, i, 0) == 4 && x.kind == RS_SERVICE);
    }
    assert(rs_decode(&x, code, sizeof(code), 0) == sizeof(code));
    assert(x.kind == RS_ADD && x.dst == RS_MEM && x.src == RS_AX && x.width == 4);
    assert(x.seg == RS_SS && x.base == RS_BP && x.index == RS_CX && x.scale == 2);
    assert(x.disp == 0xffffff80u);
    const uint8_t a[] = {0x64,0x8b,0x02};
    assert(rs_decode(&x, a, sizeof(a), 0) == 3 && x.kind == RS_MOV);
    assert(x.base == RS_BP && x.index == RS_SI && x.seg == RS_FS && x.width == 2);
    const uint8_t b[] = {0x8b,0x04,0x2d,1,0,0,0};
    assert(rs_decode(&x, b, sizeof(b), 3) == 7 && x.kind == RS_MOV);
    assert(x.seg == RS_DS && x.base == RS_NONE && x.index == RS_BP && x.disp == 1);
    // Test every SIB encoding for both profiles and all three
    // displacement forms. A scaled ESP still selects the stack.
    for (unsigned i = 0; i < 2; ++i)
        for (unsigned mod = 0; mod < 3; ++mod)
            for (unsigned sib = 0; sib < 256; ++sib) {
                uint8_t move[] = {0x8b, (uint8_t)(4 | (mod << 6)), (uint8_t)sib, 1,0,0,0};
                unsigned mode = 3 | (i ? RS_386 : 0);
                unsigned base = sib & 7, index = (sib >> 3) & 7, scale = sib >> 6;
                bool absolute = !mod && base == RS_BP;
                unsigned bytes = absolute || mod == 2 ? 7 : mod == 1 ? 4 : 3;
                assert(rs_decode(&x, move, sizeof(move), mode) == bytes);
                assert(x.kind == RS_MOV && x.disp == (bytes == 3 ? 0 : 1));
                if (absolute) base = RS_NONE;
                assert(x.seg == (base == RS_BP || base == RS_SP ? RS_SS : RS_DS));
                if (index == RS_SP) {
                    index = i && scale ? base : RS_NONE;
                    if (index != RS_NONE) base = RS_NONE;
                }
                assert(x.base == base && x.index == index);
                if (index != RS_NONE) assert(x.scale == scale);
            }
    const uint8_t c[] = {0x66,0x0f,0x8d,0xfe,0xff};
    assert(rs_decode(&x, c, sizeof(c), 3) == 5 && x.kind == RS_JCC);
    assert(x.cc == 13 && x.imm == 0xfffffffe && x.mode == RS_AS32);
    const uint8_t nop[] = {0x66,0x66,0x66,0x66,0x66,0x66,0x2e,
                            0x0f,0x1f,0x84,0x00,0x10,0,0xc0,0xfe};
    for (unsigned n = 0; n < sizeof(nop); ++n) {
        unsigned len = rs_decode(&x, nop, n, 3);
        assert(!len || (x.kind == RS_SERVICE && len == 8));
    }
    assert(rs_decode(&x, nop, sizeof(nop), 3) == 15 && x.kind == RS_NOP);
    assert(!rs_memory(&x) && x.cycles == 2 && x.seg == RS_CS);
    for (unsigned n = 0; n < 8; ++n) {
        uint8_t pf[] = {0x0f,0x18,0x84 | (n << 3),0x31,0x23,0x01,0,0};
        assert(rs_decode(&x, pf, sizeof pf, 3));
        if (n < 4) {
            assert(x.len == sizeof pf && x.kind == RS_NOP && x.cycles == 2 && !rs_memory(&x));
            for (unsigned i = 1; i < sizeof pf; ++i) {
                unsigned len = rs_decode(&x, pf, i, 3);
                assert(!len || (len == 1 && x.kind == RS_SERVICE));
            }
            assert(rs_decode(&x, pf, sizeof pf, 3 | RS_386) == 1 && x.kind == RS_SERVICE);
        } else assert(x.kind == RS_SERVICE);
        pf[2] |= 0xc0;
        assert(rs_decode(&x, pf, sizeof pf, 3) == 1 && x.kind == RS_SERVICE);
    }
    for (unsigned pref = 0; pref < 4; ++pref) {
        uint8_t op[] = {pref == 1 ? 0x66 : pref == 2 ? 0xf3 : 0xf2,0x0f,0x6e,0x53,0x04};
        unsigned skip = !pref, len = sizeof op - skip;
        for (unsigned store = 0; store < 2; ++store) {
            op[2] = store ? 0x7e : 0x6e;
            assert(rs_decode(&x, op + skip, len, 3));
            if (pref < 2) {
                assert(x.kind == RS_XMM_DIRECT && x.width == 4 && x.extra == pref);
                assert(x.len == len && rs_memory(&x) && rs_stores(&x) == store);
                assert((store ? x.src : x.dst) == 2 && x.base == 3 && x.disp == 4);
            } else assert(x.kind == RS_SERVICE);
        }
        op[2] = 0x5b;
        assert(rs_decode(&x, op + skip, len, 3));
        if (pref != 3)
            assert(x.len == len && x.kind == RS_XMM_DIRECT && x.width == 16 && x.dst == 2 && rs_memory(&x));
        else assert(x.kind == RS_SERVICE);
        op[2] = 0x2b;
        assert(rs_decode(&x, op + skip, len, 3));
        if (pref < 2)
            assert(x.kind == RS_PACK && x.width == 16 && x.len == len && rs_stores(&x));
        else assert(x.kind == RS_SERVICE);
        op[3] = 0xd3;
        assert(rs_decode(&x, op + skip, len, 3) && x.kind == RS_SERVICE);
    }
    const uint8_t locked[] = {0xf0,0x0f,0x1f,0x00};
    assert(rs_decode(&x, locked, sizeof(locked), 3) == 2 && x.kind == RS_SERVICE);
    const uint8_t rmw[] = {0xf0,0x83,0x40,0xf9,0xff};
    assert(rs_decode(&x, rmw, sizeof(rmw), 3) == 5 && rs_locked(&x) && x.kind == RS_ADD);
    assert(x.imm == UINT32_MAX && x.disp == (uint32_t)-7 && x.cycles == 7);
    const uint8_t implicit[] = {0x87,0x1f};
    assert(rs_decode(&x, implicit, sizeof(implicit), 3) == 2 && rs_locked(&x));
    for (unsigned b = 0; b < 256; ++b) {
        const uint8_t reg[] = {0xf0,b,0xc0,0,0,0};
        if (rs_decode(&x, reg, sizeof(reg), 3)) assert(!rs_locked(&x));
    }
    const uint8_t cmp[] = {0xf0,0x83,0x38,0x01};
    assert(rs_decode(&x, cmp, sizeof(cmp), 3) == 2 && x.kind == RS_SERVICE);
    for (unsigned d = 0; d < 2; ++d) {
        for (unsigned i = 0; i < 3; ++i) {
            uint8_t v[] = {d ? 0xf2 : 0xf3, 0x0f, i == 2 ? 0x59 : 0x10 + i, 0x53, 0xf8};
            assert(rs_decode(&x, v, sizeof(v), 3) == 5);
            assert(x.kind == RS_PACK && x.width == (d ? 8 : 4) && x.cycles == 2);
            assert(rs_memory(&x) && rs_stores(&x) == (i == 1) && x.base == RS_BX);
            assert(x.disp == (uint32_t)-8 && x.seg == RS_DS);
            v[3] = 0xd3;
            assert(rs_decode(&x, v, sizeof(v), 3) == 4);
            assert(!rs_memory(&x) && x.kind == RS_PACK && x.width == 16);
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned sub = 0x12; sub <= 0x17; ++sub) {
            uint8_t code[] = {0x66,0x0f,sub,0x53,0xf8};
            unsigned off = !p;
            unsigned len = sizeof(code) - off;
            assert(rs_decode(&x, code+off, len-1, 3) && x.kind == RS_SERVICE);
            assert(rs_decode(&x, code+off, len, 3) == len && x.cycles == 2);
            bool zip = sub == 0x14 || sub == 0x15;
            assert(x.kind == RS_PACK);
            assert(x.width == (zip ? 16 : 8) && x.extra == (zip ? 2+p : p));
            assert(rs_memory(&x) && rs_stores(&x) == (!zip && (sub & 1)));
            if (zip) {
                // Match the integer interleave covered by the Arm/x86 vector tests.
                const uint8_t equivalent[] = {0x66,0x0f,(p ? 0x6c : 0x62) +
                                               (sub & 1) * (p ? 1 : 8),0x53,0xf8};
                RSOp integer;
                assert(rs_decode(&integer, equivalent, sizeof(equivalent), 3) == sizeof(equivalent));
                assert(x.cc == integer.cc && x.extra == integer.extra && x.width == integer.width);
            }
            code[3] = 0xd3;
            assert(rs_decode(&x, code+off, len, 3));
            if (!zip && ((sub & 1) || p)) assert(x.kind == RS_SERVICE);
            else assert(!rs_memory(&x) && x.dst == 2 && x.src == 3 && x.len == len-1 &&
                        x.kind == RS_PACK && x.width == 16);
        }
        uint8_t mask[] = {0x66,0x0f,0x50,0xd3};
        assert(rs_decode(&x, mask+!p, 3+p, 3) == 3+p && x.kind == RS_XMM_DIRECT);
        assert(x.extra == p && x.width == 4 && x.dst == 2 && x.src == 3);
        mask[3] = 0x13;
        assert(rs_decode(&x, mask+!p, 3+p, 3) && x.kind == RS_SERVICE);
    }
    for (unsigned p = 0; p < 4; ++p) {
        uint8_t code[] = {p == 1 ? 0x66 : p == 2 ? 0xf3 : 0xf2,0x0f,0xc2,0x13,0xf9};
        assert(rs_decode(&x, code+!p, 4-!p, 3) && x.kind == RS_SERVICE);
        assert(rs_decode(&x, code+!p, 5-!p, 3) == 5-!p && x.kind == RS_XMM_DIRECT);
        assert(x.imm == 0xf9 && x.width == (p < 2 ? 16 : p == 2 ? 4 : 8));
        assert(rs_memory(&x) && !rs_stores(&x) && x.extra == (p & 1));
    }
    // F2/F3 can mean MOVDDUP, MOVSLDUP or MOVSHDUP, never a half transfer.
    for (unsigned rep = 0xf2; rep <= 0xf3; ++rep) {
        uint8_t code[] = {rep,0x0f,0x12,0x13};
        assert(rs_decode(&x, code, sizeof(code), 3) && x.kind == RS_SERVICE);
        code[2] = 0x16;
        assert(rs_decode(&x, code, sizeof(code), 3) && x.kind == RS_SERVICE);
    }
    const uint8_t hook[] = {0x90};
    assert(rs_decode(&x, hook, sizeof(hook), 3) == 1 && x.kind == RS_SERVICE);
    uint8_t stream[16];
    memset(stream, 0x66, 15);
    stream[15] = 0x40;
    assert(!rs_decode(&x, stream, 16, 0));
    // Vary every primary byte, mode and ModR/M. Place the span at the
    // allocation's end so ASan catches even a one-byte read beyond it.
    for (unsigned mode = 0; mode <= 3; mode++) {
        for (unsigned op = 0; op < 256; op++) {
            for (unsigned m = 0; m < 256; m++) {
                for (int i = 0; i < 16; i++) stream[i] = (uint8_t)next();
                for (unsigned n = 2; n <= 15; n++) {
                    stream[16-n] = op;
                    stream[17-n] = m;
                    unsigned len = rs_decode(&x, stream + 16-n, n, mode);
                    if (!len) continue;
                    assert(len == x.len && len <= n && x.head && x.head <= len);
                    assert(x.kind <= RS_SERVICE && x.dst <= RS_NONE && x.src <= RS_NONE);
                    assert(x.base <= RS_NONE && x.index <= RS_NONE && x.seg <= RS_NO_SEG);
                    if (rs_memory(&x)) assert(x.seg < RS_NO_SEG);
                }
            }
        }
    }
}

int main(void)
{
    decoder();
    rotates();
    shifts_386();
    extended();
    const unsigned ops[] = {RS_ADD,RS_ADC,RS_SUB,RS_SBB};
    for (unsigned i = 0; i < 4; i++) {
        for (unsigned a = 0; a < 256; a++)
            for (unsigned b = 0; b < 256; b++)
                for (unsigned carry = 0; carry < 2; carry++)
                    arithmetic(ops[i], 1, a, b, carry);
        for (unsigned n = 0; n < 200000; n++) {
            unsigned w = (n & 1) ? 2 : 4;
            uint32_t a = next() & rs_mask(w);
            uint32_t b = next() & rs_mask(w);
            arithmetic(ops[i], w, a, b, next() & 1);
        }
    }
    for (unsigned w = 1; w <= 4; w *= 2) {
        for (unsigned k = RS_ROL; k <= RS_SAR; k++) {
            for (unsigned n = 0; n < 128; n++) {
                RSOp op = { .kind = k, .width = w };
                RSFlags f = { 0x55, 1 };
                uint32_t a = next() & rs_mask(w);
                uint32_t r = rs_shift(&op, a, n, &f);
                if (!(n & 31)) assert(a == r && f.low == 0x55 && f.ov == 1);
                assert((r & rs_mask(w)) == r);
                if ((n & 31) && (k == RS_SHR || k == RS_SAR))
                    assert(!!(f.low & RS_AF) == (w == 1));
            }
        }
    }
    puts("RS decoder (3,670,016 spans), integer flags (1,324,288), rotations and extensions (100,000) OK");
}
