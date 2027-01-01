/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Range exceptions with an exact or inexact significand. Last case
 * delivers #XM twice for the same DIVPS, without committing a lane. */
    mov dword ptr [0x28098], 0x0008ff80
    mov dword ptr [0x2809c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
    mov esi, 0x1ff00
    xor ebx, ebx
.macro fault a, b, csr, expected
    mov dword ptr [ebp], \csr
    ldmxcsr [ebp]
    mov eax, \a
    movd xmm0, eax
    mov eax, \b
    movd xmm1, eax
    mulss xmm0, xmm1
    cmp ebx, 1
    jne failed
    cmp dword ptr [ebp+16], \expected
    jne failed
    cmp dword ptr [ebp+32], \a
    jne failed
    xor ebx, ebx
    inc edi
.endm
    fault 0x7f000000, 0x40000000, 0x1b80, 0x1b88
    fault 0x7f000001, 0x40000001, 0x1b80, 0x1ba8
    fault 0x00800000, 0x00800000, 0x1780, 0x1790
    fault 0x00800001, 0x00800001, 0x1780, 0x17b0
    movaps xmm0, [esi]
    xor eax, eax
    mov [ebp], eax
    ldmxcsr [ebp]
    divps xmm0, [esi+16]
    cmp ebx, 2
    jne failed
    cmp dword ptr [ebp+16], 5
    jne failed
    cmp dword ptr [ebp+20], 0x2a5
    jne failed
    movd eax, xmm0
    cmp eax, 0x3eaaaaab
    jne failed
    cmp dword ptr [ebp+32], 0x3f800000
    jne failed
    cmp dword ptr [ebp+36], 0x3f800000
    jne failed
    jmp trap_end
    .org 0x300
    .long 0x3f800000, 0x3f800000, 0, 0x3f800000
    .long 0x40400000, 0,          0, 0x3f800000
    .org 0x380
    cmp ebx, 2
    jae failed
    stmxcsr [ebp+16+ebx*4]
    movd [ebp+32+ebx*4], xmm0
    mov eax, [ebp+16+ebx*4]
    mov edx, eax
    and edx, 0x3f
    shl edx, 7
    or eax, edx
    mov [ebp], eax
    ldmxcsr [ebp]
    inc ebx
    iretd
trap_end:
