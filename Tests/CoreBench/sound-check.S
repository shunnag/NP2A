/*
 * 86 / 26K sound check. Original 8086 boot sector and phrase.
 * First the same eight notes on one carrier and one SSG channel,
 * then both voices with a two-pair FM patch. No BIOS or DOS calls.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
.intel_syntax noprefix
.text
.code16
.macro call16 target
    .byte 0xe8
    .word \target - . - 2
.endm
.macro si_at address
    .byte 0xbe
    .word \address - start
.endm
.macro line row, address
    mov di, 2 * (80 * \row + 20)
    si_at \address
    call16 print
.endm

start:
    cli
    cld
    mov ax, 0x1000
    mov ss, ax
    mov sp, 0x7000
    push cs
    pop ds
    mov ax, 0xa200
    mov es, ax
    xor di, di
    mov cx, 2000
    mov ax, 0xe1
    rep stosw
    mov ax, 0xa000
    mov es, ax
    xor di, di
    mov cx, 2000
    mov ax, 0x20
    rep stosw
    line 6, title
    line 9, fm_title
    line 11, ssg_title
    line 13, mixed_title
replay:
    si_at sine
    call16 setup
    mov cx, 0x0f10              /* CH = SSG amplitude, CL = FM key mask */
    mov di, 2 * (80 * 9 + 18)
    xor bp, bp
    si_at score
play:
    cmp bp, 8
    jne second
    mov word ptr es:[di], 0x20
    add di, 320
second:
    cmp bp, 16
    jne note
    mov word ptr es:[di], 0x20
    add di, 320
    push si
    si_at two_pairs
    call16 setup
    pop si
    mov cx, 0x0ef0

note:
    mov word ptr es:[di], '>'
    lodsw
    push ax
    test al, al
    jz no_fm
    cmp al, 255
    je no_fm
    call16 lookup
    mov ah, [bx+1]
    mov al, 0xa4
    call16 write_reg
    mov ah, [bx]
    mov al, 0xa0
    call16 write_reg
    mov ah, cl
    mov al, 0x28
    call16 write_reg
no_fm:
    pop ax
    mov al, ah
    test al, al
    jz no_ssg
    cmp al, 255
    je no_ssg
    call16 lookup
    mov ah, [bx+2]
    mov al, 0
    call16 write_reg
    mov ah, [bx+3]
    mov al, 1
    call16 write_reg
    mov ah, ch
    mov al, 8
    call16 write_reg
no_ssg:
    mov bl, 7
    call16 wait_frames
    cmp byte ptr [si], 255
    je keep_fm
    mov ax, 0x0028
    call16 write_reg
keep_fm:
    cmp byte ptr [si+1], 255
    je keep_ssg
    mov ax, 0x0008
    call16 write_reg
keep_ssg:
    mov bl, 1
    call16 wait_frames
    inc bp
    push es
    mov ax, 0x2600
    mov es, ax
    mov es:[0], bp
    pop es
    cmp bp, 64
    je done
    jmp play
done:
    mov word ptr es:[di], 0x20
#ifdef REPEAT_SCORE
    jmp replay
#else
    line 17, finished
1:  hlt
    jmp 1b
#endif

wait_frames:
1:  in al, 0xa0
    test al, 0x20
    jnz 1b
2:  in al, 0xa0
    test al, 0x20
    jz 2b
    dec bl
    jnz 1b
    .byte 0xc3

print:
    xor ah, ah
1:  lodsb
    test al, al
    je 2f
    stosw
    jmp 1b
2:  .byte 0xc3
lookup:
    xor ah, ah
    shl ax, 1
    shl ax, 1
    .byte 0xbb
    .word pitches - start
    add bx, ax
    .byte 0xc3
setup:
1:  lodsw
    test ax, ax
    je 2f
    call16 write_reg
    jmp 1b
2:  .byte 0xc3

/* AL = address, AH = data. Wait for the chip before each port cycle. */
write_reg:
    mov dx, 0x188
    push ax
1:  in al, dx
    test al, 0x80
    jnz 1b
    pop ax
    out dx, al
2:  in al, dx
    test al, 0x80
    jnz 2b
    mov al, ah
    add dx, 2
    out dx, al
    .byte 0xc3

title:        .asciz "NP2A   /   SOUND CHECK      86    26K"
fm_title:     .asciz "01    FM         Sine       TL 0"
ssg_title:    .asciz "02    SSG        Square     Level 15"
mixed_title:  .asciz "03    FM + SSG   Two pairs  Level 14"
finished:     .asciz "Complete         Reset to play again"

sine:
    .byte 0x22,0, 0x27,0, 0x07,0xbe, 8,0, 9,0, 10,0
    .byte 0xb0,7, 0xb4,0xc0, 0x30,1, 0x40,0, 0x50,31
    .byte 0x60,0, 0x70,0, 0x80,15, 0x90,0, 0,0
two_pairs:
    .byte 0xb0,4, 0x30,2, 0x34,3, 0x38,1, 0x3c,0x11
    .byte 0x40,31, 0x44,33, 0x48,5, 0x4c,14
    .byte 0x50,31, 0x54,31, 0x58,30, 0x5c,30
    .byte 0x60,15, 0x64,14, 0x68,8, 0x6c,9
    .byte 0x70,0, 0x74,0, 0x78,0, 0x7c,0
    .byte 0x80,0x6c, 0x84,0x6c, 0x88,0x2c, 0x8c,0x3c
    .byte 0x90,0, 0x94,0, 0x98,0, 0x9c,0, 0,0

/* One (FM, SSG) pair every eight vertical retraces. 0 = rest, 255 = tie. */
score:
    .byte  15,  0,   17,  0,   19,  0,   20,  0,   22,  0,   21,  0,   19,  0,   16,  0
    .byte   0, 15,    0, 17,    0, 19,    0, 20,    0, 22,    0, 21,    0, 19,    0, 16
    .byte  19,  4,  255,  7,   17, 11,   19, 14,   20,  4,  255,  7,    0, 12,   17, 14
    .byte  16,  3,  255,  6,   15, 10,   16, 12,   17,  3,  255,  6,    0, 10,   15, 14
    .byte  18,  1,   20,  4,   21,  8,  255, 10,   20,  1,   19,  4,   18,  8,  255, 12
    .byte  17,  2,   15,  5,   16,  9,  255, 11,   19,  2,  255,  5,    0,  9,   16, 13
    .byte  17,  3,  255,  6,   19, 10,   17, 12,   20,  1,   21,  4,   22,  8,  255, 10
    .byte  21,  2,   19,  5,   17,  9,   16, 13,   15,  4,  255,  7,  255, 10,  255,255
    .byte 0,0
pitches:
    .word 0,0
    .word 0x0d6c, 1700   /*  1  D2 */
    .word 0x0e16, 1514   /*  2  E2 */
    .word 0x0ed5, 1349   /*  3  F#2 */
    .word 0x1410, 1135   /*  4  A2 */
    .word 0x148f, 1011   /*  5  B2 */
    .word 0x151e,  900   /*  6  C#3 */
    .word 0x1616,  757   /*  7  E3 */
    .word 0x16d5,  675   /*  8  F#3 */
    .word 0x17ab,  601   /*  9  G#3 */
    .word 0x1c10,  567   /* 10  A3 */
    .word 0x1c8f,  505   /* 11  B3 */
    .word 0x1d1e,  450   /* 12  C#4 */
    .word 0x1d6c,  425   /* 13  D4 */
    .word 0x1e16,  379   /* 14  E4 */
    .word 0x2410,  284   /* 15  A4 */
    .word 0x248f,  253   /* 16  B4 */
    .word 0x251e,  225   /* 17  C#5 */
    .word 0x256c,  212   /* 18  D5 */
    .word 0x2616,  189   /* 19  E5 */
    .word 0x26d5,  169   /* 20  F#5 */
    .word 0x2c10,  142   /* 21  A5 */
    .word 0x2c8f,  126   /* 22  B5 */
