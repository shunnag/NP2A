/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The GDT ends at 3Fh. Its last entry is a 286 TSS. None of the four
 * implicit segment loads may resolve a descriptor through the table. */
    mov eax, 1
    cpuid
    test edx, 0x800
    jz failed
    inc edi
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    xor ebp, ebp
    xor edx, edx
    mov ecx, 0x174
    mov eax, 3
    wrmsr
    sysenter                   /* null CS after removing the RPL */
    sysexit
    cmp ebp, 2
    jne failed
    inc edi
    mov eax, 0x3b
    wrmsr
    inc ecx
    mov eax, 0x61000
    wrmsr
    inc ecx
    mov eax, 0x1fe40
    wrmsr
    /* Keep pending hardware IRQs out of the IF test. */
    mov al, 0xff
    out 2, al
    out 0x0a, al
#if defined(SEPV86)
    push 0x1234
    push 0x2345
    push 0x3456
    push 0x4567
    push 0x5000
    push 0x6400
    push 0x20603               /* VM, DF, IF, CF */
    push 0x1000
    push 0xfe00
#else
    mov ax, 0x2b
    mov ds, ax
    push 0x2b
    push 0x68000
    push 0x603                 /* DF, IF, CF */
    push 0x23
    push 0x1fe00
#endif
    iretd
    .org 0x200
#if defined(SEP)
    mov ecx, 0x175
    rdmsr
    wrmsr
    cmp ebp, 4
    jne failed
    stc
#endif
    .byte 0x66, 0x0f, 0x34     /* operand size must not truncate EIP */
    ud2
    .org 0x240
    mov ax, 0x2b
    mov ds, ax
    pushfd
    pop eax
    and eax, 0x20601
    cmp eax, 0x401
    jne failed
    inc edi
    mov ax, cs
    cmp ax, 0x38
    jne failed
    mov ax, ss
    cmp ax, 0x40
    jne failed
    cmp esp, 0x61000
    jne failed
    inc edi
    mov edx, 0x1fec0
    mov ecx, 0x53000
    sti
    .byte 0x66, 0x0f, 0x35
    ud2
    .org 0x2c0
    pushfd
    pop eax
    and eax, 0x600
    cmp eax, 0x600
    jne failed
    mov ax, cs
    cmp ax, 0x4b
    jne failed
    mov ax, ss
    cmp ax, 0x53
    jne failed
    cmp esp, 0x53000
    jne failed
    inc edi
sep_forbidden:
    sysexit                    /* privileged, must fault at CPL 3 */
    ud2
    .org 0x300
    pop eax
    test eax, eax
    jne failed
    inc ebp
#if defined(SEP)
    cmp ebp, 5
    je from_user
    cmp ebp, 2
    jbe 1f
    cmp word ptr [esp+4], 0x23
    jne failed
    add dword ptr [esp], 2
    iretd
1:
#else
    cmp ebp, 3
    je from_user
#endif
    cmp word ptr [esp+4], 8
    jne failed
    add dword ptr [esp], 2
    iretd
from_user:
    .byte 0x81, 0x3c, 0x24
    .long 0x1fc00 + (sep_forbidden - start)
    jne failed
    cmp word ptr [esp+4], 0x4b
    jne failed
    cmp dword ptr [esp+12], 0x53000
    jne failed
    cmp word ptr [esp+16], 0x53
    jne failed
    cmp edi, 0xbad00007
    jne failed
#if defined(SEP)
    jmp sep_done
    .org 0x380
.code16
sep_real:
    xor ax, ax
    mov fs, ax
    mov word ptr fs:[0x34], 0x3c0
    mov word ptr fs:[0x36], cs
    mov word ptr fs:[0x18], 0x3d0
    mov word ptr fs:[0x1a], cs
    mov ecx, 0x174
    mov ax, 8
    xor edx, edx
    wrmsr
    xor si, si
    sysenter
    sysexit
    .byte 0xf0, 0x0f, 0x34
    .byte 0xf0, 0x0f, 0x35
    cmp si, 0x202
    je 1f
    hlt
1:  ret
    .org 0x3c0
    mov bp, sp
    add word ptr [bp], 2
    inc si
    iret
    .org 0x3d0
    mov bp, sp
    add word ptr [bp], 3
    add si, 0x100
    iret
.code32
sep_done:
#endif
