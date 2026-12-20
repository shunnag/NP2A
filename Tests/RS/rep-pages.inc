/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Warm consecutive and non-consecutive mappings. Fault in the
 * middle of a DWORD after a long run and resume the same REP.
 */
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x40000], 0x41003
    mov edi, 0x41000
    mov eax, 3
    mov ecx, 256
1:  stosd
    add eax, 4096
    loop 1b
    /* Input splits at 31000h, output at 62000h. Put guard bytes
     * in the physical pages a blind linear extension would touch. */
    mov dword ptr [0x31000], 0x10102020
    mov dword ptr [0x62000], 0xdeadbeef
    mov dword ptr [0x410c4], 0x39003
    mov dword ptr [0x410c8], 0x3a003
    mov dword ptr [0x41188], 0x68003
    mov dword ptr [0x4118c], 0x69003
    mov dword ptr [0x41190], 0x62003
    mov dword ptr [0x41194], 0x60003
    mov dword ptr [0x41198], 0x61003
    mov dword ptr [0x4119c], 0x62001
    mov dword ptr [0x410d4], 0
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax

    mov edx, 0xbad03001
    mov edi, 0x30003
    mov ecx, 0x804
    mov eax, 0x42345678
2:  stosd
    add eax, 0x1030705
    loop 2b
    mov edi, 0x60ffd
    mov ecx, 0x804
    rep stosd
    mov edi, 0x60ffd
    mov ecx, 0x804
    mov eax, 0x1234bbaa
    rep stosd
    cmp [0x61ffd], eax
    jne rep_bad
    cmp [0x63009], eax
    jne rep_bad
    inc edx
    mov esi, 0x30003
    mov edi, 0x60ffd
    mov ecx, 0x804
    rep movsd
    mov esi, 0x30003
    mov edi, 0x60ffd
    mov ecx, 0x804
    repe cmpsd
    jne rep_bad
    cmp dword ptr [0x64000], 0xdeadbeef
    jne rep_bad

    /* Two virtual ranges name the same pair of host pages.
     * A forward MOVSD observes its own previous writes. */
    inc edx
    mov esi, 0x60f80
    mov edi, 0x65f84
    mov ecx, 1024
    mov dword ptr [edi], 1
    mov dword ptr [edi+2048], 2
    mov [esi], eax
    rep movsd
    cmp [0x61f80], eax
    jne rep_bad

    /* The first 1024 elements fit. The first byte on the next
     * page has a warm read-only translation. WP must win. */
    inc edx
    cmp dword ptr [0x67000], 0xdeadbeef
    jne rep_bad
    xor ebx, ebx
    mov edi, 0x65ffd
    mov ecx, 1032
    mov eax, 0x87654321
    rep stosd
    cmp ebx, 1
    jne rep_bad
    cmp [0x67019], eax
    jne rep_bad
    cmp dword ptr [0x64000], 0xdeadbeef
    jne rep_bad
    test byte ptr [0x4119c], 0x40
    jz rep_bad

    /* The input crosses into a missing page. No bytes from
     * that element should have reached its destination. */
    inc edx
    mov dword ptr [0x6d000], 0xabcdef01
    mov dword ptr [0x6c000], 0xabcdef01
    mov byte ptr [0x34fff], 0x33
    mov dword ptr [0x6b000], 0x77445566
    mov edi, 0x6c000
    mov esi, 0x33fff
    mov ecx, 1032
    rep movsd
    cmp ebx, 2
    jne rep_bad
    cmp dword ptr [0x6d000], 0x44556633
    jne rep_bad
    jmp rep_pass
rep_bad:
    mov edi, edx
    jmp failed

    .org 0x300
    mov ebp, cr2
    cmp ecx, 8
    jne rep_bad
    test ebx, ebx
    jnz 3f
    cmp ebp, 0x67000
    jne rep_bad
    cmp edi, 0x66ffd
    jne rep_bad
    cmp dword ptr [esp], 3
    jne rep_bad
    cmp [edi-4], eax
    jne rep_bad
    mov dword ptr [0x4119c], 0x6a003
    jmp 4f
3:  cmp ebp, 0x35000
    jne rep_bad
    cmp esi, 0x34fff
    jne rep_bad
    cmp edi, 0x6d000
    jne rep_bad
    cmp dword ptr [esp], 0
    jne rep_bad
    cmp dword ptr [edi], 0xabcdef01
    jne rep_bad
    mov dword ptr [0x410d4], 0x6b003
4:  invlpg [ebp]
    inc ebx
    add esp, 4
    iretd
rep_pass:
