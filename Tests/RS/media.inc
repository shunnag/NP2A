/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The same media instructions run on the RS and Core i profiles. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
.macro testbits mask, flags
    mov eax, 0x7fffffff
    add eax, 1                     /* dirty OF, SF, AF and PF */
    ptest xmm1, \mask
    pushfd
    pop eax
    and eax, 0x8d5
    cmp eax, \flags
    jne failed
    inc edi
.endm
    pcmpeqd xmm1, xmm1
    pxor xmm2, xmm2
    testbits xmm2, 0x41            /* empty subset */
    testbits xmm1, 1               /* nonempty subset */
    mov eax, 1
    movd xmm1, eax
    mov eax, 3
    movd xmm2, eax
    testbits xmm2, 0               /* partial overlap */
    mov eax, 2
    movd xmm2, eax
    testbits xmm2, 0x40            /* no overlap */
    mov dword ptr [ebp], 0x03020100
    mov dword ptr [ebp+4], 0x07060504
    mov dword ptr [ebp+8], 0x0b0a0908
    mov dword ptr [ebp+12], 0x0f0e0d0c
    movaps xmm1, [ebp]
    mov eax, 0x80000000
    movd xmm0, eax
    pslldq xmm0, 12
    blendvpd xmm0, xmm1, xmm0       /* implicit input aliases destination */
    movaps [ebp+16], xmm0
    cmp dword ptr [ebp+20], 0
    jne failed
    cmp dword ptr [ebp+28], 0x0f0e0d0c
    jne failed
    inc edi
    pxor xmm3, xmm3
    pblendw xmm3, [ebp], 0xa5
    movaps [ebp+16], xmm3
    cmp dword ptr [ebp+16], 0x00000100
    jne failed
    cmp dword ptr [ebp+28], 0x0f0e0000
    jne failed
    inc edi
    movaps xmm3, xmm1
    pmovzxbw xmm3, xmm3             /* read all source bytes before expanding */
    movaps [ebp+16], xmm3
    cmp dword ptr [ebp+28], 0x00070006
    jne failed
    inc edi
    mov eax, 0x800000ff
    movd xmm3, eax
    pmovsxbd xmm3, xmm3
    movaps [ebp+16], xmm3
    cmp dword ptr [ebp+16], -1
    jne failed
    cmp dword ptr [ebp+28], -128
    jne failed
    inc edi
    mov eax, 0x9876fedc
    pinsrb xmm1, eax, 0x8f
    pextrb edx, xmm1, 0x2f
    cmp edx, 0xdc
    jne failed
    inc edi
    mov dword ptr [ebp+18], -1
    pextrw word ptr [ebp+19], xmm1, 0x86
    cmp dword ptr [ebp+18], 0xff0d0cff
    jne failed
    inc edi
    pinsrd xmm1, dword ptr [ebp+2], 0xfd
    pextrd edx, xmm1, 1
    cmp edx, 0x05040302
    jne failed
    inc edi
    insertps xmm1, xmm1, 0x61
    extractps edx, xmm1, 2
    cmp edx, 0x05040302
    jne failed
    movd edx, xmm1
    test edx, edx
    jnz failed
    inc edi
    insertps xmm1, dword ptr [ebp+1], 0xc8
    movd edx, xmm1
    cmp edx, 0x04030201
    jne failed
    extractps edx, xmm1, 3
    test edx, edx
    jnz failed
    inc edi
    movntdqa xmm1, [ebp]
    mpsadbw xmm1, xmm1, 0xfd        /* 4-bytes vs 4-bytes, start at 4 for both */
    movaps [ebp+16], xmm1
    cmp dword ptr [ebp+16], 0x00040000
    jne failed
    cmp dword ptr [ebp+28], 0x001c0018
    jne failed
    inc edi
    movaps xmm1, [ebp]
    mpsadbw xmm1, [ebp], 0x03
    movaps [ebp+16], xmm1
    cmp dword ptr [ebp+16], 0x002c0030
    jne failed
    cmp dword ptr [ebp+28], 0x00140018
    jne failed
#include "sse-alias.inc"
