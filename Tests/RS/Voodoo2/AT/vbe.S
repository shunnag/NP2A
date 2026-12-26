// FreeDOS(98) test guest only. Tiny real-mode VBE 1.2 shim for an
// indexed 64 KiB bank, backed by the temporary AT compatibility device.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
.intel_syntax noprefix
.text
.code16
start:
    mov ax, 0x3510
    int 0x21
    mov word ptr [0x400], bx
    mov word ptr [0x402], es
    mov word ptr [0x404], 3
    mov ax, 0x2510
    mov dx, 0x140
    int 0x21
    mov ax, 0x3100
    mov dx, 0x48
    int 0x21
.org 0x40
    cmp ah,0x4f
    je vbe
    cmp ax,0x1012
    je palette
    cmp ah,0x0f
    jne chain
    mov ax,0x5003
    mov bh,0
    iret
chain:
    .byte 0x2e,0xff,0x2e
    .short 0x0400
palette:
    push ax
    push si
    push cx
    push dx
    push ds
    push es
    pop ds
    mov si,dx
    mov dx,0x3c8
    mov al,bl
    out dx,al
    inc dx
    cmp cx,256
    ja paldone
    imul cx,cx,3
    cld
    rep outsb
paldone:
    pop ds
    pop dx
    pop cx
    pop si
    pop ax
    iret
vbe:
    cmp al,0
    je info
    cmp al,1
    je modeinfo
    cmp al,2
    je setmode
    cmp al,3
    je getmode
    cmp al,5
    je setbank
fail:
    mov ax,0x014f
    iret
info:
    push di
    push cx
    cld
    mov cx,128
    xor ax,ax
    rep stosw
    pop cx
    pop di
    mov dword ptr es:[di],0x41534556
    mov word ptr es:[di+4],0x102
    mov word ptr es:[di+6],0x430
    mov word ptr es:[di+8],cs
    mov word ptr es:[di+14],0x410
    mov word ptr es:[di+16],cs
    mov word ptr es:[di+18],16
    jmp good
modeinfo:
    push di
    push cx
    cld
    mov cx,128
    xor ax,ax
    rep stosw
    pop cx
    pop di
    mov word ptr es:[di+0],0x001b
    mov byte ptr es:[di+2],7
    mov word ptr es:[di+4],64
    mov word ptr es:[di+6],64
    mov word ptr es:[di+8],0xa000
    mov word ptr es:[di+12],0x3c0
    mov word ptr es:[di+14],cs
    mov word ptr es:[di+22],0x1008
    mov word ptr es:[di+24],0x0801
    mov word ptr es:[di+26],0x0401
    mov byte ptr es:[di+28],64
    cmp cx,0x100
    jb fail
    cmp cx,0x101
    ja more
    mov word ptr es:[di+16],640
    mov word ptr es:[di+18],640
    mov word ptr es:[di+20],400
    je high
    jmp good
high:
    mov word ptr es:[di+20],480
    jmp good
more:
    cmp cx,0x103
    jne big
    mov word ptr es:[di+16],800
    mov word ptr es:[di+18],800
    mov word ptr es:[di+20],600
    jmp good
big:
    cmp cx,0x105
    jne fail
    mov word ptr es:[di+16],1024
    mov word ptr es:[di+18],1024
    mov word ptr es:[di+20],768
    jmp good
setmode:
    mov ax,bx
    and ax,0x7fff
    cmp ax,0x100
    jb simple
    cmp ax,0x101
    jbe matched
    cmp ax,0x103
    je matched
    cmp ax,0x105
    jne fail
    jmp matched
simple:
    cmp ax,0x13
    je matched
    cmp ax,3
    jne fail
matched:
    mov word ptr cs:[0x404],ax
    mov word ptr cs:[0x406],0
    push dx
    mov dx,0x1ce
    out dx,ax
    pop dx
    jmp good
getmode:
    mov bx,word ptr cs:[0x404]
good:
    mov ax,0x004f
    iret
setbank:
    .byte 0x0e
    push 0x3b0
    .byte 0x0e
    push 0x3c0
    .byte 0xcb
.org 0x2b0
    iret
.org 0x2c0
    cmp bx,0x0100
    jne wb
    mov dx,word ptr cs:[0x406]
    jmp bank_ok
wb:
    or bx,bx
    jnz badbank
    cmp dx,16
    jae badbank
    mov word ptr cs:[0x406],dx
    push dx
    mov ax,dx
    mov dx,0x1cf
    out dx,ax
    pop dx
bank_ok:
    mov ax,0x004f
    .byte 0xcb
badbank:
    mov ax,0x014f
    .byte 0xcb
.org 0x300
    .short 0,0,3,0
.org 0x310
    .short 0x100,0x101,0x103,0x105,0xffff
.org 0x330
    .asciz "RS test VGA"
