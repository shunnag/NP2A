/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Acquire, hold and release the same lock with each x86 operand size.
 * The timer observes the exact instruction and the same state as the
 * single-instruction path, even when delivery interrupts an acquire. */
    mov edi, 0xbad00011
    mov edx, 0x26024
    lock inc dword ptr [0x26008]
1:  cmp [0x26008], ebp
    jne 1b
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x20082
    imul eax, esi, 23
    add eax, 3881
    mov [0xfee00380], eax
    sti
    mov ecx, 32
again:
    mov eax, 0x76543210
1:  mov ah, 0x81
    lock xchg byte ptr [edx], ah
    test ah, ah
    jnz 1b
    jc bad
    cmp eax, 0x76540010
    jne bad
    call critical
    mov byte ptr [edx], 0
2:  mov ax, 0x81
    lock xchg word ptr [edx], ax
    test ax, ax
    jnz 2b
    jc bad
    cmp eax, 0x76540000
    jne bad
    call critical
    mov word ptr [edx], 0
3:  mov eax, 0x81
    lock xchg [edx], eax
    test eax, eax
    jnz 3b
    jc bad
    or eax, eax
    jnz bad
    call critical
    mov [edx], eax
    sub ecx, 1
    jnz again
    cli
    mov dword ptr [0xfee00380], 0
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

critical:
    mov ebx, [0x26004]
    push ecx
    mov ecx, 201
1:  loop 1b
    pop ecx
    cmp [0x26004], ebx
    jne bad
    inc dword ptr [0x26004]
    ret
bad:
    mov [0x26000], edi
    jmp park
    .org 0x3d0
timer:
    inc dword ptr [0x26100+esi*4]
    push eax
    mov eax, [esp+4]
    add [0x26200+esi*4], eax
    pop eax
    xor [0x26300+esi*4], eax
    mov dword ptr [0xfee000b0], 0
    iretd
