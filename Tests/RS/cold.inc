/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(COLDREGIONS)
    /* No data segment and no stack access since loading SS. */
    xor eax, eax
    mov ds, ax
    mov ecx, 32768
1:  add eax, ecx
    jmp 2f
2:  sub ecx, 1
    jnz 1b
    mov bx, 16
    mov ds, bx
    cmp eax, 536887296
    jne failed
#elif defined(STACKREGIONS)
    /* SS-only loads and stores can run even with an invalid DS. */
    mov ebp, 0x35000
    mov dword ptr [ebp], 0
    xor eax, eax
    mov ds, ax
    mov ecx, 8192
1:  add [ebp], ecx
    jmp 2f
2:  sub ecx, 1
    jnz 1b
    mov ax, 16
    mov ds, ax
    cmp dword ptr [ebp], 33558528
    jne failed
#elif defined(READREGIONS)
    /* Leave SS cold and reload a read-only DS. A region should run
       on the reads, but must never let them authorize a store. */
    lidt [0x1fc6e]
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    mov esi, 0x35000
    mov dword ptr [esi], 7
    mov dword ptr [esi+4], 0
    mov byte ptr [0x1fc65], 0x90
    mov ax, 16
    mov ds, ax
    mov ecx, 8192
    xor edx, edx
1:  add edx, [esi]
    jmp 2f
2:  sub ecx, 1
    jnz 1b
store:
    mov [esi], edx
    cmp dword ptr [esi+4], 1
    jne failed
    cmp dword ptr [esi], 57344
    jne failed
#else
    /* Warm a graph whose first node needs no memory but whose
       successor uses DS. Invalidate DS only, keep CS, SS and all the
       instruction bytes. The second invocation must fault exactly
       once. Both the linked and direct-branch paths are exercised. */
    push edi
    pop edi
    lidt [0x1fc6e]
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    mov esi, 0x35000
    mov dword ptr [esi], 3
    mov dword ptr [esi+4], 0
    xor ebx, ebx
    xor edx, edx
    xor eax, eax
    mov ecx, 8192
1:  inc edx
    jmp load
load:
    add eax, [esi]
    sub ecx, 1
    jnz 1b
    test ebx, ebx
    jnz 2f
    inc ebx
    xor ecx, ecx
    mov ds, cx
    mov ecx, 8192
    jmp 1b
2:  cmp dword ptr [esi+4], 1
    jne failed
    cmp eax, 49152
    jne failed
    cmp edx, 16384
    jne failed
#endif
