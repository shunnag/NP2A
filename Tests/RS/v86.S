/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Boot into paged VM86 in the HMA. Change permissions after warming the
 * exact same code and stack. #PF remaps one linear page to new RAM. */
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
    xor eax, eax
    xor di, di
    mov cx, 12
    rep stosw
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
    .short 0x7ff
    .long 0x28000
    .org 0xa0
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x70000
    mov edi, 0x40000
    xor eax, eax
    mov ecx, 2048
    rep stosd
    mov dword ptr [0x40000], 0x41007
    mov edi, 0x41000
    mov ecx, 1024
    mov eax, 7
1:  stosd
    add eax, 4096
    loop 1b
    lidt [0x1fc96]
    mov dword ptr [0x28068], 0x0008fe00
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28070], 0x0008fe90
    mov dword ptr [0x28074], 0x00018e00
    mov edi, 0x29000
    xor eax, eax
    mov ecx, 32
    rep stosd
    mov dword ptr [0x29004], 0x6b000
    mov dword ptr [0x29008], 16
    mov word ptr [0x29066], 0x80
    mov ax, 24
    ltr ax
    mov esi, 0x1ff00
    mov edi, 0x102000
    mov ecx, 64
    rep movsd
    mov word ptr [0x103000], 0x9821
    mov word ptr [0x52000], 0
    mov word ptr [0x53000], 0x5555
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    push 0              /* GS */
    push 0x2600         /* FS */
    push 0x5200         /* DS */
    push 0xffff         /* ES */
    push 0x6000         /* SS */
    push 0xf800
    push 0x23002        /* VM = 1, IF = 0, IOPL = 3 until HLT */
    push 0xffff
    push 0x2010
    iretd

    .org 0x200
gp:
    mov ax, 16
    mov ds, ax
    cmp dword ptr [esp], 0
    jne bad
    test dword ptr [esp+12], 0x20000
    je bad
    mov eax, [esp+4]
    cmp ax, 0x20d0
    jae flag_trap
    cmp ax, 0x2050
    jne 1f
    mov dword ptr [0x41148], 0x52005
    invlpg [0x52000]
skip:
    inc dword ptr [esp+4]
    jmp restore
1:  cmp ax, 0x2070
    jne bad
    add dword ptr [esp+4], 4
restore:
    inc dword ptr [0x26004]
    add esp, 4
    iretd
bad:
    mov dword ptr [0x26000], 0xbad1
1:  jmp 1b

flag_trap:
    cmp word ptr [esp+16], 0xf800
    jne bad
    cmp ax, 0x20d9
    jb skip
    jne bad
    test word ptr [esp+12], 0x3000
    jz skip
    and word ptr [esp+12], 0xcfff
    mov word ptr [esp+4], 0x20d0
    mov ecx, 1
    jmp restore

    .org 0x290
pf:
    mov ax, 16
    mov ds, ax
    mov eax, cr2
    cmp eax, 0x52000
    jne bad
    cmp word ptr [esp+4], 0x2025
    jne bad
    cmp dword ptr [esp], 7
    jne bad
    cmp bx, 65
    jne bad
    cmp word ptr [0x52000], 64
    jne bad
    mov dword ptr [0x41148], 0x53007
    invlpg [0x52000]
    inc dword ptr [0x26008]
    add esp, 4
    iretd

.code16
    .org 0x300
    jmp warm
begin:
    mov cx, 64
    xor di, di
    xor si, si
    jmp body
    .org 0x310
body:
    push ax
    mov bx, [di]
    inc bx
    nop
    mov [di], bx        /* FFFF:2025 */
    pop ax
    inc si
    dec cx
    jnz body
    cmp si, 64
    jne verify
    jmp trap
    .org 0x340
trap:
    cli                 /* FFFF:2050. Revoke writes, resume after CLI. */
    mov cx, 16
    jmp body
    .org 0x360
verify:
    mov ax, [0xffff]    /* FFFF:2070. Cross a segment limit. */
    nop
    cmp si, 80
    jne fail
    cmp word ptr [0], 80
    jne fail
    cmp word ptr es:[0x3010], 0x9821
    jne fail
    cmp word ptr fs:[4], 9
    jne fail
    cmp word ptr fs:[8], 1
    jne fail
    mov dword ptr fs:[0], 0x52539821
1:  jmp 1b
fail:
    mov dword ptr fs:[0], 0xbad2
1:  jmp 1b

    /* The first HLT enters ring 0, which lowers IOPL and retries the
       exact compiled blocks with no change to their code or pages.
       Each of five restricted opcodes must then raise #GP(0). */
    .org 0x3b0
warm:
    xor dx, dx
    mov cx, 64
    jmp flag_loop
    .org 0x3c0
flag_loop:
    pushf               /* FFFF:20D0 */
    popf
    cli
    inc dx
    dec bx
    sti
    cli
    loop flag_loop
    hlt                 /* FFFF:20D9 */
    cmp dx, 65
    jne fail
    jmp begin
