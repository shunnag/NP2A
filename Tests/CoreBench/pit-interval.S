/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Shorten the current dispatch with a PIT one-shot. RDTSC directly
 * after the write must not run ahead of a later RDTSC past its expiry. */
.intel_syntax noprefix
.text
.code16
    cli
    mov ax, 0x2600
    mov ds, ax
    mov dword ptr [0], 0xbad00001
    mov si, 64
again:
    mov al, 0x30
    out 0x77, al
    mov al, 16
    out 0x71, al
    xor al, al
    out 0x71, al
    rdtsc
    mov ebx, eax
    mov edi, edx
    mov cx, 512
1:  dec cx
    jnz 1b
    rdtsc
    sub eax, ebx
    sbb edx, edi
    js backwards
    or eax, edx
    jz stop
    dec si
    jnz again
    mov dword ptr [0], 0x98210001
    jmp stop
backwards:
    mov [0], eax
stop:
    hlt
    jmp stop
