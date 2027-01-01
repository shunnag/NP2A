// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Compare all immediate bytes and implicit XMM0 overlaps. Keep the x86
// reference and the Arm emitter separate from the common value model.
#include <np2a_sse41.h>
#if defined(__x86_64__)
#include <smmintrin.h>

#define IMM_CASE(k) case k: \
    switch (op) { \
    case 0x10c: return _mm_castps_si128(_mm_blend_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y), (k)&15)); \
    case 0x10d: return _mm_castpd_si128(_mm_blend_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y), (k)&3)); \
    case 0x10e: return _mm_blend_epi16(x, y, k); \
    case 0x121: return _mm_castps_si128(_mm_insert_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y), k)); \
    case 0x142: return _mm_mpsadbw_epu8(x, y, (k)&7); \
    default: abort(); \
    }
#define IMM4(k) IMM_CASE(k) IMM_CASE(k+1) IMM_CASE(k+2) IMM_CASE(k+3)
#define IMM16(k) IMM4(k) IMM4(k+4) IMM4(k+8) IMM4(k+12)
static __m128i media_reference(unsigned op, unsigned imm, __m128i x, __m128i y, __m128i z)
{
    switch (op) {
    case 0x10: return _mm_blendv_epi8(x, y, z);
    case 0x14: return _mm_castps_si128(_mm_blendv_ps(_mm_castsi128_ps(x), _mm_castsi128_ps(y), _mm_castsi128_ps(z)));
    case 0x15: return _mm_castpd_si128(_mm_blendv_pd(_mm_castsi128_pd(x), _mm_castsi128_pd(y), _mm_castsi128_pd(z)));
    case 0x20: return _mm_cvtepi8_epi16(y);
    case 0x21: return _mm_cvtepi8_epi32(y);
    case 0x22: return _mm_cvtepi8_epi64(y);
    case 0x23: return _mm_cvtepi16_epi32(y);
    case 0x24: return _mm_cvtepi16_epi64(y);
    case 0x25: return _mm_cvtepi32_epi64(y);
    case 0x2a: return y;
    case 0x30: return _mm_cvtepu8_epi16(y);
    case 0x31: return _mm_cvtepu8_epi32(y);
    case 0x32: return _mm_cvtepu8_epi64(y);
    case 0x33: return _mm_cvtepu16_epi32(y);
    case 0x34: return _mm_cvtepu16_epi64(y);
    case 0x35: return _mm_cvtepu32_epi64(y);
    }
    switch (imm) {
        IMM16(0) IMM16(16) IMM16(32) IMM16(48)
        IMM16(64) IMM16(80) IMM16(96) IMM16(112)
        IMM16(128) IMM16(144) IMM16(160) IMM16(176)
        IMM16(192) IMM16(208) IMM16(224) IMM16(240)
    }
    abort();
}
#undef IMM_CASE
#undef IMM4
#undef IMM16
#endif

static unsigned media_vectors(unsigned samples)
{
    const unsigned codes[] = {0x10,0x14,0x15,0x20,0x21,0x22,0x23,0x24,0x25,0x2a,
                              0x30,0x31,0x32,0x33,0x34,0x35,0x10c,0x10d,0x10e,0x121,0x142};
    unsigned count = 0;
    if (samples < 256) samples = 256;
    for (unsigned i = 0; i < sizeof(codes)/sizeof(codes[0]); i++)
    for (unsigned shape = 0; shape < 6; shape++) {
        unsigned op = codes[i], d = shape == 2 || shape == 4 ? 0 : 1;
        unsigned s = shape == 1 ? 1 : shape == 3 || shape == 4 ? 0 : 2;
        bool memory = shape == 5;
        bool valid = memory ? np2a_media_size(op) == 16 : op != 0x2a;
        unsigned len = op >= 0x100 ? 6 : 5;
        uint8_t code[8] = {0x66, 0x0f, op >= 0x100 ? 0x3a : 0x38, op,
                           (d << 3) | (memory ? 3 : 0xc0 | s)};
        code[len] = 0xeb;
        code[len+1] = (uint8_t)(0u-len-2);
        RSOp decoded;
        if (!valid) {
            assert(rs_decode(&decoded, code, len+2, 3) == 2 && decoded.kind == RS_SERVICE);
            continue;
        }
        for (unsigned n = 1; n < len; n++)
            assert(!rs_decode(&decoded, code, n, 3) || decoded.kind == RS_SERVICE);
        for (unsigned imm = 0; imm < (len == 6 ? 256u : 1u); imm++) {
            if (len == 6) code[5] = imm;
            assert(rs_decode(&decoded, code, len, 3) == len && decoded.kind == RS_PACK);
            assert(decoded.dst == d && decoded.src == (memory ? RS_MEM : s));
            assert(rs_xmm_aligned(&decoded) && rs_vector_extension(decoded.cc) == 2);
#if defined(__aarch64__)
            RSBlock block = {0};
            RSCode out;
            rs_decode_block(&block, code, len+2, 3);
            assert(rs_lower(&block, &out) && block.plan.loop && !block.plan.floating);
            assert(block.plan.xmm && block.plan.extensions == 2);
            if (rs_media_masked(op)) assert(block.plan.vector_inputs & 1);
            RSNative run = rs_host_publish(out.words, out.bytes);
            assert(run);
#endif
            for (unsigned j = imm; j < samples; j += len == 6 ? 256 : 1) {
                _Alignas(16) NP2AMedia r[3], actual;
                for (unsigned k = 0; k < 3; k++)
                    for (unsigned lane = 0; lane < 4; lane++) r[k].d[lane] = draw();
                NP2AMedia expected = np2a_media_vector(r[d], r[s], r[0], op, imm);
#if defined(__aarch64__)
                RSFrame f = {.budget = 9};
                memcpy(f.vectors, r, sizeof(r));
                f.window[0] = rs_window((uintptr_t)&r[s], 0, 0);
                run(&f);
                assert(f.taken && f.iterations == 1 && !f.budget);
                for (unsigned k = 0; k < 3; k++)
                    if (k != d) assert(!memcmp(&f.vectors[k], &r[k], 16));
                memcpy(&actual, &f.vectors[d], 16);
#else
                __m128i regs[3];
                memcpy(regs, r, sizeof(regs));
                __m128i result = media_reference(op, imm, regs[d], regs[s], regs[0]);
                memcpy(&actual, &result, 16);
                if (op == 0x10) {
                    if ((j & 7) == 0) regs[s] = _mm_setzero_si128();
                    unsigned flags = (_mm_testz_si128(regs[d], regs[s]) << 6) | _mm_testc_si128(regs[d], regs[s]);
                    memcpy(r, regs, sizeof(r));
                    assert(flags == np2a_ptest(r[d], r[s]));
                }
#endif
                if (memcmp(&actual, &expected, 16)) {
                    fprintf(stderr, "SSE4.1 opcode %03x shape %u imm %u sample %u\n", op, shape, imm, j);
                    abort();
                }
                count++;
            }
        }
    }
    return count;
}
