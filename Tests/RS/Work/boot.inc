/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    push cs
    pop ds
    mov ax, 0x1000
    mov es, ax
    mov ss, ax
    mov sp, 0xf000
    xor si, si
    xor di, di
    mov cx, 512
    rep movsw
    .byte 0xea
    .word 0x40, 0x1000
    .org 0x40
    push cs
    pop ds
#if !defined(TCG)
    out 0xf2, al
#endif
    lgdt [0x78]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x10080
    .short 8
    .org 0x60
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x10060
    .org 0x80
.code32
    mov ax, 16
    mov ss, ax
    mov esp, 0x70000
    mov ds, ax
    mov es, ax
