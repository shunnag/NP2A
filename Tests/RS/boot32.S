/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Read a flat, zero-extended program from a PC-98 2HD disk. The staging
 * buffer (20000h..8ffffh) is below the text and graphics apertures.
 */
.intel_syntax noprefix
.text
.code16
    cli
    cld
    mov ax, 0x1000
    mov ss, ax
    mov sp, 0xe000
    mov ax, 0x1900
    mov ds, ax
    mov es, ax
    xor di, di
    xor ax, ax
    mov cx, 0x1800
    rep stosw
    mov dword ptr [0], 0x78869821
    mov di, 0x2000
    mov si, 1
load:
    mov [4], si
    mov es, di
    mov ax, si
    mov bl, 8
    div bl
    mov dl, ah
    inc dl
    mov dh, al
    and dh, 1
    shr al, 1
    mov cl, al
    mov ch, 3
    xor bp, bp
    mov bx, 1024
    mov ax, 0x5690                /* seek + MFM read */
    pusha
    push ds
    sti
    int 0x1b
    cli
    pop ds
    mov [6], ah
    popa
    jc bad
    add di, 64
    inc si
    cmp si, SECTORS
    jbe load
    mov byte ptr [7], 1
    xor ax, ax
    out 0xf2, al
    mov ax, 0x1fc0
    mov ds, ax
    lgdt [0x118]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fd40
    .short 8
bad:
    mov byte ptr [7], 255
    hlt
    jmp bad

    .org 0x100
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x1fd00
    .org 0x140
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x1e000
    cld
    mov edi, 0xa0000
    mov eax, 0x00200020
    mov ecx, 1000
    rep stosd
    mov edi, 0xa2000
    mov eax, 0x00e100e1
    mov ecx, 1000
    rep stosd
#if KERNEL_ENTRY >= 0x100000
    mov esi, 0x20000
    mov edi, 0x100000
    mov ecx, SECTORS * 256
    rep movsd
#endif
    mov byte ptr [0x19007], 2
    mov eax, KERNEL_ENTRY
    jmp eax
