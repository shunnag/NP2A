/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Byte-identity check across nodes and a store to another block
 * of the currently executing graph. Each pass is self-checking.
 */
#if defined(PGREGIONS)
    /* Map the same physical pages through two directory entries. */
    cld
    push edi
    mov edi, 0x41000
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov ecx, 1024
    mov eax, 7
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x41000], 0x42007
    mov dword ptr [0x41004], 0x42007
    mov eax, 0x41000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    jmp 2f
2:  pop edi
#endif
    mov ebp, 0x34000
    mov dword ptr [ebp], 0x35000
    mov dword ptr [ebp+4], 0x11223344
    mov ebx, 0x12345678
    mov ecx, 16384
    mov dword ptr [ebp+8], 0
    /* Address of the immediate, computed without object relocations. */
    .byte 0xb8
    .long 0x1fc01 + (target - start)
#if defined(PGREGIONS)
    add eax, 0x400000  /* data virtual address differs from fetch */
#endif
    mov [ebp+12], eax
entry:
    mov esi, [ebp]
    test ecx, 1
    jz even
    mov [esi], ebx
    jmp target
even:
    mov [esi], ebx
    mov eax, [esi]
    cmp eax, ebx
    jne failed
target:
    mov edx, 0x11223344
    cmp edx, [ebp+4]
    jne failed
    dec ecx
    jnz entry
    inc edi
    mov eax, [ebp+12]
    inc dword ptr [ebp+8]
    cmp dword ptr [ebp+8], 2
    je outside
    ja completed
    /* The very first store on the taken path changes the target's
       immediate. Fetch its new value during the same iteration. */
    mov [ebp], eax
    mov [ebp+4], ebx
    mov ecx, 8192
    jmp entry
outside:
    /* Change only the tail, leaving all bytes at entry untouched. */
#if defined(PGREGIONS)
    /* A warm page has changed backing. The next batch must translate
       afresh and must neither overwrite nor cache the old target. */
    mov dword ptr [0x36000], 0
    mov dword ptr [0x42000 + 0x35*4], 0x36007
    invlpg [0x35000]
    mov ebx, 0x578091ab
#endif
    mov dword ptr [ebp], 0x35000
    mov dword ptr [eax], 0x69129821
    mov dword ptr [ebp+4], 0x69129821
    mov ecx, 8192
    jmp entry
completed:
    cmp edx, 0x69129821
    jne failed
#if defined(PGREGIONS)
    inc edi
    cmp dword ptr [0x36000], 0x578091ab
    jne failed
    mov dword ptr [0x42000 + 0x35*4], 0x35007
    invlpg [0x35000]
    cmp dword ptr [0x35000], 0x12345678
    jne failed
#endif
