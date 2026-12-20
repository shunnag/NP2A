/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Same encodings on the 80386 and newer virtual CPU. Deliberate
 * differences are checked by the guest, including fault restart IP. */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    mov ax, 0x2600
    mov fs, ax
    mov dword ptr fs:[0], 0xbad38600
    xor ax, ax
    mov es, ax
    mov word ptr es:[0x18], 0x60
    mov word ptr es:[0x1a], cs
    mov word ptr es:[0x30], 0x70
    mov word ptr es:[0x32], cs
    mov word ptr es:[0x34], 0x80
    mov word ptr es:[0x36], cs
    mov word ptr es:[0], 0x90
    mov word ptr es:[2], cs
    mov ax, 0x6000
    mov ss, ax
    mov esp, 0xf000
    mov ax, 0x3000
    mov ds, ax
    jmp run
    .org 0x60
    cmp word ptr fs:[6], 6
    jne failed
    jmp fault
    .org 0x70
    cmp word ptr fs:[6], 12
    jne failed
    jmp fault
    .org 0x80
    cmp word ptr fs:[6], 13
    jne failed
    jmp fault
    .org 0x90
    cmp word ptr fs:[6], 0
    jne failed
fault:
    push bp
    mov bp, sp
    push ax
    mov ax, fs:[8]
    cmp ax, [bp+2]
    jne failed
    mov ax, fs:[10]
    mov [bp+2], ax
    mov word ptr fs:[6], 0xffff
    pop ax
    pop bp
    iret
failed:
    cli
    hlt
    jmp failed

.macro expect vec, fault, resume
    inc word ptr fs:[0]
    mov word ptr fs:[6], \vec
    .byte 0x64, 0xc7, 0x06
    .word 8, \fault - start
    .byte 0x64, 0xc7, 0x06
    .word 10, \resume - start
.endm
run:
    /* LOCK MOV must not retire in either profile. */
    mov ax, 0x13
    expect 6, bad_lock, locked
bad_lock:
    .byte 0xf0, 0x89, 0xd8
    jmp failed
locked:
    cmp ax, 0x13
    jne failed
#ifdef I386
    expect 6, bad_id, no_id
bad_id:
    cpuid
    jmp failed
no_id:
    expect 6, bad_tsc, no_tsc
bad_tsc:
    rdtsc
    jmp failed
no_tsc:
    expect 6, bad_swap, no_swap
bad_swap:
    bswap eax
    jmp failed
no_swap:
    expect 6, bad_tlb, no_tlb
bad_tlb:
    invlpg [bx]
    jmp failed
no_tlb:
    expect 6, bad_cmov, no_cmov
bad_cmov:
    cmovz bx, ax
    jmp failed
no_cmov:
#else
    mov eax, 1
    cpuid
    and ax, 0xf00
    cmp ax, 0x600
    jne failed
#endif
    inc word ptr fs:[0]
    /* SIB without index, distinct bases, offsets and SS default.
       Repeat until the loop can be translated. */
    mov eax, 0x40
    mov esp, 0x1000
    mov word ptr ds:[0x40], 0x1111
    mov word ptr ds:[0x100], 0x2222
    mov word ptr ss:[0x1000], 0x3333
    mov word ptr ss:[0x2000], 0x4444
    mov cx, 0x4000
sib:
    .byte 0x67, 0x8b, 0x14, 0xa0 /* mov dx, [eax,none*4] */
    .byte 0x67, 0x8b, 0x34, 0x64 /* mov si, [esp,none*2] */
    dec cx
    jnz sib
#ifdef I386
    cmp dx, 0x2222
    jne failed
    cmp si, 0x4444
#else
    cmp dx, 0x1111
    jne failed
    cmp si, 0x3333
#endif
    jne failed
    .byte 0x67, 0x8f, 0x04, 0x64 /* pop [esp,none*2] */
#ifdef I386
    cmp word ptr ss:[0x2004], 0x3333
#else
    cmp word ptr ss:[0x1002], 0x3333
#endif
    jne failed
    inc word ptr fs:[0]
    mov ax, 0xa501
    mov bx, 1
    shld bx, ax, 20
#ifdef I386
    cmp bx, 0x501a
#else
    cmp bx, 0x5010
#endif
    jne failed
    mov cl, 20
    mov word ptr [0x120], 0
    shrd word ptr [0x120], ax, cl
#ifdef I386
    cmp word ptr [0x120], 0x1a50
#else
    cmp word ptr [0x120], 0x0a50
#endif
    jne failed
    inc word ptr fs:[0]
    mov esp, 0x1234f000
    .byte 0x66, 0x60
    mov dword ptr ss:[0xefec], 0xabcd5678
    .byte 0x66, 0x61
#ifdef I386
    cmp esp, 0xabcdf000
#else
    cmp esp, 0x1234f000
#endif
    jne failed
    mov word ptr [0xfffe], 0x4f4b
    mov word ptr [0], 0x2560
#ifdef I386
    .byte 0xc4, 0x3e, 0xfe, 0xff /* les di, [0xfffe] */
    cmp di, 0x4f4b
    jne failed
    mov ax, es
    cmp ax, 0x2560
    jne failed
#else
    expect 13, bad_pair, after_pair
bad_pair:
    .byte 0xc4, 0x3e, 0xfe, 0xff
    jmp failed
after_pair:
#endif
    /* The fault is on the slot above saved SP. Writes completed
       before that slot differ between the two processors. */
    mov edi, 0x75643321
    mov dword ptr ss:[0xffee], 0
    mov esp, 14
    expect 12, save_all, after_save
save_all:
    .byte 0x66, 0x60
    jmp failed
after_save:
    cmp sp, 14
    jne failed
#ifdef I386
    cmp dword ptr ss:[0xffee], 0x75643321
#else
    cmp dword ptr ss:[0xffee], 0
#endif
    jne failed
    mov dword ptr ss:[0xfff9], 0x56347213
    mov esp, 0xfff9
    expect 12, load_all, after_load
load_all:
    .byte 0x66, 0x61
    jmp failed
after_load:
    cmp sp, 0xfff9
    jne failed
#ifdef I386
    cmp edi, 0x56347213
#else
    cmp edi, 0x75643321
#endif
    jne failed
    /* Visible 386 IDIV overflow erratum on opposite signs.
       Newer generations report #DE. Division by zero always faults. */
    mov ax, 0x741e
    mov cl, 0x98
#ifdef I386
    idiv cl
    cmp ax, 0x1e80
    jne failed
#else
    expect 0, idiv_over, overflow
idiv_over:
    idiv cl
    jmp failed
overflow:
    cmp ax, 0x741e
    jne failed
#endif
    mov ax, 0xbc2e
    xor cx, cx
    expect 0, div_zero, zero
div_zero:
    div cl
    jmp failed
zero:
#ifdef I386
    pushf
    pop dx
    and dx, 0x8d5
    cmp dx, 4
    jne failed
#endif
    cmp ax, 0xbc2e
    jne failed
#ifdef I386
    inc word ptr fs:[0]
    mov cl, 16
    mov di, 0x2000
carry_loop:
    mov ah, 1
    shl ah, cl
    jnc failed
    jno failed
    mov al, 0x80
    shr al, 24
    pushf
    pop dx
    and dx, 0x8d5
    cmp dx, 0x55
    jne failed
    mov bx, 0x4000
    bt bx, 0
    jno failed
    mov bx, 0x8000
    rol bx, 2
    jo failed
    dec di
    jnz carry_loop
    mov ax, 0x607a
    aaa
    jno failed
    jns failed
    cmp ax, 0x6100
    jne failed
    mov ax, 1
    bsr dx, ax
    jno failed
    jc failed
    jz failed
    or dx, dx
    jnz failed
    bsf ax, dx
    jnz failed
    cmp ax, 1
    jne failed
    /* Same signed product, different final partial flags. */
    mov bx, 106
    imul ax, bx, -96
    pushf
    pop dx
    cmp ax, 0xd840
    jne failed
    and dx, 0x8d5
    cmp dx, 0x90
    jne failed
    mov ax, -96
    imul ax, bx
    pushf
    pop dx
    and dx, 0x8d5
    cmp dx, 0x80
    jne failed
    mov di, 0x4000
mul_loop:
    xor ax, ax
    imul ax, bx, 1
    setz dl
    sub di, 1
    jnz mul_loop
    test dl, dl
    jnz failed
#endif
    mov dword ptr fs:[0], 0x52539821
    jmp failed
