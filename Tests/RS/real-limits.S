/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Boot at 1FC0:0000. The same restart frames must be produced with
 * and without native lowering. No DOS, BIOS image or hard disk. */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    mov ax, 0x2600
    mov fs, ax
    mov dword ptr fs:[0], 0xbad09000
    mov word ptr fs:[4], 0
    xor ax, ax
    mov es, ax
    mov word ptr es:[0x30], 0x80
    mov word ptr es:[0x32], cs
    mov word ptr es:[0x34], 0x90
    mov word ptr es:[0x36], cs
    mov word ptr es:[0x14], 0xc0
    mov word ptr es:[0x16], cs
    mov ax, 0x6000
    mov ss, ax
    mov sp, 0xf800
    mov ax, 0x3000
    mov ds, ax
    mov ax, 0x5000
    mov es, ax
    jmp run

    .org 0x60
    .quad 0, 0x00cf92000000ffff
    .short 15
    .long 0x1fc60
    .org 0x80
ss_fault:
    cmp word ptr fs:[6], 12
    jne failed
    jmp frame
    .org 0x90
gp_fault:
    cmp word ptr fs:[6], 13
    jne failed
frame:
    push bp
    mov bp, sp
    push ax
    mov ax, fs:[8]
    cmp ax, [bp+2]
    jne failed
    mov ax, word ptr fs:[10]
    mov [bp+2], ax
    pop ax
    pop bp
    inc word ptr fs:[4]
    iret
    .org 0xc0
failed:
    cli
    hlt
    jmp failed

.macro expect vec, fault, resume
    inc word ptr fs:[0]
    mov word ptr fs:[6], \vec
    /* mov word ptr fs:[...], imm16. No linker relocations. */
    .byte 0x64, 0xc7, 0x06
    .word 8, \fault - start
    .byte 0x64, 0xc7, 0x06
    .word 10, \resume - start
.endm

run:
    /* Warm a 16-bit loop. The final access straddles FFFF. */
    expect 13, hot, stopped
    mov ax, 0x125a
    mov word ptr [0xffff-1], ax
    mov bx, 0xc001
    mov cx, 0x4000
again:
    .byte 0xe8
    .word hot - back
back:
    add bx, 2
    dec cx
    jne again
    jmp failed
hot:
    mov dx, [bx]
    inc di
    .byte 0xc3
stopped:
    add sp, 2   /* saved near return */
    cmp bx, 0xffff
    jne failed
    cmp cx, 0x2001
    jne failed
    cmp word ptr fs:[4], 1
    jne failed

    /* Address override with a physically mapped out-of-range offset. */
    expect 13, write, after_write
    mov esi, 0x20000
    mov word ptr es:[0], 0x3173
    stc
write:
    add word ptr [esi], 7
    jmp failed
after_write:
    jnc failed
    cmp word ptr es:[0], 0x3173
    jne failed
    expect 12, stack, after_stack
    mov ebp, 0xffff
stack:
    mov edx, [ebp]
    jmp failed
after_stack:
    cmp sp, 0xf800
    jne failed
    /* Both bounds must be in the segment even for AX < lower. */
    expect 13, both, after_both
    xor ax, ax
    mov bx, 0xfffe
both:
    .byte 0x62, 0x07   /* bound ax, [bx] */
    jmp failed
after_both:
    /* Seven dwords succeed before the first bad source. */
    expect 13, copy, after_copy
    mov dword ptr [0xfffc], 0x42012345
    mov dword ptr es:[0x1c], 0x51525354
    mov esi, 0xffe4
    mov edi, 0
    mov ecx, 11
copy:
    .byte 0x67, 0x66, 0xf3, 0xa5
    jmp failed
after_copy:
    cmp esi, 0x10000
    jne failed
    cmp edi, 28
    jne failed
    cmp ecx, 4
    jne failed
    cmp dword ptr es:[0x18], 0x42012345
    jne failed
    cmp dword ptr es:[0x1c], 0x51525354
    jne failed
    /* In the reverse direction a first straddling item cannot be
       part of a bulk comparison, even with room at lower addresses. */
    expect 13, scan, after_scan
    std
    mov edi, 0xffff
    mov ecx, 16
scan:
    .byte 0x67, 0xf2, 0xaf
    jmp failed
after_scan:
    cld
    cmp cx, 16
    jne failed
    cmp di, 0xffff
    jne failed
    cmp word ptr fs:[4], 6
    jne failed

    /* The HimemX sequence. Load wide DS and ES, clear CR0.PE and
       reload real selectors. Keep the limit but update the base. */
    inc word ptr fs:[0]
    mov word ptr fs:[6], 0
    lgdt cs:[0x70]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    mov bx, 8
    mov ds, bx
    mov es, bx
    and eax, -2
    mov cr0, eax
    mov bx, 0x1000
    mov ds, bx
    mov bx, 0x2000
    mov es, bx
    mov esi, 0x3a000
    mov edi, 0x2a000
    mov dword ptr [esi], 0x76543210
    cmp dword ptr es:[edi], 0x76543210
    jne failed
    mov dword ptr fs:[0], 0x52539821
    jmp failed
