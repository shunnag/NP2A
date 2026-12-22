/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * One CPL3 x87 worker, one interruptible kernel waiter. Give the two
 * CPUs independent page directories. Map a second linear view of RAM
 * to test writes that physically alias the waiter's input. */
    mov edi, esi
    shl edi, 12
    add edi, 0x38000
    mov edx, edi
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [edx], 0x87
    mov dword ptr [edx+4], 0x87
    mov dword ptr [edx+0xfec], 0xfec00083
    mov cr3, edx
    mov eax, cr4
    or eax, 16
    mov cr4, eax
    mov eax, cr0
    and eax, -13
    or eax, 0x80010000
    mov cr0, eax
    mov ebx, 0x26000
    cmp esi, MP_IDLE_FP
    je worker
    mov dword ptr [ebx+4], 0x1ffb0
    mov dword ptr [ebx+36], 0
    mov dword ptr [ebx+40], 0
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x82
    mov dword ptr [0xfee00380], 130049
    lea edi, [ebx+36]
    mov dword ptr [ebx+12], 1
again:
    lea ecx, [ebx+4]
    call dword ptr [ecx]
    pause
    sti
    nop
    nop
    cli
    cmp dword ptr [edi], 0
    je again
    rdtsc
    mov [ebx+16], eax
park:
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
worker:
    cmp dword ptr [ebx+12], 1
    jne worker
    fninit
    lgdt [0x1ffa8]
    mov ax, 0x23
    mov ds, ax
    mov es, ax
    push 0x23
    push 0x66000
    push 2
    push 0x1b
    push 0x1fef0
    iretd
    .org 0x2f0
    rdtsc
    mov [ebx+20], eax
    fld1
    fldz
    mov ecx, 24000
1:  fadd st(0), st(1)
    dec ecx
    jnz 1b
    fistp dword ptr [ebx+24]
    rdtsc
    mov [ebx+44], eax
#ifdef ALIAS_INPUT
    lea edi, [ebx+0x400024]
#else
    lea edi, [ebx+0x400028]
#endif
    mov ecx, 24000
2:  fild dword ptr [edi]
    fadd st(0), st(1)
    fistp dword ptr [edi]
    dec ecx
    jnz 2b
    rdtsc
    mov [ebx+48], eax
#ifndef ALIAS_INPUT
    mov dword ptr [ebx+36], 1
#endif
3:  cmp dword ptr [ebx+16], 0
    je 3b
    mov dword ptr [ebx], 0x52539821
4:  jmp 4b
    .org 0x380
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .quad 0x00cffa000000ffff, 0x00cff2000000ffff
    .short 39
    .long 0x1ff80
    .org 0x3b0
    mov edx, [ebx+8]
    ret
    .org 0x3d0
    rdtsc
    mov [ebx+8], eax
    mov dword ptr [0xfee000b0], 0
    iretd
