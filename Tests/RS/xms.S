/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A 16-bit DOS .COM program. Load fragmented file data through DOS,
 * cross a 64 KiB boundary in an XMS handle, return through the driver's
 * far entry, compare the data and exit through the resident shell. */
.intel_syntax noprefix
.text
.code16
.macro xms fn
    mov ah, \fn
    .byte 0xff,0x1e
    .short 0x400             /* call far [400h] */
    cmp ax, 1
    jne fail
.endm
start:
    cld
    mov dx, 0x300
    mov ax, 0x3d00
    int 0x21
    jc fail
    mov bx, ax
    mov byte ptr [0x32c], '2'
    mov ah, 0x3f
    mov dx, 0x1000
    mov cx, 0x6000
    int 0x21
    jc fail
    cmp ax, 0x6000
    jne fail
    mov ah, 0x3e
    int 0x21
    jc fail
    mov byte ptr [0x32c], '3'
    mov si, 0x1000
    call digest
    mov byte ptr [0x32c], '4'
    mov ax, 0x4300
    int 0x2f
    cmp al, 0x80
    jne fail
    mov ax, 0x4310
    int 0x2f
    mov [0x400], bx
    mov [0x402], es
    mov byte ptr [0x32c], '5'
    mov dx, 128
    xms 9
    mov [0x41a], dx
    mov [0x424], dx
    mov [0x418], ds
    mov [0x42e], ds
    mov byte ptr [0x32c], '6'
    mov si, 0x410
    xms 11
    mov byte ptr [0x32c], '7'
    push ds
    pop es
    mov di, 0x8000
    mov cx, 0x3000
    xor ax, ax
    rep stosw
    mov si, 0x420
    xms 11
    mov byte ptr [0x32c], '8'
    mov dx, [0x424]
    xms 10
    push ds
    pop es
    cld
    mov byte ptr [0x32c], '9'
    mov si, 0x1000
    mov di, 0x8000
    mov cx, 0x3000
    repe cmpsw
    jne fail
    mov si, 0x8000
    call digest
    mov dx, 0x310
    mov ah, 9
    int 0x21
    mov ax, 0x4c00
    int 0x21
fail:
    mov dx, 0x320
    mov ah, 9
    int 0x21
    mov ax, 0x4c01
    int 0x21
digest:
    mov eax, 2166136261
    mov cx, 0x6000
1:  xor al, [si]
    inc si
    imul eax, eax, 16777619
    loop 1b
    cmp eax, EXPECTED
    jne fail
    ret
    .org 0x200
    .asciz "RSDATA.BIN"
    .org 0x210
    .ascii "RS XMS OK\r\n$"
    .org 0x220
    .ascii "RS XMS FAIL 1\r\n$"
    .org 0x310
    .long 0x6000              /* byte count, conventional -> extended */
    .short 0, 0x1000, 0, 0
    .long 0xe000
    .long 0x6000              /* extended -> conventional */
    .short 0
    .long 0xe000
    .short 0, 0x8000, 0
