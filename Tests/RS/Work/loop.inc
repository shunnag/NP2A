/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Identical loop body in the boot sector and optional x86_64 comparison.
 * DATA is ESI on IA-32 and RSI for the caller's 64-bit host pointer. */
#if defined(__x86_64__)
#define DATA rsi
#else
#define DATA esi
#endif
#if defined(INTEGER)
    add eax, ebx
    xor edx, eax
    rol edx, 5
    add edi, edx
    xor ebx, edi
    ror ebx, 3
    sub eax, edi
    xor edx, ebx
    add ebx, 0x13579bdf
    xor eax, 0x98210531
#elif defined(RAM)
    add [DATA], eax
    mov ebx, [DATA+4]
    xor edx, [DATA]
    rol edx, 7
    add ebx, edx
    mov [DATA+8], ebx
    ror eax, 11
    xor eax, [DATA+8]
    add [DATA+4], eax
    mov [DATA+12], edx
#elif defined(BRANCH)
    imul eax, eax, 1664525
    add eax, 1013904223
    test eax, eax
    jns 1f
    xor edx, eax
    add edi, edx
1:  cmp ebx, eax
    cmovl ebx, eax
    ror edx, 7
#elif defined(DOT)
    movups xmm1, [DATA]
    paddd xmm1, xmm2
    movaps xmm6, xmm1
    andps xmm1, xmm3
    orps xmm1, xmm4
    dpps xmm1, xmm1, 0xff
    paddd xmm0, xmm1
    xorps xmm6, xmm1
    movups [DATA], xmm6
#elif defined(FLOATING)
#if defined(LANES)
    /* Reassemble a vector from a pair and two scalar attributes. */
    movss xmm1, [DATA+8]
    movss xmm7, [DATA+12]
    unpcklps xmm1, xmm7
    movlhps xmm1, xmm1
    movlps xmm1, [DATA]
#else
    movups xmm1, [DATA]
#endif
    paddd xmm1, xmm2
    movaps xmm6, xmm1
    andps xmm1, xmm3
    orps xmm1, xmm4
    mulps xmm0, xmm5
    addps xmm0, xmm1
    sqrtps xmm0, xmm0
    xorps xmm6, xmm0
#if defined(LANES)
    movsd [DATA], xmm6
    movhps [DATA+8], xmm6
#else
    movups [DATA], xmm6
#endif
#elif defined(SHUFFLE)
    movdqu xmm1, [DATA]
    paddd xmm1, xmm2
    pshufb xmm1, xmm2
    paddd xmm0, xmm2
    pxor xmm1, xmm0
    pmulld xmm1, xmm2
    paddd xmm1, [DATA]
    paddd xmm0, xmm1
    movdqu [DATA], xmm1
#elif defined(PIXELS)
    movdqu xmm1, [DATA]
    paddb xmm1, xmm2
    pxor xmm1, xmm0
    pavgb xmm1, [DATA]
    paddb xmm0, xmm1
    movdqu [DATA], xmm1
#else
#error Expected one benchmark
#endif
    sub ecx, 1
    jnz kernel
#undef DATA
