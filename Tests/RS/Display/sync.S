/*
 * 2HD boot sector. Compare a write on the visible page with a second
 * write made after IRQ2 moved CPU access to the hidden page.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    mov ax, 0x6000
    mov ss, ax
    mov sp, 0x8000
    xor ax, ax
    mov ds, ax
    mov word ptr [0x28], 0x80
    mov word ptr [0x2a], cs
    mov ax, 0xe000
    mov es, ax
    mov al, 1
    out 0x6a, al                   /* fourth colour plane */
    xor al, al
    out 0x7c, al                   /* no GRCG */
    mov al, 1
    out 0xa4, al
    out 0xa6, al
    not byte ptr es:[0x100]
    mov al, 0xfb
    out 0x02, al                   /* IRQ2 only */
    out 0x64, al
    sti
    hlt
    cli
    not byte ptr es:[0x100]
done:
    hlt
    jmp done
    .org 0x80
irq2:
    xor al, al
    out 0xa6, al
    mov al, 0x20
    out 0, al
    iret
