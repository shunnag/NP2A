/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * All CPUs use the same linear addresses and instruction pointer.
 * The page directories, translated instructions and data differ.
 */
    mov ecx, ebp
    mov ebx, 1
    shl ebx, cl
    dec ebx
    mov ebp, esi
    shl ebp, 13
    add ebp, 0x38000
    mov edi, ebp
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov eax, edi
    or eax, 3
    mov [ebp], eax
    mov ecx, 1024
    mov eax, 3
1:  stosd
    add eax, 4096
    loop 1b
    mov eax, esi
    shl eax, 12
    add eax, 0x50000
    mov [eax], esi
    mov dword ptr [eax+4], 0
    mov dword ptr [eax+8], 0
    mov [eax+0x8000], esi
    mov dword ptr [eax+0x8004], 0
    mov dword ptr [eax+0x8008], 0
    or eax, 3
    mov [ebp+0x1240], eax
    add eax, 0x10000
    mov [ebp+0x1244], eax
    /* mov eax, CPU ID; inc dword ptr [0x90004]; ret */
    sub eax, 3
    mov byte ptr [eax], 0xb8
    mov [eax+1], esi
    mov dword ptr [eax+5], 0x000405ff
    mov dword ptr [eax+9], 0x00c30009
    mov dword ptr [0x28070], 0x0008ffb0
    mov dword ptr [0x28074], 0x00018e00
    mov cr3, ebp
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov edi, 0xbad00006
    lock bts dword ptr [0x26008], esi
1:  cmp [0x26008], ebx
    jne 1b
    mov ecx, 16384
    mov edx, 0x91000
body:
    call edx
    cmp eax, esi
    jne bad
    cmp [0x90000], esi
    jne bad
    cmp ecx, 8193
    jne 2f
    cmp dword ptr [0x90004], 8192
    jne bad
    lock bts dword ptr [0x2600c], esi
    add dword ptr [ebp+0x1240], 0x8000
    and dword ptr [ebp+0x1240], -3
    invlpg [0x90000]
    /* One write-protection #PF per CPU. Handler restores RW. */
    mov dword ptr [0x90008], 0x12345678
2:  loop body
    cmp dword ptr [0x90004], 8192
    jne bad
    cmp dword ptr [0x90008], 0x12345678
    jne bad
    mov eax, cr3
    cmp eax, ebp
    jne bad
    lock bts dword ptr [0x26010], esi
    test esi, esi
    jnz park
1:  cmp [0x26010], ebx
    jne 1b
    cmp [0x2600c], ebx
    jne bad
    cmp [0x26014], ebx
    jne bad
    mov dword ptr [0x26000], 0x52539821
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    mov [0x26024], esi
    jmp park
    .org 0x3b0
pf:
    mov eax, cr2
    cmp eax, 0x90008
    jne bad
    cmp dword ptr [esp], 3
    jne bad
    lock bts dword ptr [0x26014], esi
    jc bad
    or dword ptr [ebp+0x1240], 2
    invlpg [0x90000]
    add esp, 4
    iretd
