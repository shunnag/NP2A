/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Route the PC-98 interval timer to AP 1. AP 1 acknowledges it and
 * wakes the BSP via IPI. The BSP then restarts that AP a second time.
 */
    mov edi, 0xbad00007
    mov ecx, ebp
    mov ebx, 1
    shl ebx, cl
    dec ebx
    test esi, esi
    jz master
    lock bts dword ptr [0x26008], esi
    cmp esi, 1
    jne park
    cmp dword ptr [0x26010], 1
    je restart
    sti
    hlt
    cli
    cmp dword ptr [0x26004], 1
    jne bad
    mov dword ptr [0xfee00310], 0
    mov dword ptr [0xfee00300], 0x81
    jmp park
restart:
    /* The old AP had an unmasked timer and a nonzero TPR. */
    cmp dword ptr [0xfee00080], 0
    jne bad
    test dword ptr [0xfee00320], 0x10000
    jz bad
    mov dword ptr [0x26014], 1
    jmp park
master:
    cmp [0x26008], ebx
    je bad
    lea ecx, [ebx-1]
1:  cmp [0x26008], ecx
    jne 1b
    mov al, 0xff
    out 2, al
    out 0xa, al
    mov dword ptr [0xfec00000], 1
    cmp dword ptr [0xfec00010], 0xf0011
    jne bad
    mov dword ptr [0xfec00000], 0x11
    mov dword ptr [0xfec00010], 0x01000000
    mov dword ptr [0xfec00000], 0x10
    mov dword ptr [0xfec00010], 0x82
    mov al, 0x30
    out 0x77, al
    xor al, al
    out 0x71, al
    mov al, 0x10
    out 0x71, al
    sti
    hlt
    cli
    cmp dword ptr [0x2600c], 1
    jne bad
    mov dword ptr [0xfec00010], 0x10082
    mov dword ptr [0x26010], 1
    mov dword ptr [0xfee00310], 0x01000000
    mov dword ptr [0xfee00300], 0xc500
    mov dword ptr [0xfee00300], 0x8500
    mov dword ptr [0xfee00300], 0x4630
2:  cmp dword ptr [0x26014], 1
    jne 2b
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
ipi:
    test esi, esi
    jnz bad
    inc dword ptr [0x2600c]
    mov dword ptr [0xfee000b0], 0
    iretd
    .org 0x3d0
pit:
    cmp esi, 1
    jne bad
    inc dword ptr [0x26004]
    mov dword ptr [0xfee000b0], 0
    mov dword ptr [0xfee00320], 0x89
    mov dword ptr [0xfee00080], 0x50
    iretd
