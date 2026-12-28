/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * PC-9821 boot sector. Match linear instruction addresses with a
 * nonzero CS base. A code breakpoint is a fault: the instruction
 * must not have run yet and the handler sets RF to retry it once.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    mov al, 0xff
    out 2, al
    out 0x0a, al
    push cs
    pop ds
    lgdt [0x68]
    lidt [0x6e]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0xfc80
    .word 8

    .org 0x40
    .quad 0, 0x00cf9a010000ffff, 0x00cf92000000ffff
    .quad 0x0000890720000067, 0x0000890730000067
    .word 39
    .long 0x1fc40
    .word 0x7ff
    .long 0x28000

.macro address reg, target
    .byte 0xb8
    .long 0x1fc00 + (\target - start)
    mov \reg, eax
.endm
.macro expect target, bits
    inc dword ptr [0x26000]
    .byte 0xbd
    .long 0xfc00 + (\target - start)
    mov edx, \bits
.endm
    .org 0x80
.code32
    mov ax, 16
    mov ss, ax
    mov esp, 0x80000
    mov ds, ax
    mov es, ax
    mov dword ptr [0x26000], 0xbad00000
    .byte 0xc7, 5
    .long 0x28008, 0x8fc00 + (debug - start)
    mov dword ptr [0x2800c], 0x8e00
    xor ebx, ebx
    xor esi, esi
    xor eax, eax
    mov dr6, eax
    address dr0, first
    address dr1, first            /* disabled */
    address dr2, first            /* data only */
    address dr3, first
    expect first, 9
    mov eax, 0x01002491           /* local 0, global 3, GD */
    mov dr7, eax
first:
    inc esi
    cmp ebx, 1
    jne failed
    cmp esi, 1
    jne failed
    mov eax, dr7
    test eax, 0x2000
    jnz failed

    /* SS inhibits the next code breakpoint. STI does not. */
    address dr0, after_mov
    address dr1, after_pop
    address dr2, after_sti
    expect after_sti, 4
    mov eax, 0x415
    mov dr7, eax
    mov ax, 16
    mov ss, ax
after_mov:
    nop
    push ss
    pop ss
after_pop:
    nop
    sti
after_sti:
    cli
    cmp ebx, 2
    jne failed

    /* A long REP can return to the board many times. Only its first
       iteration earns an instruction breakpoint. The next IP can
       still break immediately after the final iteration. */
    address dr0, fill
    address dr1, filled
    expect fill, 1
    mov eax, 0x40a
    mov dr7, eax
    mov ecx, 0x10000
    mov edi, 0x30000
    mov eax, 0x13572468
fill:
    rep stosd
filled:
    nop
    cmp ebx, 4
    jne failed
    cmp edi, 0x70000
    jne failed
    cmp dword ptr [edi-4], eax
    jne failed
    cmp esp, 0x80000
    jne failed
    /* A task jump disarms the local slot even at the first opcode.
       A global breakpoint at the same address survives. */
    xor eax, eax
    mov edi, 0x72000
    mov ecx, 0x440
    rep stosd
    mov ax, 24
    ltr ax
    address dr0, task_entry
    address dr3, task_entry
    expect task_entry, 8
    mov edi, 0x73000
    mov [edi+0x20], ebp
    mov dword ptr [edi+0x24], 2
    mov [edi+0x30], edx
    mov [edi+0x34], ebx
    mov [edi+0x38], esp
    mov [edi+0x3c], ebp
    mov dword ptr [edi+0x48], 16
    mov dword ptr [edi+0x4c], 8
    mov dword ptr [edi+0x50], 16
    mov dword ptr [edi+0x54], 16
    mov eax, 0x481
    mov dr7, eax
    .byte 0xea
    .long 0
    .word 32
task_entry:
    nop
    cmp ebx, 5
    jne failed
    mov eax, dr7
    and eax, 0xff
    cmp eax, 0x80
    jne failed
    /* Suppressing the retry with RF must not suppress a pending
       single-step trap, even if the breakpoint is still armed. */
    address dr0, traced
    expect traced, 1
    xor esi, esi
    mov eax, 0x401
    mov dr7, eax
traced:
    inc esi
stepped:
    cmp ebx, 7
    jne failed
    cmp esi, 1
    jne failed
    address dr0, disabled
    xor eax, eax
    mov dr7, eax
disabled:
    nop
    mov dword ptr [0x26000], 0x98210001
failed:
    cli
    hlt
    jmp failed

debug:
    cmp [esp], ebp
    jne failed
    cmp word ptr [esp+4], 8
    jne failed
    test dword ptr [esp+8], 0x10000
    jnz failed
    push eax
    mov eax, dr6
    and eax, 0xe00f
    cmp eax, edx
    jne failed
    pop eax
    cmp ebx, 5
    je arm_step
    cmp ebx, 6
    je finish_step
    test ebx, ebx
    jne check_rep
    test esi, esi
    jnz failed
check_rep:
    cmp ebx, 2
    jne retry
    cmp ecx, 0x10000
    jne failed
    .byte 0xbd
    .long 0xfc00 + (filled - start)
    mov edx, 2
retry:
    inc ebx
    or dword ptr [esp+8], 0x10000
    iretd
arm_step:
    xor eax, eax
    mov dr6, eax
    .byte 0xbd
    .long 0xfc00 + (stepped - start)
    mov edx, 0x4000
    or dword ptr [esp+8], 0x100
    jmp retry
finish_step:
    test dword ptr [esp+8], 0x100
    jz failed
    and dword ptr [esp+8], ~0x100
    inc ebx
    iretd
