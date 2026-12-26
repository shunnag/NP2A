/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * SSE status and task state, independent x87 rounding, packed pre/post
 * exception priority, precise restart with the original destination. */
    mov dword ptr [0x28098], 0x0008ff80
    mov dword ptr [0x2809c], 0x00018e00
    mov dword ptr [0x28030], 0x0008ff90
    mov dword ptr [0x28034], 0x00018e00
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
    fninit
    mov word ptr [ebp+4], 0x77f
    fldcw [ebp+4]                  /* toward negative infinity */
    control 0x5f80                 /* toward positive infinity */
    pcmpeqd xmm0, xmm0
    mov dword ptr [ebp+13], 0x3f800000
    movss xmm0, [ebp+13]
    mov dword ptr [ebp+13], 0x33000000
    addss xmm0, [ebp+13]
    check xmm0, 0x3f800001, 0x5fa0
    movups [ebp+9], xmm0
    mov eax, [ebp+13]
    or eax, [ebp+17]
    or eax, [ebp+21]
    jne failed
    mov dword ptr [ebp+8], 0x3fc00000
    fld dword ptr [ebp+8]
    fistp dword ptr [ebp+8]
    cmp dword ptr [ebp+8], 1
    jne failed
    inc edi
    control 0x1fc0
    mov eax, 0x80000001
    movd xmm1, eax
    mulss xmm1, xmm0
    check xmm1, 0x80000000, 0x1fc0
    control 0x9f80
    mov eax, 0x00800000
    movd xmm2, eax
    mov dword ptr [ebp+13], 0x3f000000
    mulss xmm2, [ebp+13]
    check xmm2, 0, 0x9fb0
    control 0x1f80
    mov eax, 0x7fc01234
    movd xmm3, eax
    mov dword ptr [ebp+13], 0x7f800001
    addss xmm3, [ebp+13]
    check xmm3, 0x7fc01234, 0x1f81
    minss xmm3, [ebp+13]
    check xmm3, 0x7f800001, 0x1f81
    control 0x1f80
    mov eax, 0x80000000
    movd xmm1, eax
    pxor xmm2, xmm2
    maxss xmm2, xmm1
    check xmm2, 0x80000000, 0x1f80
    /* First lane 1/0, second lane 1/3, remaining lanes 0/0. Only
       pre-computation flags before restart. The handler masks #Z. */
    mov dword ptr [ebp+16], 0x3f800000
    mov dword ptr [ebp+20], 0x3f800000
    movq xmm4, [ebp+16]
    mov dword ptr [ebp+16], 0
    mov dword ptr [ebp+20], 0x40400000
    movq xmm5, [ebp+16]
    xor ebx, ebx
    control 0x1d80
    divps xmm4, xmm5
    cmp ebx, 1
    jne failed
    cmp dword ptr [ebp+32], 0x1d85
    jne failed
    cmp dword ptr [ebp+36], 0x3f800000
    jne failed
    check xmm4, 0x7f800000, 0x1fa5
    /* Unmasked #I without OSXMMEXCPT should route to #UD. */
    mov eax, cr4
    and eax, ~0x400
    mov cr4, eax
    control 0x1f00
    pxor xmm0, xmm0
    divss xmm0, xmm0
    cmp ebx, 9
    jne failed
    check xmm0, 0xffc00000, 0x1f81
    jmp fp_end
    .org 0x380
    inc ebx
    jmp fp_retry
    .org 0x390
    add ebx, 8
fp_retry:
    stmxcsr [ebp+32]
    movd [ebp+36], xmm4
    mov dword ptr [ebp], 0x1f80
    ldmxcsr [ebp]
    iretd
fp_end:
