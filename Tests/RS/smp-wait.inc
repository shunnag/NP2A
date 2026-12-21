/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The PC-98 timer interrupts both a timestamp delay crossing 2^32 and
 * a release/acquire handoff. Sample the interrupted IP, flags and GPRs.
 */
    mov edi, 0xbad00014
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x20082
    imul eax, esi, 17
    add eax, 4111
    mov [0xfee00380], eax
    push 0x12345678
    sti
    mov ecx, 0x10
    mov edx, 0x9876
    mov eax, 0xfffe0000
    wrmsr
    rdtsc
    mov ecx, eax
    mov ebx, 394947
1:  rdtsc
    sub eax, ecx
    cmp eax, ebx
    jb 1b
    cmp edx, 0x9877
    jne bad
    mov [0x26400+esi*4], eax
    lock inc dword ptr [0x26008]
    test esi, esi
    jnz wait_for_release
1:  cmp [0x26008], ebp
    jne 1b
    mov ecx, 60017
2:  loop 2b
    mov dword ptr [0x26004], 0x76543210
wait_for_release:
    lock add dword ptr [esp], 0
    mov eax, [0x26004]
    test eax, eax
    jz wait_for_release
    jc bad
    cmp eax, 0x76543210
    jne bad
    /* A load which changes its own address is not a repeated wait. */
    lea eax, [0x26500+esi*4]
    mov [eax], esp
    pop ebx
    cmp ebx, 0x12345678
    jne bad
    push 0
1:  lock or dword ptr [esp], 0
    mov eax, [eax]
    test eax, eax
    jnz 1b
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
bad:
    mov [0x26000], edi
    jmp park
    .org 0x3d0
timer:
    inc dword ptr [0x26100+esi*4]
    push eax
    mov eax, [esp+4]
    add eax, [esp+12]
    xor eax, edx
    add [0x26200+esi*4], eax
    pop eax
    xor [0x26300+esi*4], eax
    mov dword ptr [0xfee000b0], 0
    iretd
