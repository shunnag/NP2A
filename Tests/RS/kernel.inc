/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Ring-zero transfers. Identical selector and IP, alternating targets.
 * Both frames must be reread even if a translation is already hot. */
    lidt [0x1fc6e]
    mov dword ptr [0x28058], 0x0008ff70
    mov dword ptr [0x2805c], 0x00018e00  /* #NP -> 1ff70h */
    mov dword ptr [0x2c008], 0x0000ffff
    mov dword ptr [0x2c00c], 0x00cf9b00
    mov dword ptr [0x2c010], 0x0000ffff
    mov dword ptr [0x2c014], 0x00cf9300
    mov dword ptr [0x2c018], 0x000003ff
    mov dword ptr [0x2c01c], 0x00409a03
    mov word ptr [0x29000], 31
    mov dword ptr [0x29002], 0x2c000
    lgdt [0x29000]
    mov word ptr [0x30080], 0xcb40       /* inc eax / retf */
    mov word ptr [0x50080], 0xcb43       /* inc ebx / retf */
    mov dword ptr [0x50090], 0x00cb5a9c  /* pushfd / pop edx / retf */
#if defined(KERNELPG)
    mov ax, 16
    mov es, ax
    mov edi, 0x40000
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [0x40000], 0x41003
    mov eax, 3
    mov ecx, 1024
1:  stosd
    add eax, 4096
    loop 1b
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov edi, 0xbad00001
#endif
    xor eax, eax
    xor ebx, ebx
    xor ebp, ebp
    mov ecx, 4096
kernel_again:
    mov byte ptr [0x2c01c], 3
    .byte 0x9a
    .long 0x80
    .short 24
    test byte ptr [0x2c01d], 1         /* first use sets accessed */
    jz failed
    mov byte ptr [0x2c01c], 5
    .byte 0x9a
    .long 0x80
    .short 24
    push 8
    push 0x1fe00
    push 0x3803                       /* OF + CF + IOPL=3 */
    push 24
    push 0x90
    clc
    iretd
    .org 0x200
    and edx, 0x3801
    cmp edx, 0x3801
    jne failed
    cmp esp, 0x70000
    jne failed
    dec ecx
    jnz kernel_again
    inc edi
    cmp eax, 4096
    jne failed
    cmp ebx, 4096
    jne failed
    /* Revoke, then repair, the same hot selector. #NP must leave the
       far call uncommitted and the IRET frame available for retry. */
    mov byte ptr [0x2c01d], 0x1b
    .byte 0x9a
    .long 0x80
    .short 24
    cmp ebx, 4097
    jne failed
    push 8
    push 0x1fef0
    push 2
    push 24
    push 0x90
    mov byte ptr [0x2c01d], 0x1b
    iretd
    .org 0x2f0
    inc edi
    test edx, 0x3801
    jnz failed
    cmp ebp, 2
    jne failed
    cmp esp, 0x70000
    jne failed
    /* The final CALL overwrites its own descriptor. The already
       latched base must survive both pushes. RETF still uses CS=8. */
    mov esp, 0x2c020
    .byte 0x9a
    .long 0x80
    .short 24
    cmp esp, 0x2c020
    jne failed
    mov esp, 0x70000
    cmp ebx, 4098
    jne failed
    cmp dword ptr [0x2c01c], 8
    jne failed
    jmp kernel_end
    .org 0x370
    cmp dword ptr [esp], 24
    jne failed
    inc ebp
    mov byte ptr [0x2c01d], 0x9b
    add esp, 4
    iretd
kernel_end:
