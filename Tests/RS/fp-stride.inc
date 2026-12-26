/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Aligned XMM arithmetic and stores in both directions. Fault on entry
 * to a hot trace, and on the second lap when the stride is only eight. */
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov dword ptr [0x40000], 0x1f80
    ldmxcsr [0x40000]
    push edi
    mov edi, 0x40e00
    mov ecx, 256
    mov eax, 0x3f800000
    rep stosd
    pop edi
    xor ebx, ebx
    mov esi, 0x40e00
    mov ecx, 64
    pxor xmm0, xmm0
    call forward
    cmp esi, 0x41200
    jne failed
    cmp dword ptr [esi-4], 0x42800000  /* 64 */
    jne failed
    inc edi
    sub esi, 16
    mov ecx, 64
    pxor xmm0, xmm0
1:  addps xmm0, [esi]
    sub esi, 16
    dec ecx
    jnz 1b
    movd eax, xmm0
    cmp eax, 0x45020000               /* 64 * 65 / 2 */
    jne failed
    test ebx, ebx
    jnz failed
    inc edi
    /* First address must still be checked on the compiled +16 path. */
    mov esi, 0x40e08
    mov ecx, 1
    pxor xmm0, xmm0
    xor ebp, ebp
    .byte 0xba
    .long 0x1fc00 + (forward - start)
    call forward
    cmp ebx, 1
    jne failed
    movd eax, xmm0
    cmp eax, 0x3f800000
    jne failed
    inc edi
    /* Warm the exact same ADDPS without ever reaching its second lap. */
    mov ebp, 32
2:  mov esi, 0x40e00
    mov ecx, 1
    pxor xmm0, xmm0
    call half_stride
    dec ebp
    jnz 2b
    mov ebp, 0x3f800000
    .byte 0xba
    .long 0x1fc00 + (half_stride - start)
    mov esi, 0x40e00
    mov ecx, 2
    pxor xmm0, xmm0
    call half_stride
    cmp ebx, 2
    jne failed
    movd eax, xmm0
    cmp eax, 0x40000000
    jne failed
    stmxcsr [0x40000]
    cmp dword ptr [0x40000], 0x1f80
    jne failed
    jmp stride_done
forward:
    addps xmm0, [esi]
    movaps [esi], xmm0
    add esi, 16
    dec ecx
    jnz forward
    ret
half_stride:
    addps xmm0, [esi]
    add esi, 8
    dec ecx
    jnz half_stride
    ret
    .org 0x300
    pop eax
    test eax, eax
    jnz failed
    cmp [esp], edx
    jne failed
    cmp ecx, 1
    jne failed
    cmp esi, 0x40e08
    jne failed
    movd eax, xmm0
    cmp eax, ebp
    jne failed
    sub esi, 8                       /* retry exactly the faulting lap */
    inc ebx
    iretd
stride_done:
