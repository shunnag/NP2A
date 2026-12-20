/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Byte-identity check across nodes and a store to another block
 * of the currently executing graph. Each pass is self-checking.
 */
    mov ebp, 0x34000
    mov dword ptr [ebp], 0x35000
    mov dword ptr [ebp+4], 0x11223344
    mov ebx, 0x12345678
    mov ecx, 16384
    mov dword ptr [ebp+8], 0
    /* Address of the immediate, computed without object relocations. */
    .byte 0xb8
    .long 0x1fc01 + (target - start)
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
    mov dword ptr [ebp], 0x35000
    mov dword ptr [eax], 0x69129821
    mov dword ptr [ebp+4], 0x69129821
    mov ecx, 8192
    jmp entry
completed:
    cmp edx, 0x69129821
    jne failed
