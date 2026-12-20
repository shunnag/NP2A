/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Real mode, PC-98 display IRQ2 and a single-step trap. Record the
 * distance from the expected IP on failure, not just eventual progress.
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
    mov word ptr [0x28], 0x100
    mov word ptr [0x2a], cs
    mov word ptr [4], 0x120
    mov word ptr [6], cs
    mov ax, 0x2600
    mov es, ax
    mov dword ptr es:[0], 0xbad00001
    xor cx, cx
    xor dx, dx
    mov al, 0xfb
    out 0x02, al
    .byte 0xbb                    /* mov bx, next IP */
    .word first - start
    out 0x64, al
    sti
    hlt
first:
    cli
    mov dword ptr es:[0], 0xbad00002
    .byte 0xbb
    .word second - start
    out 0x64, al
    sti
    .byte 0x66, 0x67
    hlt
second:
    cli
    cmp cx, 2
    jne done
    mov dword ptr es:[0], 0xbad00003
    .byte 0xbb
    .word third - start
    push 0x0102
    popf
    .byte 0x66, 0x67
    hlt
third:
    cmp dx, 1
    jne done
    /* A stale halt latch here would block the next instruction or
     * corrupt the next external interrupt's return IP. */
    mov dword ptr es:[0], 0xbad00004
    .byte 0xbb
    .word fourth - start
    out 0x64, al
    sti
    nop
    hlt
fourth:
    cli
    cmp cx, 3
    jne done
    mov dword ptr es:[0], 0x52539821
done:
    cli
    hlt
    jmp done
    .org 0x100
irq2:
    mov al, 0x20
    out 0, al
    inc cx
    mov bp, sp
    cmp [bp], bx
    je resume
    mov dword ptr es:[0], 0xbad10000
    jmp failed
    .org 0x120
debug:
    mov bp, sp
    and word ptr [bp+4], 0xfeff
    inc dx
    cmp [bp], bx
    je resume
    mov dword ptr es:[0], 0xbad20000
failed:
    mov ax, [bp]
    sub ax, bx
    mov es:[0], ax
    jmp done
resume:
    iret
