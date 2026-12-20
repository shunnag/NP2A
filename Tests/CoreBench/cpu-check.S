/*
 * PC-98 boot diagnostic. 8086 instructions only. The BIOS enters at
 * offset zero. Use our own stack, ordinary RAM and the text display.
 * No disk operations, ROM calls, host time, keyboard or OS required.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    mov ax, 0x1000
    mov ss, ax
    mov sp, 0x7000
    mov ds, ax
    mov es, ax

    /* Bits 0..2 of DL record the PUSH SP result. */
    mov ax, sp
    push sp
    pop bx
    sub ax, bx
    mov dl, 1
    jz fill
    mov dl, 2
    cmp ax, 2
    je fill
    mov dl, 4
fill:
#if defined(VIDEO_CHECK)
#include "video-check.inc"
#else
    /* Distinct odd source and destination offsets. */
    mov di, 0x1001
    mov ax, 0x1357
    mov cx, 1024
1:  stosw
    add ax, 0x217
    loop 1b
    mov si, 0x1001
    mov di, 0x3003
    mov cx, 1024
    rep movsw
    cmp si, 0x1801
    jne reverse
    cmp di, 0x3803
    jne reverse
    mov si, 0x3003
    mov bx, 0x1357
    mov cx, 1024
1:  lodsw
    cmp ax, bx
    jne reverse
    add bx, 0x217
    loop 1b
    or dl, 8

reverse:
    std
    mov si, 0x17ff
    mov di, 0x57ff
    mov cx, 1024
    rep movsw
    cld
    cmp si, 0x0fff
    jne overlap
    cmp di, 0x4fff
    jne overlap
    mov si, 0x1001
    mov di, 0x5001
    mov cx, 1024
    repe cmpsw
    jne overlap
    jcxz reverse_ok
    jmp overlap
reverse_ok:
    or dl, 16

overlap:
    /* MOVS must repeat its own output, unlike a snapshot copy. */
    mov si, 0x3000
    mov word ptr [si], 0x8198
    mov di, 0x3002
    mov cx, 1023
    rep movsw
    mov ax, 0x8198
    mov di, 0x3000
    mov cx, 1024
    repe scasw
    jne scan
    jcxz overlap_ok
    jmp scan
overlap_ok:
    or dl, 32

scan:
    mov byte ptr [0x3711], 0x46
    mov al, 0x46
    mov di, 0x3000
    mov cx, 2048
    repne scasb
    jne show
    cmp di, 0x3712
    jne show
    cmp cx, 0xee
    jne show
    or dl, 64

#endif
show:
    /* Publish a nonzero signature only if the CPU is recognisable
       and all four checks passed. */
    mov ax, 0x2600
    mov es, ax
    xor ax, ax
    cmp dl, 0x79
    je 1f
    cmp dl, 0x7a
    jne 2f
1:  mov al, dl
    mov ah, 0x98
2:  mov es:[0], ax
    mov word ptr es:[2], 0

    mov ax, 0xa000
    mov es, ax
    xor di, di
    mov ax, 0x20
    mov cx, 2000
    rep stosw
    mov di, 0x2000
    mov ax, 0xe1
    mov cx, 2000
    rep stosw
    push cs
    pop ds
#if defined(VIDEO_CHECK)
    mov si, 0x1c0
#else
    mov si, 0x180
#endif
next:
    lodsw
    cmp ax, 0xffff
    je done
    mov di, ax
    lodsw
    mov bx, ax
    or bl, bl
    jz print
    test dl, bl
    jnz print
1:  lodsb
    or al, al
    jnz 1b
    jmp next
print:
    xor ah, ah
1:  lodsb
    or al, al
    jz next
    mov byte ptr es:[di+0x2000], bh
    stosw
    jmp 1b
done:
    hlt
    jmp done

.macro text row, col, mask, color, label
    .word (80 * \row + \col) * 2
    .byte \mask, \color
    .asciz "\label"
.endm
.macro testrow row, bit, label
    text \row, 11, 0, 0xe1, "\label"
    text \row, 63, 0, 0x41, "FAIL"
    text \row, 63, \bit, 0x81, "PASS"
.endm
#if defined(VIDEO_CHECK)
    .org 0x1c0
#else
    .org 0x180
#endif
    text  3, 10, 0, 0xa1, "NP2A                                          PC-98  /  TEST"
    text  4, 10, 0, 0x21, "------------------------------------------------------------"
    text  6, 11, 0, 0xa1, "01   CPU FAMILY"
    text  8, 11, 1, 0xe1, "80286 or later"
    text  8, 11, 2, 0xe1, "8086 / V30"
    text  8, 11, 4, 0x41, "Unknown"
    text  8, 46, 1, 0xc1, "PUSH SP   delta 0000h"
    text  8, 46, 2, 0xc1, "PUSH SP   delta 0002h"
#if defined(VIDEO_CHECK)
    text 11, 11, 0, 0xa1, "02   VIDEO"
    testrow 13,  8, "VRAM pages 0 and 1"
    testrow 14, 16, "GRCG tile write"
    testrow 15, 32, "GRCG read-modify-write"
    testrow 16, 64, "GRCG plane inhibit"
#else
    text 11, 11, 0, 0xa1, "02   MEMORY"
    testrow 13,  8, "Forward copy"
    testrow 14, 16, "Reverse copy and compare"
    testrow 15, 32, "Overlapping copy"
    testrow 16, 64, "Byte search"
#endif
    text 19, 10, 0, 0x21, "------------------------------------------------------------"
    text 20, 11, 0, 0xe1, "Eject the disk and reset to exit."
    .word 0xffff
