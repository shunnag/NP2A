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

    /* Repeated same-base accesses are safe together until their
       span straddles a revoked page. On the last pass the first
       ADD must retire exactly once. Its carry survives #PF. */
    inc edi
    lidt [0x1fc6e]
    mov dword ptr [0x28070], 0x0008ff60
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x37040], 0
    mov dword ptr [0x37044], 2
    mov dword ptr [0x37048], 0
    mov dword ptr [ebp+16], 0x37040
    mov dword ptr [ebp+20], 0
    mov ecx, 16384
    xor ebx, ebx
    jmp local_load
local_next:
    mov dword ptr [0x37ffc], -1
    mov dword ptr [0x39000], 3
    mov dword ptr [0x39004], 5
    mov dword ptr [0x42000 + 0x38*4], 0
    invlpg [0x38000]
    mov dword ptr [ebp+16], 0x37ffc
    mov ecx, 1
    inc ebx
local_load:
    mov esi, [ebp+16]
    add dword ptr [esi], 1
local_fault:
    mov eax, [esi+4]
    adc [esi+8], eax
    jmp local_tail
local_tail:
    dec ecx
    jnz local_load
    test ebx, ebx
    jz local_next
    cmp dword ptr [0x37040], 16384
    jne failed
    cmp dword ptr [0x37048], 32768
    jne failed
    cmp dword ptr [0x37ffc], 0
    jne failed
    cmp dword ptr [0x39004], 9
    jne failed
    cmp dword ptr [ebp+20], 1
    jne failed
    jmp local_done
    .org 0x360
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 4
    .long 0x1fc00 + (local_fault - start)
    jne failed
    test byte ptr [esp+12], 1
    jz failed
    mov edx, cr2
    cmp edx, 0x38000
    jne failed
    cmp dword ptr [0x37ffc], 0
    jne failed
    inc dword ptr [ebp+20]
    mov dword ptr [0x42000 + 0x38*4], 0x39003
    invlpg [0x38000]
    add esp, 4
    iretd
local_done:
#endif
