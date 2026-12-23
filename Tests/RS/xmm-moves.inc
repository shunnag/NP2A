/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Exercise the decoded path on warm pages and retry a split store.
 * Only the RS profile enforces whole-access validation in this case. */
    mov dword ptr [0x50000], 0x51003
    xor ecx, ecx
    mov eax, 3
1:  mov [0x51000+ecx*4], eax
    add eax, 4096
    inc ecx
    cmp ecx, 256
    jb 1b
    mov dword ptr [0x51190], 0
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    mov esi, 0x64000
    mov ebp, 0x40000
    mov dword ptr [esi-8], 0x80000000
    mov dword ptr [esi-4], 0x3f800000
    mov dword ptr [ebp], 0x40000000
    mov dword ptr [ebp+4], 0xbf800000
    mov dword ptr [ebp+8], 0x7f800001
    mov dword ptr [ebp+12], 0xff800000
    movaps xmm3, [ebp]
    xor ebx, ebx
#if defined(XMMMOVES)
    movlps xmm3, [esi-8]
    movmskps eax, xmm3             /* -0, 1, sNaN, -inf */
    cmp eax, 9
    jne failed
    movmskpd edx, xmm3
    cmp edx, 2
    jne failed
    inc edi
    movhlps xmm3, xmm3
    movlpd [esi-8], xmm3
    cmp dword ptr [esi-8], 0x7f800001
    jne failed
    movlhps xmm3, xmm3
    movhps [esi-8], xmm3
    cmp dword ptr [esi-4], 0xff800000
    jne failed
    inc edi
    movlpd xmm3, [ebp]
    movhpd xmm3, [esi-8]
    movhpd [ebp+19], xmm3           /* unaligned */
    cmp dword ptr [ebp+19], 0x7f800001
    jne failed
    movhps xmm4, [ebp]
    movhlps xmm5, xmm4
    movlhps xmm5, xmm3
    movmskps eax, xmm5
    cmp eax, 10
    jne failed
    inc edi
    unpckhps xmm5, xmm3
    movaps [ebp+32], xmm5
    cmp dword ptr [ebp+36], 0x7f800001
    jne failed
    unpcklpd xmm5, xmm3
    unpckhpd xmm5, [ebp]
    movaps [ebp+32], xmm5
    cmp dword ptr [ebp+32], 0x40000000
    jne failed
    cmp dword ptr [ebp+44], 0xff800000
    jne failed
    stmxcsr [ebp+48]
    test byte ptr [ebp+48], 0x3f
    jnz failed
#else
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x28030], 0x0008ff50
    mov dword ptr [0x28034], 0x00018e00
    mov dword ptr [0x28038], 0x0008ff80
    mov dword ptr [0x2803c], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [ebp+56], 0x1f80
    ldmxcsr [ebp+56]
    cmpss xmm3, [esi-4], 1         /* only one lane, 2 < 1 is false */
    movmskps eax, xmm3
    cmp eax, 10
    jne failed
    cmpsd xmm3, [esi-8], 7
    movmskps eax, xmm3
    cmp eax, 11
    jne failed
    cmpunordps xmm3, [ebp]
    movmskps eax, xmm3
    cmp eax, 7
    jne failed
    stmxcsr [ebp+56]
    test byte ptr [ebp+56], 1
    jz failed
    inc edi
    /* The third instruction crosses into an unmapped page. Check the
     * two preceding writes at #PF and leave the old destination intact.
     * A retry must not repeat either arithmetic instruction. */
    mov [ebp+60], ebx
    mov dword ptr [0x28070], 0x0008feb0
    movss xmm0, [esi-4]            /* 1 */
    movaps xmm5, xmm0
    movmskps eax, xmm0
    addps xmm0, xmm0               /* 2 */
    mulps xmm0, xmm0               /* 4 */
load_tail:
    movups xmm5, [esi-4]
    movd eax, xmm0
    cmp eax, 0x40800000
    jne failed
    cmp dword ptr [ebp+60], 1
    jne failed
    mov dword ptr [0x51190], 0
    invlpg [esi]
    mov dword ptr [0x28070], 0x0008ff00
    movaps xmm3, [ebp]
    movhps [esi-4], xmm3           /* fault before *either* half is written */
    cmp ebx, 1
    jne failed
    cmp dword ptr [esi-4], 0x7f800001
    jne failed
    cmp dword ptr [0x66000], 0xff800000
    jne failed
    movlps xmm5, [esi-4]
    movd eax, xmm5
    cmp eax, 0x7f800001
    jne failed
    inc edi
    .byte 0x66,0x0f,0x12,0xc0      /* no register form for MOVLPD */
    .byte 0x66,0x0f,0x16,0xc0
    cmp ebx, 3
    jne failed
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    movmskps eax, xmm3
    cmp ebx, 4
    jne failed
    cmp eax, 10
    jne failed
    jmp done_halves
    .org 0x2b0
    pop edx
    test edx, edx
    jne tail_bad
    mov edx, cr2
    cmp edx, esi
    jne tail_bad
    .byte 0x81,0x3c,0x24
    .long 0x1fc00 + (load_tail - start)
    jne tail_bad
    movd edx, xmm0
    cmp edx, 0x40800000
    jne tail_bad
    movd edx, xmm5
    cmp edx, 0x3f800000
    jne tail_bad
    inc dword ptr [ebp+60]
    mov dword ptr [0x51190], 0x66003
    invlpg [esi]
    iretd
tail_bad:
    jmp failed
    .org 0x300
    pop edx
    cmp edx, 2
    jne failed
    mov edx, cr2
    cmp edx, esi
    jne failed
    cmp dword ptr [esi-4], 0x3f800000
    jne failed
    mov dword ptr [0x51190], 0x66003
    invlpg [esi]
    inc ebx
    iretd
    .org 0x350
    inc ebx
    add dword ptr [esp], 4
    iretd
    .org 0x360
    inc ebx
    stmxcsr [ebp+68]
    movaps [ebp+80], xmm4
    mov dword ptr [ebp+56], 0x1f80
    ldmxcsr [ebp+56]
    iretd
    .org 0x380
    clts
    inc ebx
    iretd
done_halves:
    /* With invalid unmasked the second operation must still trap
     * before writing any lane. The handler masks it and retries. */
    mov dword ptr [0x28098], 0x0008ff60
    mov dword ptr [0x2809c], 0x00018e00
    mov dword ptr [ebp+56], 0x1f00
    ldmxcsr [ebp+56]
    movss xmm3, [ebp]
    movaps xmm4, [ebp]
    movmskps eax, xmm3
    addps xmm3, xmm3
    mulps xmm4, xmm3
    cmp ebx, 5
    jne failed
    cmp dword ptr [ebp+68], 0x1f01
    jne failed
    cmp dword ptr [ebp+80], 0x40000000
    jne failed
    cmp dword ptr [ebp+88], 0x7f800001
    jne failed
    movd eax, xmm4
    cmp eax, 0x41000000
    jne failed
#endif
