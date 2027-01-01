/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Give every CPU a different instruction breakpoint in the same stream.
 * Each CPU keeps its own TF, remaining count, index and interrupt stack
 * live across many switches. The handler clears TF only on the last STOS.
 */
    test esi, esi
    jnz 1f
    mov dword ptr [0x28008], 0x0008ff00
    mov dword ptr [0x2800c], 0x00018e00
1:  .byte 0x8d, 0x86              /* lea eax, [esi + slots] */
    .long 0x1fc00 + (slots - start)
    mov dr0, eax
    xor ecx, ecx
    mov ebx, 0x401
    mov dr7, ebx
    lock inc dword ptr [0x26008]
1:  cmp [0x26008], ebp
    jne 1b
slots:
    .rept 8
    nop
    .endr
    mov [0x26120+esi*4], ecx
    cmp ecx, 1
    jne bad
    xor ebx, ebx
    mov dr7, ebx
    mov dr6, ebx
    mov edi, esi
    shl edi, 12
    add edi, 0x40000
    lea ecx, [esi+512]
    mov edx, ecx
    lea eax, [esi+0x98210000]
    push 0x102
    popfd
trace_rep:
    rep stosd
trace_done:
    test ecx, ecx
    jnz bad
    cmp [0x26100+esi*4], edx
    jne bad
    lock inc dword ptr [0x2600c]
    test esi, esi
    jnz park
1:  cmp [0x2600c], ebp
    jne 1b
    mov dword ptr [0x26000], 0x52539821
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26024], esi
    mov dword ptr [0x26000], 0xbad00014
    jmp park
    .org 0x300
trace_trap:
    mov ebx, dr6
    test ebx, 0x4000
    jz trace_code
    test dword ptr [esp+8], 0x100
    jz bad
    inc dword ptr [0x26100+esi*4]
    mov ebx, [0x26100+esi*4]
    add ebx, ecx
    cmp ebx, edx
    jne bad
    test ecx, ecx
    jz 1f
    .byte 0x81, 0x3c, 0x24
    .long 0x1fc00 + (trace_rep - start)
    jne bad
    iretd
1:  .byte 0x81, 0x3c, 0x24
    .long 0x1fc00 + (trace_done - start)
    jne bad
    and dword ptr [esp+8], -257
    iretd
trace_code:
    and ebx, 0xe00f
    cmp ebx, 1
    jne bad
    cmp [esp], eax
    jne bad
    test dword ptr [esp+8], 0x10100
    jnz bad
    inc ecx
    or dword ptr [esp+8], 0x10000
    iretd
