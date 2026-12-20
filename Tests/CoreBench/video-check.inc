/*
 * PC-98 GRCG and VRAM checks, included from cpu-check.S.
 * Requires 16 colours, two graphics pages and a GRCG.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
    /* LLVM's Intel syntax assumes 32-bit near calls even in .code16. */
.macro call16 target
    .byte 0xe8
    .word \target - . - 2
.endm
    push cs
    pop ds
    mov al, 1
    out 0x6a, al                 /* enable the fourth colour plane */
    xor al, al
    out 0x7c, al                 /* direct access */
    out 0xa6, al                 /* CPU page 0 */
    mov ax, 0xa800
    mov es, ax
    mov ax, 0x1357
    call16 write_words
    mov al, 1
    out 0xa6, al
    mov ax, 0xc396
    call16 write_words
    call16 scan_words
    jne tiles
    xor al, al
    out 0xa6, al
    mov ax, 0x1357
    call16 scan_words
    jne tiles
    or dl, 8

tiles:
    xor al, al
    out 0xa6, al
    mov ax, 0x0080               /* TDW, enabled on all planes */
    call16 write_tiles
    mov si, 0x110
    call16 read_planes
    jne masked_write
    or dl, 16

masked_write:
    mov ax, 0xffc0               /* RMW, inverted tile on all planes */
    call16 write_tiles
    mov si, 0x120
    call16 read_planes
    jne inhibit
    or dl, 32

inhibit:
    mov ax, 0x008a               /* TDW, protect red and intensity */
    call16 write_tiles
    mov si, 0x130
    call16 read_planes
    jne finish
    or dl, 64
finish:
    xor al, al
    out 0x7c, al
    out 0xa6, al
    out 0x6a, al
    jmp show

/* AH inverts the tile for the RMW test. The mask selects different
   bits in the two bytes of every word. */
write_tiles:
    out 0x7c, al
    mov al, 0x12
    xor al, ah
    out 0x7e, al
    mov al, 0x34
    xor al, ah
    out 0x7e, al
    mov al, 0x56
    xor al, ah
    out 0x7e, al
    mov al, 0x78
    xor al, ah
    out 0x7e, al
    mov ax, 0xa800
    mov es, ax
    mov ax, 0x5aa5
    call16 write_words
    xor al, al
    out 0x7c, al
    .byte 0xc3                   /* 16-bit near return */
write_words:
    mov di, 0x400
    mov cx, 512
    rep stosw
    .byte 0xc3                   /* 16-bit near return */
scan_words:
    mov di, 0x400
    mov cx, 512
    repe scasw
    .byte 0xc3                   /* 16-bit near return */
read_planes:
    mov bp, 4
1:  lodsw
    mov es, ax
    lodsw
    call16 scan_words
    jne 2f
    dec bp
    jnz 1b
2:  .byte 0xc3                   /* 16-bit near return */

    /* Pairs of plane segment and expected value, B R G I. */
    .org 0x110
    .word 0xa800, 0x1212, 0xb000, 0x3434, 0xb800, 0x5656, 0xe000, 0x7878
    .word 0xa800, 0x1212 ^ 0x5aa5, 0xb000, 0x3434 ^ 0x5aa5
    .word 0xb800, 0x5656 ^ 0x5aa5, 0xe000, 0x7878 ^ 0x5aa5
    .word 0xa800, 0x1212, 0xb000, 0x3434 ^ 0x5aa5
    .word 0xb800, 0x5656, 0xe000, 0x7878 ^ 0x5aa5
