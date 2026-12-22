/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The image crosses a 4 KiB boundary. The second page is first
 * present, then missing, then mapped to a non-adjacent physical page. */
    mov dword ptr [0x28070], 0x0008ff80
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x50000], 0x51003
    xor ecx, ecx
    mov eax, 3
1:  mov [0x51000+ecx*4], eax
    add eax, 4096
    inc ecx
    cmp ecx, 256
    jb 1b
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    /* A 32-bit selector PUSH/POP only accesses the first two bytes
       of each slot. Leave the second page deliberately non-present. */
    mov dword ptr [0x51190], 0
    invlpg [0x64000]
    mov esp, 0x64002
    mov ebx, 0x404
    .byte 0x1e  /* push ds */
    cmp esp, 0x63ffe
    jne failed
    .byte 0x0f, 0xa1 /* pop fs */
    mov ax, fs
    cmp ax, 16
    jne failed
    cmp esp, 0x64002
    jne failed
    mov esp, 0x70000
    mov dword ptr [0x51190], 0x64003
    invlpg [0x64000]
    fninit
    fld1
    pcmpeqd xmm0, xmm0
    pcmpeqd xmm7, xmm7
    fxsave [0x40f00]
    cmp dword ptr [0x41010], -1
    jne failed
    mov dword ptr [0x51104], 0
    invlpg [0x41000]
    xor ebp, ebp
    xor ebx, ebx
    fninit
    pxor xmm0, xmm0
    pxor xmm7, xmm7
    inc edi
    fxrstor [0x40f00]
    cmp ebp, 1
    jne failed
    movd eax, xmm0
    test eax, eax
    jne failed
    fnstsw ax
    test ax, ax
    jne failed
    inc edi
    mov ebx, 2
    fxsave [0x40f00]
    cmp ebp, 2
    jne failed
    cmp byte ptr [0x40f04], 0x80
    jne failed
    cmp dword ptr [0x40fa0], -1
    jne failed
    inc edi
    xor ebx, ebx
    clflush [0x41000]
    cmp ebp, 3
    jne failed
    inc edi
    mov dword ptr [0x51104], 0x60003
    invlpg [0x41000]
    mov dword ptr [0x60010], 0x12345678
    clflush [0x41000]
    fxrstor [0x40f00]
    movd eax, xmm7
    cmp eax, 0x12345678
    jne failed
    movd eax, xmm0
    cmp eax, -1
    jne failed
    fistp dword ptr [0x42000]
    cmp dword ptr [0x42000], 1
    jne failed
    pcmpeqd xmm7, xmm7
    fxsave [0x40f00]
    cmp dword ptr [0x60010], -1
    jne failed
    cmp ebp, 3
    jne failed
    test dword ptr [0x51104], 0x40
    jz failed
    jmp fx_pages_ok
    .org 0x380
    mov edx, cr2
    cmp edx, 0x41000
    jne failed
    pop edx
    cmp edx, ebx
    jne failed
    inc ebp
    add dword ptr [esp], 7
    iretd
fx_pages_ok:
