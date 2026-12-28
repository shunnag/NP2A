/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * PC-9821 boot sector. Read RF from actual 32-bit exception frames.
 * PUSHFD would always return zero for this bit. Keep DR7 disabled
 * except for the final general-detect probes.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    push cs
    pop ds
    lgdt [0x58]
    lidt [0x5e]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fc70
    .word 8

    .org 0x40
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .word 23
    .long 0x1fc40
    .word 0x7ff
    .long 0x28000

.macro gate vector, handler
    .byte 0xc7, 5                /* mov dword ptr [IDT+8*vector], selector:IP */
    .long 0x28000 + 8*\vector, 0x8fc00 + (\handler - start)
    mov dword ptr [0x28004+8*\vector], 0x18e00
.endm
.macro expect target
    .byte 0xbd                   /* mov ebp, expected EIP */
    .long 0x1fc00 + (\target - start)
    inc dword ptr [0x26000]
.endm
    .org 0x70
.code32
    mov ax, 16
    mov ss, ax
    mov esp, 0x70000
    mov ds, ax
    mov es, ax
    mov dword ptr [0x26000], 0xbad00000
#ifdef RESUME_IRQ
    /* Run without TF so the fast REP paths and device scheduling
       participate. Allow a stale timer interrupt outside REP. */
    gate 8, timer
    mov al, 0xfe
    out 2, al
    mov al, 0x36
    out 0x77, al
    xor al, al
    out 0x71, al
    mov al, 8
    out 0x71, al
    xor ebp, ebp
    sti
    hlt
    cli
.macro begin_rep
    xor ebx, ebx
    mov ecx, 0xc000
    expect 1f
    sti
    nop
1:
.endm
.macro end_rep
    cli
    test ebx, ebx
    jz failed
    test ecx, ecx
    jnz failed
.endm
    mov edi, 0x30000
    begin_rep
    rep stosb
    end_rep
    mov esi, 0x30000
    mov edi, 0x40000
    begin_rep
    rep movsb
    end_rep
    mov esi, 0x30000
    mov edi, 0x40000
    begin_rep
    repe cmpsb
    end_rep
    xor esi, esi
    xor edi, edi
    begin_rep
    .byte 0x67, 0xf3, 0xa6       /* repe cmpsb with 16-bit SI, DI, CX */
    end_rep
    mov dword ptr [0x26000], 0x98210001
failed:
    cli
    hlt
    jmp failed
timer:
    cmp [esp], ebp
    jne outside
    cmp ecx, 0xc000
    jae outside
    test ecx, ecx
    jz failed
    test dword ptr [esp+8], 0x10000
    jz failed
    inc ebx
    jmp ack
outside:
    test dword ptr [esp+8], 0x10000
    jnz failed
ack:
    push eax
    mov al, 0x20
    out 0, al
    pop eax
    iretd
#else
    gate 0, divide
    gate 1, trace
    gate 3, breakpoint
    gate 6, invalid
    gate 13, protect
    gate 14, page

    /* Fault without an error code. Return to the same DIV with
       a valid divisor. The trap after DIV must no longer have RF. */
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    mov eax, 42
    expect retry
retry:
    div ecx
    cmp eax, 21
    jne failed
    expect resumed
    int3
resumed:
    cmp ebx, 2
    jne failed

    /* A software interrupt on the same vector is not a fault. */
    expect illegal
illegal:
    ud2
    expect software
    int 6
software:
    cmp ebx, 4
    jne failed

    /* Fault with an error code. Return directly onto a trap. */
    mov ax, 24
    expect bad_selector
bad_selector:
    .byte 0x8e, 0xd8             /* mov ds, ax without an operand prefix */
    int3
    cmp ebx, 6
    jne failed

    /* A trap between REP iterations resumes at the prefix with RF.
       The last iteration advances the saved PC and clears RF. */
    mov esi, 0x30000
    mov edi, 0x31000
    mov edx, 0x5f
    expect move
    mov ecx, 3
    push 0x102
    popfd
move:
    rep movsb
    expect compare
    sub esi, 3
    sub edi, 3
    mov ecx, 3
    push 0x102
    popfd
compare:
    repe cmpsb
    expect output
    mov ecx, 3
    push 0x102
    popfd
output:
    rep outsb
    cmp ebx, 15
    jne failed

    /* A REP condition can terminate the instruction with CX nonzero. */
    expect mismatch
    mov byte ptr [esi], 1
    mov byte ptr [edi], 2
    mov ecx, 3
    push 0x102
    popfd
mismatch:
    repe cmpsb
    cmp ecx, 2
    jne failed
    cmp ebx, 16
    jne failed

    /* Identity-map the first MiB. Resolve one missing read, then
       retry the load just as a demand-paged OS would. */
    expect load
    mov dword ptr [0x40000], 0x41003
    mov edi, 0x41000
    mov ecx, 256
    mov eax, 3
1:  stosd
    add eax, 0x1000
    loop 1b
    mov dword ptr [0x41600], 0
    mov dword ptr [0x30000], 0xfeed9821
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
load:
    mov eax, [0x180000]
    cmp eax, 0xfeed9821
    jne failed
    expect paged
    int3
paged:
    cmp ebx, 18
    jne failed

    /* General detect is a #DB fault, unlike the earlier TF traps.
       It clears GD, so the same MOV DR must succeed on retry. */
    gate 1, fault
    expect read_debug
    mov eax, 0x2400
    mov dr7, eax
read_debug:
    mov eax, dr6
    test eax, 0x2000
    jz failed
    expect write_debug
    mov eax, 0x2400
    mov dr7, eax
    mov eax, 0x314159
write_debug:
    mov dr0, eax
    mov eax, dr0
    cmp eax, 0x314159
    jne failed
    cmp ebx, 20
    jne failed
    cmp esp, 0x70000
    jne failed
    mov dword ptr [0x26000], 0x98210001
failed:
    cli
    hlt
    jmp failed

page:
    pop eax
    test eax, eax
    jnz failed
    mov eax, cr2
    cmp eax, 0x180000
    jne failed
    mov dword ptr [0x41600], 0x30003
    mov eax, cr3
    mov cr3, eax
    jmp fault
divide:
    mov ecx, 2
    jmp fault
invalid:
    cmp ebx, 3
    je breakpoint
    call check_fault
    add dword ptr [esp], 2
    iretd
protect:
    pop eax
    cmp eax, 24
    jne failed
    call check_fault
    add dword ptr [esp], 2
    add ebp, 3                   /* INT3 saves the following PC. */
    iretd
fault:
    call check_fault
    iretd
check_fault:
    cmp [esp+4], ebp
    jne failed
    test dword ptr [esp+12], 0x10000
    jz failed
    inc ebx
    ret
breakpoint:
    cmp [esp], ebp
    jne failed
    test dword ptr [esp+8], 0x10000
    jnz failed
    inc ebx
    iretd
trace:
    test dword ptr [esp+8], 0x100
    jz failed
    cmp ebx, 15
    je complete
    test ecx, ecx
    jnz fault
complete:
    add ebp, 2
    and dword ptr [esp+8], ~0x100
    jmp breakpoint
#endif
