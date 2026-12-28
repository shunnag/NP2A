/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Exercise both directions through a real IDT and TSS. CS and SS named
 * by the MSR are beyond the GDT limit. Only the final #GP uses the TSS.
 */
.intel_syntax noprefix
.text
.code16
    cli
    cld
    push cs
    pop ds
    lgdt [0x70]
    lidt [0x76]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fc80
    .word 8

    .org 0x40
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .quad 0x00008903100000ff  /* 386 TSS at 31000h */
    .quad 0x00cffa000000ffff, 0x00cff2000000ffff
    .word 47
    .long 0x1fc40
    .word 0x7ff
    .long 0x28000

    .org 0x80
.code32
    mov ax, 16
    mov ss, ax
    mov esp, 0x70000
    mov ds, ax
    mov es, ax
    mov dword ptr [0x26000], 0xbad00001
    mov eax, 1
    cpuid
    xor ebp, ebp
    test edx, 0x800
#if defined(NO_SEP)
    jnz failed
    mov dword ptr [0x28030], 0x0008ff20
    mov dword ptr [0x28034], 0x00018e00
    sysenter
    sysexit
    cmp ebp, 2
    jne failed
    jmp passed
#else
    jz failed
    mov al, 0xff
    out 2, al
    out 0x0a, al
    xor eax, eax
    mov edi, 0x31000
    mov ecx, 64
    rep stosd
    mov dword ptr [0x31004], 0x6f000
    mov dword ptr [0x31008], 16
    mov ax, 24
    ltr ax
    mov dword ptr [0x28068], 0x0008ff20
    mov dword ptr [0x2806c], 0x00018e00
    inc dword ptr [0x26000]
    xor edx, edx
    mov ecx, 0x175
    mov eax, 0x61000
    wrmsr
    inc ecx
    mov eax, 0x1fe40
    wrmsr
    mov ecx, 0x174
#if !defined(SEP_VM)
    mov eax, 3                 /* null after removing RPL */
    wrmsr
    sysenter
    mov edx, 0x1fec0
    sysexit
    cmp ebp, 2
    jne failed
    xor edx, edx
#endif
    mov eax, 0x39              /* force RPL 0 on entry, RPL 3 on exit */
    wrmsr
    inc dword ptr [0x26000]
    mov ebp, 3
#if defined(SEP_VM)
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
    push 0x603
    push 0x23
    push 0x1fe00
#endif
    iretd
    .org 0x200
    .byte 0x66, 0x0f, 0x34     /* always use 32-bit EIP and ESP */
    ud2
    .org 0x240
    mov ax, 16
    mov ds, ax
    mov dword ptr [0x60ffc], 0
    pushfd
    pop eax
    cmp [0x60ffc], eax         /* the high half of ESP must participate */
    jne failed
    and eax, 0x20601
    cmp eax, 0x401
    jne failed
    inc dword ptr [0x26000]
    mov ax, cs
    cmp ax, 0x38
    jne failed
    mov ax, ss
    cmp ax, 0x40
    jne failed
    cmp esp, 0x61000
    jne failed
    inc dword ptr [0x26000]
    mov ax, 0x2b
    mov ds, ax
    mov edx, 0x1fec0
    mov ecx, 0x53000
    sti
    .byte 0x66, 0x0f, 0x35
    ud2
    .org 0x2c0
    mov dword ptr [0x52ffc], 0
    pushfd
    pop eax
    cmp [0x52ffc], eax
    jne failed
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
    inc dword ptr [0x26000]
    .org 0x31c, 0x90
    sysexit                    /* only legal at CPL 0 */
    ud2
#endif
    .org 0x320
#if !defined(NO_SEP)
    pop eax
    test eax, eax
    jne failed
    cmp ebp, 3
    je from_user
#endif
    cmp word ptr [esp+4], 8
    jne failed
    inc ebp
    add dword ptr [esp], 2
    iretd
#if !defined(NO_SEP)
from_user:
    cmp esp, 0x6efec
    jne failed
    cmp dword ptr [esp], 0x1ff1c
    jne failed
    cmp word ptr [esp+4], 0x4b
    jne failed
    cmp dword ptr [esp+12], 0x53000
    jne failed
    cmp word ptr [esp+16], 0x53
    jne failed
#endif
passed:
    mov dword ptr [0x26000], 0x98210001
failed:
    jmp failed
