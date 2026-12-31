/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Independent 2-CPU test disks for Scripts/benchmark-rs-vector.
 * RDTSC is part of the result, never the host timing source. */
#if IDLE_BENCH == 1
    mov edi, 0x2f000
    mov dword ptr [edi], 0x7fff8000
    mov dword ptr [edi+4], 0xaabbccdd
    movaps xmm4, [edi]
    movaps xmm5, xmm4
1:  rdtsc
    xor [ebx+60], eax
    movmskps eax, xmm4
    movaps xmm0, [edi]
    movaps xmm1, xmm4
    shufps xmm0, xmm4, 0xc9
    pshufd xmm2, xmm0, 0x0f
    punpckldq xmm1, xmm0
    punpckhwd xmm2, xmm1
    movd eax, xmm2
    xor [ebx+60], eax
    por xmm4, xmm2
    shufps xmm5, xmm5, 0x1b
    pxor xmm4, xmm5
    movlps xmm5, [edi+8]
    movaps [edi+32], xmm4
    movups [edi+52], xmm1
    movdqu [edi+77], xmm2
    dec ecx
    jnz 1b
#elif IDLE_BENCH == 2
    mov edi, 0x2f000
    mov dword ptr [edi], 33
    mov dword ptr [edi+4], -7
    mov dword ptr [edi+8], 123
    mov dword ptr [edi+12], 0xf1234
1:  rdtsc
    xor [ebx+60], eax
    prefetcht0 [edi+ecx*4+128]
    movd xmm0, [edi]
    movd eax, xmm0
    movd mm1, eax
    movd [edi+16], mm1
    movd xmm3, eax
    emms
    cvtdq2ps xmm4, [edi]
    cvtps2dq xmm5, xmm4
    cvttps2dq xmm6, xmm4
    movntps [edi+32], xmm5
    movntpd [edi+48], xmm6
    dec ecx
    jnz 1b
#elif IDLE_BENCH == 3
    mov edi, 0x2f000
    mov dword ptr [edi], 33
    mov dword ptr [edi+4], -7
1:  rdtsc
    xor [ebx+60], eax
    movdqa xmm0, [edi]
    movd mm1, ecx
    psraw mm1, 3
    pslld mm1, 6
    psrlq mm1, 4
    pmovmskb eax, mm1
    mov [edi+28], eax
    movq [edi+16], mm1
    emms
    psrad xmm0, 2
    pslld xmm0, 17
    psrld xmm0, 9
    pmovmskb eax, xmm0
    mov [edi+24], eax
    psllw xmm0, 5
    psraw xmm0, 4
    movdqa [edi+32], xmm0
    dec ecx
    jnz 1b
#elif IDLE_BENCH == 4
    /* Positive normals keep the test comparable on the earlier core. */
    mov edi, 0x2f000
    mov dword ptr [edi], 0x3f800001
    mov dword ptr [edi+4], 0x3f900000
    mov dword ptr [edi+8], 0x45876543
    mov dword ptr [edi+12], 0x67345678
1:  rdtsc
    xor [ebx+60], eax
    movaps xmm0, [edi]
    rsqrtps xmm1, xmm0
    rcpps xmm2, [edi]
    rcpps xmm3, xmm1
    rsqrtps xmm4, xmm2
    movaps [edi+16], xmm1
    movaps [edi+32], xmm2
    rcpss xmm3, [edi+8]
    rsqrtss xmm4, xmm1
    movaps [edi+48], xmm3
    movaps [edi+64], xmm4
    dec ecx
    jnz 1b
#elif IDLE_BENCH == 5
    /* Eight independent ramps. All 16-bit words participate and the
     * six green bits of the result straddle a byte. Keep RDTSC
     * outside this integer-only loop so the native trace can run. */
    mov edi, 0x2f000
    movdqa xmm5, [0x1ffe0]
    movdqa [edi], xmm5
    pxor xmm0, xmm0
    pxor xmm4, xmm4
1:  paddw xmm0, xmm5
    movdqa xmm1, xmm0
    movdqa xmm2, xmm0
    movdqa xmm3, xmm0
    psrlw xmm1, 11
    psllw xmm1, 11
    psrlw xmm2, 10
    psllw xmm2, 5
    psrlw xmm3, 11
    por xmm1, xmm2
    por xmm1, xmm3
    paddw xmm4, xmm1
    dec ecx
    jnz 1b
    movdqa [edi+16], xmm4
    movdqa [edi+32], xmm1
    rdtsc
    mov [ebx+60], eax
#elif IDLE_BENCH == 6
    /* Non-FP conversions used to choose a path or a clip mask. Keep
     * all five transfers in one trace and accumulate every result. */
    mov edi, 0x2f000
    movdqa xmm5, [0x1ffe0]
    pxor xmm2, xmm2
    movdqa [edi], xmm2
1:  imul eax, ecx, 0x9e3779b1
    pcmpeqd xmm0, xmm0
    movd xmm0, eax
    por xmm2, xmm0
    pshufd xmm1, xmm0, 0
    pxor xmm1, xmm5
    pmovmskb eax, xmm1
    add [edi], eax
    movmskps eax, xmm1
    add [edi+4], eax
    movmskpd eax, xmm1
    add [edi+8], eax
    movd eax, xmm1
    add [edi+12], eax
    dec ecx
    jnz 1b
    movdqa [edi+16], xmm2
    rdtsc
    mov [ebx+60], eax
#elif IDLE_BENCH == 7 || IDLE_BENCH == 8
    /* Both destinations are in the second mapping of the same physical
     * page. Only the former overlaps the poll word within a 16-byte store.
     * Wake that peer halfway through instead of at the final store. */
#if IDLE_BENCH == 7
    mov edi, 0x426020
#else
    mov edi, 0x426040
#endif
1:  mov eax, ecx
    sub eax, VECTOR_REPEAT / 2
    movd xmm0, eax
    psrad xmm0, 31
    pshufd xmm1, xmm0, 0
    movdqa [edi], xmm1
    dec ecx
    jnz 1b
    rdtsc
    mov [ebx+60], eax
#else
#error Unknown SIMD benchmark
#endif
    stmxcsr [ebx+24]
