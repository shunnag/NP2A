// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Legacy immediate shuffles. Run each literal opcode on x86, and a
// loop with the same immediate and three operand layouts on Arm.
#if defined(__x86_64__)
#define XMM_ORDER(op,k) __asm__ volatile("movdqu %0, %%xmm0\nmovdqu %1, %%xmm1\n" \
    ".byte " op ",0xc1,%c2\nmovdqu %%xmm0, %0" : "+m"(*x) : "m"(*y), "i"(k) : "xmm0","xmm1")
#define MM_ORDER(op,k) __asm__ volatile("movq %0, %%mm0\nmovq %1, %%mm1\n" \
    ".byte " op ",0xc1,%c2\nmovq %%mm0, %0\nemms" : "+m"(*x) : "m"(*y), "i"(k) : "mm0","mm1")
#define ORDER_CASE(k) case k: \
    switch (op) { \
    case 0: MM_ORDER("0x0f,0x3a,0x0f", k); break; \
    case 1: XMM_ORDER("0x66,0x0f,0x3a,0x0f", k); break; \
    case 2: MM_ORDER("0x0f,0x70", k); break; \
    case 3: XMM_ORDER("0xf2,0x0f,0x70", k); break; \
    case 4: XMM_ORDER("0xf3,0x0f,0x70", k); break; \
    case 5: XMM_ORDER("0x66,0x0f,0x70", k); break; \
    case 6: XMM_ORDER("0x0f,0xc6", k); break; \
    case 7: XMM_ORDER("0x66,0x0f,0xc6", k); break; \
    } break
#define ORDER4(k) ORDER_CASE(k); ORDER_CASE(k+1); ORDER_CASE(k+2); ORDER_CASE(k+3)
#define ORDER16(k) ORDER4(k); ORDER4(k+4); ORDER4(k+8); ORDER4(k+12)

static void shuffle_reference(RSVector *x, const RSVector *y, unsigned op, unsigned imm)
{
    switch (imm) {
        ORDER16(0); ORDER16(16); ORDER16(32); ORDER16(48);
        ORDER16(64); ORDER16(80); ORDER16(96); ORDER16(112);
        ORDER16(128); ORDER16(144); ORDER16(160); ORDER16(176);
        ORDER16(192); ORDER16(208); ORDER16(224); ORDER16(240);
        default: abort();
    }
}
#undef ORDER4
#undef ORDER16
#undef ORDER_CASE
#undef MM_ORDER
#undef XMM_ORDER
#endif

static unsigned shuffle_vectors(unsigned samples)
{
    static const unsigned prefix[] = {0, 0x66, 0, 0xf2, 0xf3, 0x66, 0, 0x66};
    unsigned count = 0;
    if (samples < 256) samples = 256;
    for (unsigned op = 0; op < 8; op++)
    for (unsigned shape = 0; shape < 3; shape++)
    for (unsigned imm = 0; imm < 256; imm++) {
        unsigned w = op == 0 || op == 2 ? 8 : 16;
        unsigned n = 0;
        uint8_t code[8];
        if (prefix[op]) code[n++] = prefix[op];
        code[n++] = 0x0f;
        if (op < 2) code[n++] = 0x3a;
        code[n++] = op < 2 ? 0x0f : op < 6 ? 0x70 : 0xc6;
        code[n++] = shape == 0 ? 0xd5 : shape == 1 ? 0xd2 : 0x13;
        code[n++] = imm;
        code[n] = 0xeb;
        code[n+1] = (uint8_t)(0u-n-2);
        RSOp v;
        assert(rs_decode(&v, code, n-1, 3) && v.kind == RS_SERVICE);
        assert(rs_decode(&v, code, n, 3) == n && v.kind == RS_PACK && rs_shuffle(v.cc));
        assert(v.width == w && v.imm == imm && rs_xmm_aligned(&v) == (w == 16));
        assert(v.dst == 2 && v.src == (shape == 0 ? 5 : shape == 1 ? 2 : RS_MEM));
#if defined(__aarch64__)
        RSBlock block = {0};
        RSCode out;
        rs_decode_block(&block, code, n+2, 3);
        assert(rs_lower(&block, &out) && block.plan.loop && block.plan.extensions == (op < 2));
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
#endif
        for (unsigned j = imm; j < samples; j += 256) {
            _Alignas(16) RSVector a, b;
            for (unsigned k = 0; k < 16; k++) {
                a.lane[k] = draw() >> 3;
                b.lane[k] = draw() >> 8;
            }
            if (shape == 1) b = a;
            RSVector expected = a;
            rs_packed_apply(&v, &expected, shape == 1 ? &expected : &b);
            check_step(&v, &a, shape == 1 ? &a : &b, &expected);
#if defined(__aarch64__)
            RSFrame f = {.budget = 9};
            f.vectors[2] = a;
            f.vectors[5] = b;
            f.window[0] = rs_window((uintptr_t)&b, 0, 0);
            run(&f);
            assert(f.taken && f.iterations == 1 && !f.budget && !memcmp(&f.vectors[5], &b, 16));
            a = f.vectors[2];
#else
            shuffle_reference(&a, &b, op, imm);
#endif
            if (memcmp(&a, &expected, 16)) {
                fprintf(stderr, "shuffle form %u shape %u control %02x sample %u\n", op, shape, imm, j);
                abort();
            }
            count++;
        }
    }
    return count;
}
