/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The last valid byte is at 63fffh. Map a noncontiguous page on
 * the first real crossing. Verify the input register at the fault. */
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x28068], 0x0008ff60
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28030], 0x0008ff80
    mov dword ptr [0x28034], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x50000], 0x51003
    xor ecx, ecx
    mov eax, 3
1:  mov [0x51000+ecx*4], eax
    add eax, 4096
    inc ecx
    cmp ecx, 256
    jb 1b
    mov dword ptr [0x51190], 0
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    mov esi, 0x64000
    xor ebx, ebx
    mov dword ptr [esi-8], 0x04030201
    mov dword ptr [esi-4], 0x84736251
    mov dword ptr [0x66000], 0xdecafbad
    /* Decoded scalar SSE uses the last 4 or 8 bytes, even after a hot
       access to the same page. A memory load clears high lanes and a
       register transfer preserves them. No fault on the missing page. */
    inc edi
    pcmpeqd xmm4, xmm4
    movss xmm4, [esi-4]
    movups [esi-32], xmm4
    mov eax, [esi-28]
    or eax, [esi-24]
    or eax, [esi-20]
    jnz failed
    pcmpeqd xmm5, xmm5
    movss xmm5, xmm4
    movups [esi-32], xmm5
    cmp dword ptr [esi-28], -1
    jne failed
    movss [esi-4], xmm5
    movsd xmm4, [esi-8]
    movaps [esi-32], xmm4
    mov eax, [esi-24]
    or eax, [esi-20]
    jnz failed
    movsd [esi-8], xmm4
    cmp dword ptr [esi-8], 0x04030201
    jne failed
    cmp dword ptr [esi-4], 0x84736251
    jne failed
    mov dword ptr [esi-16], 0x3f800000
    movss xmm5, [esi-16]
    addss xmm5, [esi-16]
    mulss xmm5, xmm5
    movss [esi-16], xmm5
    cmp dword ptr [esi-16], 0x40800000
    jne failed
    test ebx, ebx
    jnz failed
    pmovsxbq xmm1, word ptr [esi-2]
    pextrd eax, xmm1, 2
    cmp eax, 0xffffff84
    jne failed
    inc edi
    pmovzxbd xmm1, dword ptr [esi-4]
    pextrd eax, xmm1, 3
    cmp eax, 0x84
    jne failed
    inc edi
    pmovzxwd xmm1, qword ptr [esi-8]
    pextrd eax, xmm1, 3
    cmp eax, 0x8473
    jne failed
    inc edi
    pxor xmm2, xmm2
    pinsrb xmm2, byte ptr [esi-1], 13
    pextrb byte ptr [esi-1], xmm2, 13
    cmp dword ptr [esi-4], 0x84736251
    jne failed
    pextrw word ptr [esi-2], xmm1, 6
    insertps xmm2, dword ptr [esi-4], 0xc0
    extractps dword ptr [esi-4], xmm2, 0
    cmp dword ptr [esi-4], 0x84736251
    jne failed
    test ebx, ebx
    jnz failed
    inc edi
    pinsrd xmm2, dword ptr [esi-2], 0
    cmp ebx, 1
    jne failed
    movd eax, xmm2
    cmp eax, 0xfbad8473
    jne failed
    inc edi
    movntdqa xmm1, xmmword ptr [esi-15]
    cmp ebx, 2
    jne failed
    .byte 0x66,0x0f,0x38,0x2a,0xc1  /* destination cannot use register source */
    cmp ebx, 3
    jne failed
    jmp media_pages_done
    .org 0x300
    mov edx, cr2
    cmp edx, esi
    jne failed
    pop edx
    test edx, edx
    jnz failed
    movd edx, xmm2
    cmp edx, 0x84736251
    jne failed
    mov dword ptr [0x51190], 0x66003
    invlpg [esi]
    inc ebx
    iretd
    .org 0x360
    pop edx
    test edx, edx
    jnz failed
    inc ebx
    add dword ptr [esp], 6
    iretd
    .org 0x380
    inc ebx
    add dword ptr [esp], 5
    iretd
media_pages_done:
