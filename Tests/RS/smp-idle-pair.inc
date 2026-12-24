/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * One CPL3 worker, one interruptible kernel waiter. Give the two
 * CPUs independent page directories. Map a second linear view of RAM
 * to test writes that physically alias the waiter's input. */
    mov edi, esi
    shl edi, 12
    add edi, 0x38000
    mov edx, edi
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [edx], 0x87
    mov dword ptr [edx+4], 0x87
    mov dword ptr [edx+0xfec], 0xfec00083
    mov cr3, edx
    mov eax, cr4
#ifdef IDLE_STAMP
    or eax, 0x210
#else
    or eax, 16
#endif
    mov cr4, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    mov ebx, 0x26000
    cmp esi, MP_IDLE_PAIR
    je worker
    mov dword ptr [ebx+4], 0x1ffb0
    mov dword ptr [ebx+36], 0
    mov dword ptr [ebx+40], 0
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x82
#ifdef IDLE_STAMP
    mov dword ptr [0xfee00380], IDLE_STAMP
#else
    mov dword ptr [0xfee00380], 130049
#endif
    lea edi, [ebx+36]
    mov dword ptr [ebx+12], 1
#ifdef IDLE_HALT
    /* The peer is a CPL3 worker throughout this first timer period.
     * Wake via the local timer, then wait for the worker's own signal. */
    sti
    hlt
    cli
#endif
again:
    lea ecx, [ebx+4]
    call dword ptr [ecx]
    pause
    sti
    nop
    nop
    cli
    cmp dword ptr [edi], 0
    je again
#if defined(IDLE_BENCH) && (IDLE_BENCH == 7 || IDLE_BENCH == 8)
    /* Check the signal at wakeup. The two CPUs can be
     * at different positions within one scheduling quantum. */
    mov eax, [edi]
#else
    rdtsc
#endif
    mov [ebx+16], eax
park:
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
worker:
    cmp dword ptr [ebx+12], 1
    jne worker
    fninit
    lgdt [0x1ffa8]
    mov ax, 0x23
    mov ds, ax
    mov es, ax
    push 0x23
    push 0x66000
    push 2
    push 0x1b
    push 0x1fef0
    iretd
    .org 0x2f0
    rdtsc
    mov [ebx+20], eax
#ifdef IDLE_STAMP
    /* The mixed loops observe their own cycle position. Carry both
     * floating point and SSE registers across idle and IRQ boundaries,
     * then wake the peer with a store through a second mapping. */
#ifdef IDLE_BENCH
    mov ecx, VECTOR_REPEAT
#include "smp-vector.inc"
#else
    mov ecx, 60000
#ifdef IDLE_SHIFT
    /* Shift negative and positive words in both register banks.
     * Check every destination byte, both masks, time and EMMS. */
    mov edi, 0x2f000
    mov dword ptr [edi], 0x8123fedc
    mov dword ptr [edi+4], 0x7f0080ff
    mov dword ptr [ebx+24], 0
1:  rdtsc
    add [ebx+60], eax
    movq mm1, [edi]
    psraw mm1, 3
    pslld mm1, 5
    pmovmskb eax, mm1
    movq [edi+16], mm1
    mov [edi+24], eax
    emms
    movq xmm3, [edi]
    punpcklqdq xmm3, xmm3
    psrad xmm3, 2
    psllw xmm3, 5
    psrld xmm3, 9
    pmovmskb eax, xmm3
    mov [edi+28], eax
    movdqa [edi+32], xmm3
    inc dword ptr [ebx+24]
    dec ecx
    jnz 1b
#elif defined(IDLE_PACKED)
    /* Reverse the lanes, interleave, then select from both inputs.
     * Convert and accumulate [1,2,3,4] across the local timer IRQ. */
    mov edi, 0x2f000
    mov dword ptr [edi], 1
    mov dword ptr [edi+4], 2
    mov dword ptr [edi+8], 3
    mov dword ptr [edi+12], 4
    movaps xmm0, [edi]
    pxor xmm2, xmm2
1:  rdtsc
    add [ebx+60], eax
    prefetcht0 [edi+128]
    pshufd xmm3, xmm0, 0x1b
    movdqa xmm4, xmm0
    punpckldq xmm4, xmm3
    shufps xmm4, xmm3, 0x18
    cvtdq2ps xmm5, xmm4
    addps xmm2, xmm5
    cvttps2dq xmm6, xmm2
    movntps [edi+16], xmm6
    dec ecx
    jnz 1b
    movd [ebx+24], xmm6
#elif defined(IDLE_XMM)
    /* A mask precedes packed arithmetic. Exercise the
     * transfer, a dependent move and memory sources
     * across short time slices. Each lane must end at 60000. */
    mov edi, 0x2f000
    mov dword ptr [edi], 0x3f800000
    movss xmm1, [edi]
    shufps xmm1, xmm1, 0
    movaps [edi], xmm1
    xorps xmm2, xmm2
1:  rdtsc
    add [ebx+60], eax
    movmskps edx, xmm2
    addps xmm2, [edi]
    mulps xmm2, xmm1
    movaps xmm3, xmm2
    subps xmm3, [edi]
    addps xmm3, xmm1
    movaps [edi+16], xmm3
    dec ecx
    jnz 1b
    cvttss2si eax, xmm3
    mov [ebx+24], eax
#else
    fld1
    fldz
    pxor xmm0, xmm0
    mov edi, 0x2f000
1:  rdtsc
    movd xmm1, eax
    paddd xmm0, xmm1
    xor eax, ecx
    and eax, 0xffc
    add [edi+eax], ecx
    fadd st(0), st(1)
    dec ecx
    jnz 1b
    fistp dword ptr [ebx+24]
    movd [ebx+60], xmm0
#endif
#endif /* IDLE_BENCH */
    rdtsc
    mov [ebx+48], eax
    mov dword ptr [ebx+0x400024], 1
#else
#ifdef IDLE_INTEGER
    xor eax, eax
    mov ecx, 24000
1:  inc eax
    test eax, 1
    jz even
    xor edx, eax
even:
    rol edx, 5
    dec ecx
    jnz 1b
    mov [ebx+24], eax
    /* A misleading DEC/JNZ count. Any uncommitted private increments
     * on the early exit must be invisible when the loop resumes. */
    xor esi, esi
    mov [ebx+52], esi
    mov ecx, 9001
early:
    add dword ptr [ebx+52], 1
    inc esi
    cmp esi, 2000
    jb more
    mov ecx, 1
more:
    dec ecx
    jnz early
#else
    fld1
    fldz
    mov ecx, 24000
1:  fadd st(0), st(1)
    dec ecx
    jnz 1b
    fistp dword ptr [ebx+24]
#endif
    rdtsc
    mov [ebx+44], eax
#ifdef ALIAS_INPUT
    lea edi, [ebx+0x400024]
#else
    lea edi, [ebx+0x400028]
#endif
#ifdef IDLE_INTEGER
    xor eax, eax
#endif
    mov ecx, 24000
#ifdef IDLE_INTEGER
    /* Warm the very same store and translation for 8000 laps before
     * its first visible change. The waiter must wake within the loop. */
2:  add [edi], eax
    xor edx, [edi]
    rol edx, 7
    /* Two different linear pages with the same data TLB index force
     * a fallback even when the written words are disjoint. */
#ifdef IDLE_TLB_MISS
    mov [ebx+56], eax
#else
    mov [edi+32], edx
#endif
    cmp ecx, 16001
    ja unchanged
    mov eax, 1
unchanged:
#else
2:  fild dword ptr [edi]
    fadd st(0), st(1)
    fistp dword ptr [edi]
#endif
    dec ecx
    jnz 2b
    rdtsc
    mov [ebx+48], eax
#ifndef ALIAS_INPUT
    mov dword ptr [ebx+36], 1
#endif
#endif
3:  cmp dword ptr [ebx+16], 0
    je 3b
    mov dword ptr [ebx], 0x52539821
4:  jmp 4b
    .org 0x380
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .quad 0x00cffa000000ffff, 0x00cff2000000ffff
    .short 39
    .long 0x1ff80
    .org 0x3b0
    mov edx, [ebx+8]
    ret
    .org 0x3d0
    rdtsc
    mov [ebx+8], eax
    mov dword ptr [0xfee000b0], 0
    iretd
#if defined(IDLE_BENCH) && (IDLE_BENCH == 5 || IDLE_BENCH == 6)
    .org 0x3e0
    .long 0x0a112343, 0x33663fff, 0x8001d033, 0x00abff00
#endif
