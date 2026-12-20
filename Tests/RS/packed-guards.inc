/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The same loop executes with and without OSFXSR. The translation must
 * re-check the control registers and each effective address on entry. */
    mov dword ptr [0x28030], 0x0008ff00
    mov dword ptr [0x28034], 0x00018e00
    mov dword ptr [0x28068], 0x0008ff20
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28038], 0x0008ff40
    mov dword ptr [0x2803c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    xor ebx, ebx
    xor ebp, ebp
    xor edx, edx
    pxor xmm1, xmm1
    pcmpeqd xmm2, xmm2
    mov ecx, 4096
    call packed_loop
    movd esi, xmm1
    cmp esi, -4096
    jne failed
    and eax, ~0x200
    mov cr4, eax
    mov ecx, 5
    call packed_loop
    cmp ebx, 5
    jne failed
    or eax, 0x200
    mov cr4, eax
    movd esi, xmm1
    cmp esi, -4096
    jne failed
    inc edi
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    mov ecx, 1
    call packed_loop
    cmp edx, 1
    jne failed
    movd esi, xmm1
    cmp esi, -4097
    jne failed
    inc edi
    movdqu [0x40ff9], xmm2
    movdqu xmm0, [0x40ff9]
    movd esi, xmm0
    cmp esi, -1
    jne failed
    movdqa xmm0, [0x40ff9]
    movdqa [0x40ff9], xmm1
    paddd xmm0, [0x40ff9]
    cmp ebp, 3
    jne failed
    cmp dword ptr [0x40ff9], -1
    jne failed
    inc edi
    mov ecx, 4096
    mov esi, 0x40000
    xor edx, edx
    movdqa [esi], xmm2
    call aligned_loop
    mov edx, 1
    mov ecx, 8
    call aligned_loop
    cmp ebp, 10
    jne failed
    cmp esi, 0x40008
    jne failed
    jmp packed_ok
packed_loop:
    paddd xmm1, xmm2
    dec ecx
    jnz packed_loop
    ret
aligned_loop:
    movdqa xmm0, [esi]
    add esi, edx
    dec ecx
    jnz aligned_loop
    ret
    .org 0x300
    inc ebx
    add dword ptr [esp], 4
    iretd
    .org 0x320
    pop eax
    test eax, eax
    jne failed
    inc ebp
    cmp ebp, 3
    ja 1f
    add dword ptr [esp], 4
1:  add dword ptr [esp], 4
    iretd
    .org 0x340
    clts
    inc edx
    iretd
packed_ok:
