/*
 * NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Boot one body through two CS:IP pairs. In V86, GS writes to the
 * physical code page through a distinct, writable virtual mapping.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    push cs
    pop ds
    mov ax, 0x2600
    mov es, ax
    mov dword ptr es:[0], 0xbad40000
    mov ax, 0x3200
    mov es, ax
    mov si, 0x200
    mov di, 0x100
    mov cx, 256
    rep movsw
#ifdef V86REGIONS
    xor al, al
    out 0xf2, al
    lgdt [0x90]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fca0
    .short 8
    .org 0x70
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff, 0x000089029000007e
    .short 31
    .long 0x1fc70
    .org 0xa0
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x70000
    xor eax, eax
    mov edi, 0x40000
    mov ecx, 2048
    rep stosd
    mov dword ptr [0x40000], 0x41007
    mov edi, 0x41000
    mov eax, 7
    mov ecx, 1024
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x41188], 0x32007
    mov ax, 24
    ltr ax
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    push 0x6200
    push 0x2600
    push 0x5100
    push 0x5200
    push 0x6000
    push 0xf800
    push 0x23002
    push 0x3200
    push 0x100
    iretd
#else
    mov gs, ax
    mov ax, 0x6000
    mov ss, ax
    mov sp, 0xf800
    mov ax, 0x2600
    mov fs, ax
    mov ax, 0x5100
    mov ds, ax
    mov ax, 0x5200
    mov es, ax
    .byte 0xea
    .word 0x100, 0x3200
#endif
.code16
    .org 0x200
body:
    xor si, si
    xor di, di
    mov word ptr fs:[4], 0
    mov word ptr [si], 2
    mov word ptr es:[di], 7
    mov bx, 0x700
    xor ax, ax
    mov cx, 16384
    .byte 0x9a
    .word 0x100 + (entry - body), 0x3200
    cmp ax, 0xc000
    jne fail
    cmp word ptr gs:[bx], 9
    jne fail

    /* Same entry near the end of another segment. Change ES too,
       while keeping the physical code and all its bytes identical. */
    push ds
    pop es
    mov cx, 8192
    .byte 0x9a
    .word 0xff00 + (entry - body), 0x2220
    cmp ax, 0x2000
    jne fail
    cmp word ptr gs:[bx], 4
    jne fail

    /* The next store replaces the immediate of ADD, before it can
       execute. A cached path must leave on the write and re-decode. */
    .byte 0xbb
    .word 0x100 + (constant - body)
    mov cx, 1
    .byte 0x9a
    .word 0x100 + (entry - body), 0x3200
    cmp ax, 0x2004
    jne fail
    cmp word ptr fs:[4], 2
    jne fail
    cmp sp, 0xf800
    jne fail
    mov dword ptr fs:[0], 0x52539821
1:  jmp 1b
fail:
    mov word ptr fs:[0], ax
1:  jmp 1b
    .org 0x280
entry:
    mov dx, [si]
    add dx, es:[di]
    push dx
    .byte 0xe8                    /* force near 16-bit call */
    .word store - normal
normal:
    jmp target
alternate:
    inc word ptr fs:[4]
    jmp target
store:
    push bp
    mov bp, sp
    cmp cx, 129
    jne ordinary
    /* Change the actual near return IP on the guest stack after
       thousands of returns to normal. Only this iteration diverts. */
    .byte 0x83, 0x46, 2, (alternate - normal)
ordinary:
    mov dx, [bp+4]
    mov gs:[bx], dx
    pop bp
    .byte 0xc2, 2, 0               /* near 16-bit ret 2 */
target:
    .byte 0x05
constant:
    .word 3
    mov es:[di+2], ax
    dec cx
    jnz entry
    .byte 0xcb
