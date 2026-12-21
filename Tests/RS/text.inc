/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Text search: implicit and explicit lengths, register and memory
 * operands, XMM0 aliasing, output flags and ECX. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40ff7
    pxor xmm4, xmm4
    movdqu [ebp], xmm4
    mov dword ptr [ebp], 0x7a61617a
    mov byte ptr [ebp+4], 0x61
    movdqu xmm1, [ebp]
    mov eax, 0x61
    movd xmm3, eax
    mov eax, 1
    mov edx, 5
    inc edi
    pcmpestri xmm3, xmm1, 0x40
    pushfd
    pop esi
    cmp ecx, 4
    jne failed
    inc edi
    and esi, 0x8d5
    cmp esi, 0xc1
    jne failed
    inc edi
    pcmpeqd xmm0, xmm0
    pcmpistrm xmm3, [ebp], 0
    movdqu [ebp+32], xmm0
    cmp dword ptr [ebp+32], 0x16
    jne failed
    mov esi, [ebp+36]
    or esi, [ebp+40]
    or esi, [ebp+44]
    jnz failed
    cmp ecx, 4
    jne failed
    movd esi, xmm3
    cmp esi, 0x61
    jne failed
    inc edi
    movdqa xmm0, xmm1
    mov eax, -1
    mov edx, -5
    pcmpestrm xmm3, xmm0, 0x70
    jo 1f
    jmp failed
1:  /* The baseline's PMOVMSKB needs a separate fix. Check every
     * output byte directly, including the low bits of each lane. */
    movdqu [ebp+32], xmm0
    cmp dword ptr [ebp+32], 0xff0000ff
    jne failed
    mov ebx, [ebp+36]
    or ebx, [ebp+40]
    or ebx, [ebp+44]
    jne failed
    inc edi
    movdqa xmm0, xmm3
    pcmpistrm xmm0, xmm1, 0x4c
    movdqu [ebp+32], xmm0
    cmp dword ptr [ebp+32], 0x00ffff00
    jne failed
    cmp dword ptr [ebp+36], 0xff
    jne failed
    mov ebx, [ebp+40]
    or ebx, [ebp+44]
    jne failed
    inc edi
    pcmpistri xmm3, xmm3, 0x18
    jc failed
    jo failed
    cmp ecx, 16
    jne failed
    inc edi
    mov dword ptr [ebp+32], 0x0001ffff
    movd xmm5, dword ptr [ebp+32]
    mov eax, 2
    mov edx, 0x80000000
    pcmpestrm xmm5, xmm4, 0x47
    jz failed
    jno failed
    movdqu [ebp+32], xmm0
    mov ebx, [ebp+32]
    and ebx, [ebp+36]
    and ebx, [ebp+40]
    and ebx, [ebp+44]
    cmp ebx, -1
    jne failed
    inc edi
    pcmpestri xmm5, xmm4, 0x05
    jc failed
    cmp ecx, 8
    jne failed
    cmp eax, 2
    jne failed
    cmp edx, 0x80000000
    jne failed
