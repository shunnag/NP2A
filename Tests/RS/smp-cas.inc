/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A shared pair is always (count, -count), including the value returned
 * on a miss. Mix 64-bit and 32-bit compare-exchange ticket dispensers. */
    mov edi, 0xbad00013
    lock inc dword ptr [0x26008]
1:  cmp [0x26008], ebp
    jne 1b
    push 16384
again:
    xor eax, eax
    xor edx, edx
retry64:
    lea ebx, [eax+1]
    lea ecx, [edx-1]
    lock cmpxchg8b [0x26010]
    je success
    lea ebx, [edx+eax]
    or ebx, ebx
    jne bad
    jmp retry64
success:
    add [0x26100+esi*4], eax
    xor eax, eax
retry32:
    lea ecx, [eax+1]
    lock cmpxchg [0x26004], ecx
    jne retry32
    sub [0x26100+esi*4], eax
    dec dword ptr [esp]
    jnz again
    add esp, 4
    lock inc dword ptr [0x2600c]
    test esi, esi
    jnz park
1:  cmp [0x2600c], ebp
    jne 1b
    mov eax, ebp
    shl eax, 14
    cmp [0x26004], eax
    jne bad
    cmp [0x26010], eax
    jne bad
    neg eax
    cmp [0x26014], eax
    jne bad
    mov dword ptr [0x26000], 0x52539821
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
