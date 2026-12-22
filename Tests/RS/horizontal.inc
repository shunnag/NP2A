/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Horizontal sums and dot products. Check the reduction order, source
 * overlap, input and output masks, #XM restart and memory alignment. */
    mov dword ptr [0x28098], 0x0008ff80
    mov dword ptr [0x2809c], 0x00018e00
    mov dword ptr [0x28068], 0x0008ffa0
    mov dword ptr [0x2806c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
.macro control value
    mov dword ptr [ebp], \value
    ldmxcsr [ebp]
.endm
.macro check reg, value, csr
    movd eax, \reg
    cmp eax, \value
    jne failed
    stmxcsr [ebp+4]
    cmp dword ptr [ebp+4], \csr
    jne failed
    inc edi
.endm
    control 0x1f80
    mov dword ptr [ebp+16], 0x60ad78ec  /* 1e20, 3, -1e20, 4 */
    mov dword ptr [ebp+20], 0x40400000
    mov dword ptr [ebp+24], 0xe0ad78ec
    mov dword ptr [ebp+28], 0x40800000
    mov eax, 0x3f800000
    movd xmm1, eax
    shufps xmm1, xmm1, 0
    movaps xmm0, [ebp+16]
    dpps xmm0, xmm1, 0xff           /* (1e20+3)+(-1e20+4), rounded in pairs */
    check xmm0, 0, 0x1fa0
    control 0x1f80
    dpps xmm1, [ebp+16], 0xaa      /* 0,7,0,7 */
    check xmm1, 0, 0x1f80
    haddps xmm1, xmm1
    movaps [ebp+32], xmm1
    cmp dword ptr [ebp+40], 0x40e00000
    jne failed
    hsubps xmm1, xmm1
    check xmm1, 0, 0x1f80
    mov eax, 0x80000000
    movd xmm2, eax
    shufps xmm2, xmm2, 0x44
    pslldq xmm2, 4
    mov eax, 0x3ff00000
    movd xmm3, eax
    shufps xmm3, xmm3, 0x44
    pslldq xmm3, 4
    dppd xmm2, xmm3, 0xff           /* -0+-0 stays negative */
    movmskpd eax, xmm2
    cmp eax, 3
    jne failed
    inc edi
    haddpd xmm3, xmm3
    hsubpd xmm3, xmm3
    movaps [ebp+32], xmm3
    mov eax, [ebp+36]
    or eax, [ebp+44]
    jne failed
    inc edi
    mov eax, 0x7f800001
    movd xmm4, eax
    control 0x1f00
    dpps xmm4, xmm4, 0xef           /* masked input skips signaling NaN */
    check xmm4, 0, 0x1f00
    xor ebx, ebx
    mov eax, 0x7f800001
    movd xmm4, eax
    dpps xmm4, xmm4, 0x10           /* masked output still raises #I */
    cmp ebx, 1
    jne failed
    cmp dword ptr [ebp+32], 0x1f01
    jne failed
    cmp dword ptr [ebp+36], 0x7f800001
    jne failed
    check xmm4, 0, 0x1f81
    control 0x1f80
    movaps xmm5, [ebp+16]
    addsubps xmm5, xmm5
    check xmm5, 0, 0x1f80
    movaps [ebp+32], xmm5
    cmp dword ptr [ebp+36], 0x40c00000
    jne failed
    addsubpd xmm2, xmm2
    movmskpd eax, xmm2
    cmp eax, 2
    jne failed
    inc edi
    lea esi, [ebp+17]
    haddps xmm5, [esi]              /* F2 here still reads aligned 128 bits */
    cmp ebx, 2
    jne failed
    lea esi, [ebp+17]
    dppd xmm5, [esi], 0
    cmp ebx, 3
    jne failed
    jmp horiz_done
    .org 0x380
    inc ebx
    stmxcsr [ebp+32]
    movd [ebp+36], xmm4
    control 0x1f80
    iretd
    .org 0x3a0
    add esp, 4
    inc ebx
    dec esi
    iretd
horiz_done:
