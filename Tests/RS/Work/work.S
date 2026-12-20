/*
 * Fixed-work PC-9821 diagnostic for comparisons on different hosts.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * No disk writes, ROM dependencies, timer or system calls after entry.
 * GROUPS timed groups of 65536 iterations, plus one warm-up group.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    push cs
    pop ds
    mov ax, 0x1000
    mov es, ax
    mov ss, ax
    mov sp, 0xf000
    xor si, si
    xor di, di
    mov cx, 512
    rep movsw
    .byte 0xea
    .word 0x40, 0x1000
    .org 0x40
    push cs
    pop ds
#if !defined(TCG)
    out 0xf2, al
#endif
    lgdt [0x78]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x10080
    .short 8
    .org 0x60
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x10060
    .org 0x80
.code32
    mov ax, 16
    mov ss, ax
    mov esp, 0x70000
    mov ds, ax
    mov es, ax
#if !defined(TCG)
    mov edi, 0xa0000
    mov eax, 0x00200020
    mov ecx, 1000
    rep stosd
    mov edi, 0xa2000
    mov eax, 0x00e100e1
    mov ecx, 1000
    rep stosd
    mov esi, 0x10350
    mov edi, 0xa0144
    call text
    mov esi, 0x103a0
    mov edi, 0xa0284
    call text
#endif
    mov dword ptr [0x26000], 0x52530000
    mov dword ptr [0x26004], 0
    mov esi, 0x28000
    mov eax, 0x139ac574
    mov ebx, 0x9bb80395
    mov edx, 0x681dbb27
    mov edi, 0x52685201
    mov [esi], eax
    mov [esi+4], ebx
    mov [esi+8], edx
    mov [esi+12], edi
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING)
    mov ecx, cr0
    and ecx, -13
    mov cr0, ecx
    mov ecx, cr4
    or ecx, 0x200
    mov cr4, ecx
    movdqu xmm2, [esi]
    pxor xmm0, xmm0
#endif
#if defined(FLOATING)
#include "float.inc"
#endif
    mov ebp, GROUPS + 1
group:
    mov ecx, 65536
    jmp kernel
text:
    xor eax, eax
1:  lodsb
    test al, al
    je 2f
    stosw
    jmp 1b
2:  ret

    .org 0x200
kernel:
#include "loop.inc"
    inc dword ptr [0x26000]
    sub ebp, 1
#if defined(TCG)
    // Timestamp on the host. Port E9 is QEMU's synchronous debug console.
    jz 1f
    cmp ebp, GROUPS
    jne group
    push eax
    mov al, 'S'
    out 0xe9, al
    pop eax
    jmp group
1:  push eax
    mov al, 'E'
    out 0xe9, al
    pop eax
#else
    jnz group
#endif
    mov [0x26010], eax
    mov [0x26014], ebx
    mov [0x26018], edx
    mov [0x2601c], edi
    mov edi, 0x26020
    mov ecx, 4
    rep movsd
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING)
    movdqu [0x26030], xmm0
#endif
    mov esi, 0x26010
    mov ecx, 8
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING)
    mov ecx, 12
#endif
    mov edx, 0x98210198
1:  lodsd
    rol edx, 5
    xor edx, eax
    loop 1b
#if defined(TCG)
    mov [0x2600c], edx
    mov esi, 0x2600c
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING)
    mov ecx, 52
#else
    mov ecx, 36
#endif
2:  lodsb
    out 0xe9, al
    loop 2b
    mov eax, 42
    out 0xf4, eax
    hlt
    .org 0xfff0
    .byte 0xea
    .word 0, 0xf000
    .org 0x10000
#else
    mov esi, 0x103b0
    cmp edx, EXPECTED
    je 2f
    mov esi, 0x103c0
2:  mov edi, 0xa0284
    call text
    mov ebx, edx
    mov ecx, 8
3:  rol ebx, 4
    mov eax, ebx
    and eax, 15
    cmp eax, 10
    jb 4f
    add eax, 7
4:  add eax, 48
    stosw
    loop 3b
    mov [0x26004], edx
    mov dword ptr [0x26008], 0x9821
5:  hlt
    jmp 5b
    .org 0x350
    .ascii "NP2A-RS    PC-9821    /    "
#if defined(INTEGER)
    .ascii "Integer"
#elif defined(RAM)
    .ascii "RAM"
#elif defined(BRANCH)
    .ascii "Signed branch"
#elif defined(FLOATING)
    .ascii "Float + sqrt (SSE)"
#elif defined(SHUFFLE)
    .ascii "SSSE3 + SSE4.1"
#elif defined(PIXELS)
    .ascii "Packed pixels (SSE2)"
#endif
#define STR1(x) #x
#define STR(x) STR1(x)
    .ascii "    /    "
    .ascii STR(GROUPS)
    .asciz " + 1"
    .org 0x3a0
    .asciz "Running..."
    .org 0x3b0
    .asciz "OK    "
    .org 0x3c0
    .asciz "FAIL  "
    .org 0x3fe
    .word 0xaa55
#endif
