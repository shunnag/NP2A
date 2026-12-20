/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Trace a real-mode PC-9821 guest without clearing TF on handler return.
 * The IP/CX pairs also check the final iteration and instruction restart.
 */
.intel_syntax noprefix
.text
.code16
    cli
    cld
    mov al, 0xff
    out 2, al
    out 0x0a, al
    xor ax, ax
    mov es, ax
    mov word ptr es:[4], 0x280
    mov es:[6], cs
    mov ax, 0x6000
    mov ss, ax
    mov sp, 0xf800
    mov ax, 0x2600
    mov fs, ax
    mov dword ptr fs:[0], 0xbad00000
    mov ax, 0x3000
    mov ds, ax
    mov es, ax
    xor si, si
    xor di, di
    xor bx, bx
    mov dx, 0xa0
    mov cx, 4
    mov ax, ss
    jmp begin
    .org 0x5e
begin:
    push 0x102
    popf
    nop
    sti
    nop
    cli
    nop
    rep movsb
    mov cx, 3
    repe cmpsb
    mov cx, 2
    rep stosb
    mov cx, 2
    rep insb
    mov cx, 2
    mov dx, 0x5f
    rep outsb
    mov ss, ax
    nop
    push ss
    pop ss
    nop
    push 2
    popf
    nop
    push 0x102
    push cs
    push 0xa0
    iret
    .org 0xa0
    nop
    push 2
    push cs
    push 0xc0
    iret
    .org 0xc0
    nop
    cmp bx, 66
    jne failed
    /* No iteration when CX already equals zero. */
    push 0x102
    popf
    .byte 0xf3, 0xaa
    push 2
    popf
    cmp bx, 72
    jne failed
    mov dword ptr fs:[0], 0x52539821
failed:
    cli
    hlt
    jmp failed

    .org 0x280
trap:
    push bp
    mov bp, sp
    push eax
    mov eax, dr6
    test ax, 0x4000
    jz failed
    mov ax, [bp+2]
    test ah, ah
    jnz failed
    mov ah, cl
    mov fs:[bx+0x40], ax
    mov fs:[0], bx
    cmp ax, cs:[bx+0x320]
    jne failed
    add bx, 2
    pop eax
    pop bp
    iret

    .org 0x320
    /* First trap after the NOP following POPF. STI delays external
       interrupts only. CLI does not disable single stepping. */
    .byte 0x63,4, 0x64,4, 0x65,4, 0x66,4, 0x67,4
    .byte 0x67,3, 0x67,2, 0x67,1, 0x69,0
    .byte 0x6c,3, 0x6c,2, 0x6c,1, 0x6e,0
    .byte 0x71,2, 0x71,1, 0x73,0
    .byte 0x76,2, 0x76,1, 0x78,0
    .byte 0x7b,2, 0x7e,2, 0x7e,1, 0x80,0
    /* MOV SS and POP SS defer delivery past one instruction. */
    .byte 0x83,0, 0x84,0, 0x86,0, 0x88,0, 0x89,0
    .byte 0xa1,0, 0xa3,0, 0xa4,0, 0xa7,0, 0xc0,0
    .byte 0xcc,0, 0xce,0, 0xcf,0
