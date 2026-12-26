/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Paged idle loops, interruptible after STI/NOP. Each local timer
 * records its TSC and disturbs a shared input, a call target and the
 * return slot. Compare all RAM, not just the final completion mask. */
    mov edi, esi
    shl edi, 12
    add edi, 0x38000
    mov edx, edi
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [edx], 0x83
    mov dword ptr [edx+0xfec], 0xfec00083
    mov cr3, edx
    mov eax, cr4
    or eax, 16
    mov cr4, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov ebx, 0x26000
    mov dword ptr [ebx+4], 0x1ff80
    mov dword ptr [ebx+8], 0
    lock inc dword ptr [ebx+12]
1:  cmp [ebx+12], ebp
    jne 1b
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x82
    imul eax, esi, 132049
    add eax, 870011
    mov [0xfee00380], eax
    lea edi, [ebx+0x100+esi*4]
    mov dword ptr [edi], 0
again:
    lea ecx, [ebx+4]
    call dword ptr [ecx]
    pause
    sti
#if defined(MP_IDLE_HALT)
    /* Arm the same local timers, but park instead of polling. */
    hlt
#else
    nop
    nop
#endif
    cli
    cmp dword ptr [edi], 0
    je again
    lock inc dword ptr [ebx+16]
    test esi, esi
    jnz park
2:  cmp [ebx+16], ebp
    jne 2b
    cmp [ebx+8], ebp
    jne bad
    mov dword ptr [ebx], 0x52539821
park:
    cli
    hlt
    jmp park
bad:
    mov dword ptr [0x26000], 0xbad00017
    jmp park

    .org 0x380
    mov edx, [ebx+8]
    ret
    .org 0x390
    mov edx, [ebx+8]
    cmp edx, [ebx+8]
    ret
    .org 0x3d0
timer:
    rdtsc
    mov [edi], eax
    lock inc dword ptr [ebx+8]
    xor dword ptr [ebx+4], 0x10
    mov dword ptr [0xfee000b0], 0
    iretd
