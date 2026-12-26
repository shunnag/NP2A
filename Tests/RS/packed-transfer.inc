// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Test all 64 pairs of IA-32 register numbers, including ESP. The x86
// reference uses intrinsics so the test never touches its stack pointer.
#if defined(__x86_64__)
#include <emmintrin.h>
#endif
#if defined(__aarch64__)
static void transfer_guards(void)
{
    // A mask or MOVD may invalidate a later address, unlike a move
    // into the XMM register with the same number as that address.
    static const uint8_t rejected[][12] = {
        {0x0f,0x50,0xc1,0x8b,0x08,0xeb,0},
        {0x66,0x0f,0xd7,0xc1,0x8b,0x08,0xeb,0},
        {0x66,0x0f,0x7e,0xc8,0x8b,0x08,0xeb,0},
        {0x0f,0x6e,0xc0,0xeb,0}, {0x0f,0xd7,0xc0,0xeb,0},
        {0x66,0x0f,0x6e,0x00,0xeb,0}, {0x66,0x0f,0x7e,0x00,0xeb,0},
        {0x0f,0xef,0xc1,0x0f,0x50,0xc1,0xeb,0},
        {0x0f,0x50,0xc1,0x0f,0xef,0xc1,0xeb,0},
        {0x0f,0x5b,0xc0,0xeb,0}, {0x0f,0xc2,0xc0,0,0xeb,0},
    };
    RSBlock b = {0};
    RSCode code;
    for (unsigned i = 0; i < sizeof(rejected)/sizeof(*rejected); ++i) {
        rs_decode_block(&b, rejected[i], sizeof(rejected[i]), 3);
        assert(!rs_lower(&b, &code));
    }

    // MOVD XMM0, ECX / MOV EDX,[EAX] / MOVMSKPS EAX,XMM0 / JMP back.
    // EAX is overwritten, so the loop cannot cache the initial address.
    uint8_t loop[] = {0x66,0x0f,0x6e,0xc1,0x8b,0x10,0x0f,0x50,0xc0,0xeb,0xf5};
    rs_decode_block(&b, loop, sizeof(loop), 3);
    assert(rs_lower(&b, &code) && b.plan.transfer && b.plan.loop && b.plan.nmem == 1);
    assert(!b.plan.promoted && !b.plan.stationary && !b.plan.strided);
    RSNative run = rs_host_publish(code.words, code.bytes);
    assert(run);
    uint32_t data = 0x78563412;
    RSFrame f = {.budget = 100};
    f.window[0] = rs_window((uintptr_t)&data, 0, 0); // exactly one legal offset
    f.r[RS_AX] = 1;
    f.r[RS_CX] = 0x80000000;
    memset(f.vectors, 0xff, sizeof(f.vectors));
    RSFrame before = f;
    run(&f);
    assert(!f.iterations && !memcmp(f.r, before.r, sizeof(f.r)) &&
           !memcmp(f.vectors, before.vectors, sizeof(f.vectors)));
    f.r[RS_AX] = 0;
    run(&f);
    assert(f.iterations == 1 && f.r[RS_AX] == 1 && f.r[RS_DX] == data);
    RSVector v = {0};
    v.lane[3] = 0x80;
    assert(!memcmp(&v, &f.vectors[0], sizeof(v)));
}
#endif

static void transfer_vectors(void)
{
    unsigned cases = 0;
    static const uint8_t ops[] = {0x6e,0x7e,0x50,0x50,0xd7};
#if defined(__aarch64__)
    transfer_guards();
#endif
    for (unsigned op = 0; op < 5; ++op)
    for (unsigned pair = 0; pair < 64; ++pair) {
        unsigned v = pair & 7, g = pair >> 3;
        unsigned rm = op < 2 ? v * 8 + g : pair;
        uint8_t bytes[] = {0x66,0x0f,ops[op],0xc0 | rm,0xeb,0};
        unsigned skip = op == 2;
        RSOp ins;
        assert(rs_decode(&ins, bytes + skip, sizeof(bytes)-skip, 3) == 4-skip);
        assert(ins.kind == RS_XMM_DIRECT && ins.src == (op ? v : g) && ins.dst == (op ? g : v));
#if defined(__aarch64__)
        RSBlock block = {0};
        RSCode code;
        rs_decode_block(&block, bytes + skip, sizeof(bytes)-skip, 3);
        assert(rs_lower(&block, &code) && block.plan.bank == 16 && block.plan.xmm);
        assert(block.plan.transfer && !block.plan.writer && !block.plan.floating);
        assert(block.plan.vector_inputs == (1u << v) && block.plan.vector_outputs == (!op << v));
        RSNative run = rs_host_publish(code.words, code.bytes);
        assert(run);
#endif
        // Every 16-bit sign pattern appears exactly once per instruction.
        for (unsigned mask = pair; mask < 65536; mask += 64) {
            uint32_t word = draw(), result = word;
            RSVector x, expected = {0};
            for (unsigned i = 0; i < 16; ++i)
                x.lane[i] = (draw() & 127) | (((mask >> i) & 1) << 7);
            if (op == 0) memcpy(&expected, &word, 4);
            else {
                expected = x;
                if (op == 1) memcpy(&result, &x, 4);
                else {
                    unsigned step = op == 2 ? 4 : op == 3 ? 8 : 1;
                    result = 0;
                    for (unsigned i = 0; i < 16/step; ++i)
                        result |= ((mask >> (i*step + step-1)) & 1) << i;
                }
            }
#if defined(__aarch64__)
            RSFrame f = {.budget = 16};
            for (unsigned i = 0; i < 8; ++i) {
                f.r[i] = word ^ (i+1);
                memset(&f.vectors[i], i+1, 16);
            }
            f.r[g] = word;
            f.vectors[v] = x;
            RSFrame want = f;
            want.r[g] = result;
            want.vectors[v] = expected;
            run(&f);
            assert(f.taken && f.iterations == 1 && !memcmp(want.r, f.r, sizeof(f.r)) &&
                   !memcmp(want.vectors, f.vectors, sizeof(f.vectors)));
#elif defined(__x86_64__)
            __m128i ref;
            memcpy(&ref, &x, 16);
            switch (op) {
            case 0: ref = _mm_cvtsi32_si128((int)word); break;
            case 1: word = _mm_cvtsi128_si32(ref); break;
            case 2: word = _mm_movemask_ps(_mm_castsi128_ps(ref)); break;
            case 3: word = _mm_movemask_pd(_mm_castsi128_pd(ref)); break;
            case 4: word = _mm_movemask_epi8(ref); break;
            }
            assert(word == result && !memcmp(&ref, &expected, 16));
#endif
            ++cases;
        }
    }
    printf("%u XMM/GPR transfers OK\n", cases);
}
