/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A real TSS and I/O bitmap, a split REP INSD destination and a CPL3
 * driver. Each trap must return to the first byte of its instruction. */
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28070], 0x0008ff80
    mov dword ptr [0x28074], 0x00018e00
    mov dword ptr [0x28180], 0x0008ffd0
    mov dword ptr [0x28184], 0x0001ee00
    lidt [0x1fc6e]
    mov esi, 0x1fc50
    mov edi, 0x29000
    mov ecx, 6
    rep movsd
    mov eax, 0x1000007f
    stosd
    mov eax, 0x8903
    stosd
    mov eax, 0xffff
    stosd
    mov eax, 0xcffa00
    stosd
    mov eax, 0xffff
    stosd
    mov eax, 0xcff200
    stosd
    mov word ptr [0x29030], 47
    mov dword ptr [0x29032], 0x29000
    lgdt [0x29030]
    xor eax, eax
    mov edi, 0x31000
    mov ecx, 32
    rep stosd
    mov dword ptr [0x31004], 0x6f000
    mov dword ptr [0x31008], 16
    mov word ptr [0x31066], 0x68
    mov byte ptr [0x31073], 2
    mov ax, 24
    ltr ax
    mov dword ptr [0x50000], 0x51007
    mov edi, 0x51000
    mov ecx, 256
    mov eax, 7
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x51104], 0
    mov eax, 0x50000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov dword ptr [0x40ffc], 0x55227700
    xor ebp, ebp
    mov ecx, 3
    mov edi, 0x40ff9
    mov edx, 0x58
    jmp port_split
    .org 0x1f0
port_split:
    rep insd
    cmp ebp, 1
    jne failed
    cmp edi, 0x41005
    jne failed
    test ecx, ecx
    jnz failed
    test dword ptr [0x51104], 0x40
    jz failed
    push 0x2b
    push 0x68000
    push 2
    push 0x23
    push 0x1fe40
    iretd
    .org 0x240
    mov ax, 0x2b
    mov es, ax
    mov ds, ax
    in al, dx                 /* permitted byte */
    jmp word_input
    .org 0x250
word_input:
    in ax, dx                 /* two bits needed, second one is set */
    mov byte ptr [0x31073], 1
    xor ecx, ecx
    rep insb                  /* zero count never accesses the port */
    mov edi, 0x42000
    mov ecx, 3
    jmp rep_input
    .org 0x270
rep_input:
    rep insb                  /* denied, retry after #GP */
    mov byte ptr [0x31073], 8
    jmp port_out
    .org 0x280
port_out:
    out dx, eax               /* deny the fourth byte, skip on #GP */
    int 0x30
    .org 0x300
    pop eax
    test eax, eax
    jne failed
    cmp word ptr [esp+4], 0x23
    jne failed
    inc ebp
    mov byte ptr [0x31073], 0
    cmp ebp, 2
    jne 1f
    cmp dword ptr [esp], 0x1fe50
    jne failed
    iretd
1:  cmp ebp, 3
    jne 2f
    cmp dword ptr [esp], 0x1fe70
    jne failed
    cmp edi, 0x42000
    jne failed
    cmp ecx, 3
    jne failed
    iretd
2:  cmp dword ptr [esp], 0x1fe80
    jne failed
    inc dword ptr [esp]
    iretd
    .org 0x380
    pop eax
    cmp eax, 2
    jne failed
    mov eax, cr2
    cmp eax, 0x41000
    jne failed
    cmp dword ptr [esp], 0x1fdf0
    jne failed
    cmp edi, 0x40ffd
    jne failed
    cmp ecx, 2
    jne failed
    cmp word ptr [0x40ffd], 0x2277
    jne failed
    mov dword ptr [0x51104], 0x45007
    invlpg [0x41000]
    inc ebp
    iretd
    .org 0x3d0
    cmp ebp, 4
    jne failed
    cmp edi, 0x42003
    jne failed
    test ecx, ecx
    jne failed
