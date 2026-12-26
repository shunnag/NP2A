// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Test shifts without calling the emulator's instruction handlers.
#if defined(__x86_64__)
#include <emmintrin.h>
#endif
static void immediate_vectors(void)
{
    unsigned cases = 0;
    for (unsigned bank = 0; bank < 2; ++bank) {
        unsigned width = bank ? 16 : 8;
        for (unsigned code = 0x71; code <= 0x73; ++code)
        for (unsigned group = 0; group < 8; ++group)
        for (unsigned reg = 0; reg < 8; ++reg) {
            uint8_t raw[7] = {0x66, 0x0f, code, 0xc0 + 8 * group + reg, 1};
            unsigned len = 4 + bank;
            uint8_t *p = raw + 1 - bank;
            RSOp o;
            bool valid = group == 2 || group == 6 || (group == 4 && code != 0x73);
            if (!valid) {
                assert(rs_decode(&o, p, len, 3) && o.kind == RS_SERVICE);
                continue;
            }
            assert(rs_decode(&o, p, len - 1, 3) && o.kind == RS_SERVICE);
            unsigned bits = 16u << (code - 0x71);
            for (unsigned n = 0; n <= 255; ++n) {
                raw[4] = (uint8_t)n;
                assert(rs_decode(&o, p, len, 3) == len && o.kind == RS_PACK && rs_vector_shift(o.cc));
                assert(o.src == reg && o.dst == reg && o.width == width &&
                       o.imm == n && (8u << o.extra) == bits && o.cycles == 2);
                uint8_t input[18], expected[18], actual[18];
                for (unsigned i = 0; i < sizeof input; i++) input[i] = (uint8_t)(n * 71 + i * 37 + reg * 9);
                memcpy(expected, input, sizeof input);
                memcpy(actual, input, sizeof input);
                // For each output bit, choose the original bit, zero or sign.
                for (unsigned i = 0; i < width * 8; ++i) {
                    unsigned lane = i & ~(bits - 1);
                    unsigned from = group == 6 ? i - n : i + n;
                    unsigned bit = 0;
                    if (group == 4 && from >= lane + bits) from = lane + bits - 1;
                    if (from - lane < bits) bit = input[1 + from / 8] >> (from & 7) & 1;
                    uint8_t *out = expected + 1 + i / 8;
                    *out = (*out & ~(1u << (i & 7))) | bit << (i & 7);
                }
                rs_packed_step(&o, actual + 1, actual + 1);
                assert(!memcmp(expected, actual, sizeof expected));
                RSVector value;
                memcpy(&value, input + 1, 16);
                rs_packed_apply(&o, &value, &value);
                assert(!memcmp(expected + 1, &value, 16));
#if defined(__aarch64__)
                // Include the branch budget and verify that storing an
                // MMX result leaves the high qword in the frame alone.
                raw[5] = 0xeb;
                raw[6] = (uint8_t)(0u - len - 2);
                RSBlock block = {0};
                RSCode out;
                rs_decode_block(&block, p, len + 2, 3);
                assert(rs_lower(&block, &out) && block.plan.loop && block.plan.bank == width);
                RSNative run = rs_host_publish(out.words, out.bytes);
                assert(run);
                RSFrame f = {.budget = 9};
                memcpy(&f.vectors[reg], input + 1, 16);
                run(&f);
                assert(f.taken && f.iterations == 1 && !f.budget);
                assert(!memcmp(&f.vectors[reg], &value, 16));
#endif
#if defined(__x86_64__)
                __m128i x, amount = _mm_cvtsi32_si128(n);
                memcpy(&x, input + 1, 16);
                if (bits == 16) x = group == 6 ? _mm_sll_epi16(x, amount) :
                                    group == 4 ? _mm_sra_epi16(x, amount) : _mm_srl_epi16(x, amount);
                if (bits == 32) x = group == 6 ? _mm_sll_epi32(x, amount) :
                                    group == 4 ? _mm_sra_epi32(x, amount) : _mm_srl_epi32(x, amount);
                if (bits == 64) x = group == 6 ? _mm_sll_epi64(x, amount) : _mm_srl_epi64(x, amount);
                assert(!memcmp(expected + 1, &x, width));
#endif
                cases++;
            }
            raw[3] &= 63;
            assert(rs_decode(&o, p, len, 3) && o.kind == RS_SERVICE);
        }
        for (unsigned n = 0; n < 65536; ++n) {
            uint8_t data[17];
            for (unsigned i = 0; i < 16; ++i) data[i + 1] = (uint8_t)(((n >> i) & 1) << 7) | (i * 7);
            unsigned mask = rs_byte_mask(data + 1, width);
            assert(mask == (n & (bank ? 65535 : 255)));
        }
        for (unsigned r = 0; r < 256; ++r) {
            uint8_t raw[] = {0x66, 0x0f, 0xd7, r};
            RSOp o;
            assert(rs_decode(&o, raw + 1 - bank, 3 + bank, 3));
            if (r < 0xc0) assert(o.kind == RS_SERVICE);
            else assert(o.kind == RS_XMM_DIRECT && o.cc == RSV_BYTE_MASK && o.width == width &&
                        o.src == (r & 7) && o.dst == ((r >> 3) & 7));
        }
    }
    printf("%u packed immediate shifts, all byte masks exact\n", cases);
}
