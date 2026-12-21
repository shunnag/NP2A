/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A missing final byte even with EAX = EDX = 0. The faulting instruction
 * must not write XMM0 or flags, and must observe the new page on retry. */
    mov dword ptr [0x28030], 0x0008ff00
    mov dword ptr [0x28034], 0x00018e00
    mov dword ptr [0x28038], 0x0008ff20
    mov dword ptr [0x2803c], 0x00018e00
    mov dword ptr [0x28070], 0x0008ff40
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
    mov dword ptr [0x51104], 0
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    xor esi, esi
    mov eax, cr4
    and eax, ~0x200
    mov cr4, eax
    pcmpistri xmm3, xmm3, 0
    cmp esi, 1
    jne failed
    inc edi
    or eax, 0x600
    mov cr4, eax
    pcmpeqd xmm0, xmm0
    mov ebp, 0x40ff1
    movdqu [ebp-1], xmm0
    mov byte ptr [0x63000], 0x61
    mov eax, 0x61
    movd xmm3, eax
    mov ecx, 0x12345678
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    xor eax, eax
    xor edx, edx
    stc
compare:
    pcmpestrm xmm3, [ebp], 0
    jc failed
    jno 1f
    jmp failed
1:  jnz failed
    jns failed
    cmp esi, 3
    jne failed
    cmp ecx, 0x12345678
    jne failed
    pmovmskb ebx, xmm0
    test ebx, ebx
    jnz failed
    inc edi
    pcmpistri xmm3, [ebp], 0
    jnc failed
    jz failed
    cmp ecx, 15
    jne failed
    jmp text_ok

    .org 0x300
    inc esi
    add dword ptr [esp], 6
    iretd
    .org 0x320
    inc esi
    clts
    iretd
    .org 0x340
    cmp esi, 2
    jne failed
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 4
    .long 0x1fc00 + (compare - start)
    jne failed
    mov ebx, [esp+12]
    and ebx, 0x8d5
    cmp ebx, 0x45
    jne failed
    pmovmskb ebx, xmm0
    cmp ebx, 0xffff
    jne failed
    mov ebx, cr2
    cmp ebx, 0x41000
    jne failed
    mov dword ptr [0x51104], 0x63003
    invlpg [ebx]
    inc esi
    add esp, 4
    iretd
text_ok:
