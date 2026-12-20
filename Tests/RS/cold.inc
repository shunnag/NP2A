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
