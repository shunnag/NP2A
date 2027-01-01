/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * MOVD has an exact four-byte footprint even on a hot page. Exercise
 * distinct register banks, untouched neighbours and restart after #PF.
 * The four prefetch hints must not read the unmapped page. */
    mov dword ptr [0x50000], 0x51003
    xor ecx, ecx
    mov eax, 3
1:  mov [0x51000+ecx*4], eax
    add eax, 4096
    inc ecx
    cmp ecx, 256
    jb 1b
    mov dword ptr [0x51190], 0
    mov dword ptr [0x28070], 0x0008ff50
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x28068], 0x0008ffa0
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28038], 0x0008ffb0
    mov dword ptr [0x2803c], 0x00018e00
    mov dword ptr [0x28098], 0x0008ffc0
    mov dword ptr [0x2809c], 0x00018e00
    lidt [0x1fc6e]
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
    xor ebx, ebx
#ifdef RECIP
#include "xmm-recip.inc"
#else
    mov dword ptr [esi-8], 0x78563412
    mov dword ptr [esi-4], 0xf1234567
    mov dword ptr [0x66000], 0x1234abcd
    mov ecx, 512
2:  prefetchnta [esi]
    prefetcht0 [esi+ecx*4+128]
    prefetcht1 [esi+32]
    prefetcht2 [esi+512]
    movd xmm2, [esi-4]
    movd edx, xmm2
    cmp edx, 0xf1234567
    jne failed
    movd mm2, edx
    movq [ebp], mm2
    cmp dword ptr [ebp+4], 0
    jne failed
    movd eax, mm2
    movd xmm3, eax
    movntps [ebp+16], xmm3
    movntpd [ebp+32], xmm2
    sfence
    movd [esi-4], mm2
    movd mm3, [esi-4]
    movd [esi-4], xmm3
    movd eax, mm3
    emms
    cmp eax, edx
    jne failed
    cmp [ebp+32], edx
    jne failed
    cmp [ebp+16], edx
    jne failed
    mov edx, [ebp+20]
    or edx, [ebp+24]
    or edx, [ebp+28]
    or edx, [ebp+36]
    or edx, [ebp+40]
    or edx, [ebp+44]
    jnz failed
    dec ecx
    jnz 2b
    cmp dword ptr [esi-8], 0x78563412
    jne failed
    test ebx, ebx
    jnz failed
    inc edi
    mov dword ptr [ebp], 0x01000001
    mov dword ptr [ebp+4], 0x80000000
    mov dword ptr [ebp+8], -3
    mov dword ptr [ebp+12], 0x7fffffff
    mov dword ptr [ebp+48], 0x1f80
    ldmxcsr [ebp+48]
    cvtdq2ps xmm6, [ebp]
    cvttps2dq xmm1, xmm6
    movaps [ebp+16], xmm1
    cmp dword ptr [ebp+16], 0x01000000
    jne failed
    cmp dword ptr [ebp+20], 0x80000000
    jne failed
    cmp dword ptr [ebp+24], -3
    jne failed
    cmp dword ptr [ebp+28], 0x80000000
    jne failed
    stmxcsr [ebp+52]
    cmp dword ptr [ebp+52], 0x1fa1
    jne failed
    inc edi
word_cross:
    movd xmm2, [esi-2]
    movd eax, xmm2
    cmp eax, 0xabcdf123
    jne failed
    cmp ebx, 1
    jne failed
    inc edi
    movntps [ebp+1], xmm2
    cmp ebx, 2
    jne failed
    inc edi
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    movd xmm2, edi
    movd eax, xmm2
    cmp eax, edi
    jne failed
    cmp ebx, 3
    jne failed
    inc edi
    mov dword ptr [ebp+48], 0x1f00
    ldmxcsr [ebp+48]
    cvtps2dq xmm2, xmm6
    cmp ebx, 4
    jne failed
    cmp dword ptr [ebp+52], 0x1f01
    jne failed
    movd eax, xmm2
    cmp eax, 0x01000000
    jne failed
#endif
    jmp done_words
    .org 0x350
    pop edx
    test edx, edx
    jne failed
    mov edx, cr2
    cmp edx, esi
    jne failed
    .byte 0x81,0x3c,0x24
    .long 0x1fc00 + (word_cross - start)
    jne failed
    movd edx, xmm2
    cmp edx, 0xf1234567
    jne failed
    mov dword ptr [0x51190], 0x66003
    invlpg [esi]
    inc ebx
    iretd
    .org 0x3a0
    pop edx
    test edx, edx
    jne failed
    add dword ptr [esp], 4
    inc ebx
    iretd
    .org 0x3b0
    clts
    inc ebx
    iretd
    .org 0x3c0
    movd edx, xmm2
    lea eax, [edi-1]
    cmp edx, eax
    jne failed
    stmxcsr [ebp+52]
    mov dword ptr [ebp+48], 0x1f80
    ldmxcsr [ebp+48]
    inc ebx
    iretd
done_words:
