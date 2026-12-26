/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * PC-98 ITF resets the CPU before this boot sector starts. The TSC must
 * not borrow the rest of that slice and wrap while the guest is live. */
.intel_syntax noprefix
.text
.code16
    cli
    mov ax, 0x2600
    mov ds, ax
    mov dword ptr [0], 0xbad00001
    rdtsc
    test edx, edx
    jne stop
    mov ebx, eax
    inc dword ptr [0]
    mov si, 12
again:
    mov cx, 10000
1:  dec cx
    jnz 1b
    rdtsc
    test edx, edx
    jne stop
    cmp eax, ebx
    jbe stop
    mov ebx, eax
    dec si
    jnz again
    mov dword ptr [0], 0x52539821
stop:
    hlt
    jmp stop
