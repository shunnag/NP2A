/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The same protected-mode test runs as a PC-98 disk and a TCG ROM.
 * x87-round.py appends 12 independent expected answers at offset 512. */
#include "Work/boot.inc"
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    fninit
#ifdef TCG
    mov al, 'S'
    out 0xe9, al
#endif
    mov edi, 0xbad00000
    mov esi, 0x10200
    mov ebp, 0x40000
    mov dword ptr [ebp], 2
    mov dword ptr [ebp+4], 3
    mov dword ptr [ebp+8], 0x40200000   /* 2.5 */
    mov ebx, 12
next_mode:
    fldcw [esi]
    fnclex
    inc edi
    mov ecx, 5
1:  fild dword ptr [ebp]
    fsqrt
    fstp tbyte ptr [ebp+12]
    dec ecx
    jnz 1b
    call check
    fnclex
    inc edi
    mov ecx, 5
2:  fld1
    fchs
    fidiv dword ptr [ebp+4]
    fstp tbyte ptr [ebp+12]
    dec ecx
    jnz 2b
    call check
    inc edi
    fld dword ptr [ebp+8]
    fld st(0)
    fchs
    fistp word ptr [ebp+14]
    fistp word ptr [ebp+12]
    mov eax, [ebp+12]
    cmp eax, [esi+2]
    jne failed
    add esi, 6
    dec ebx
    jnz next_mode
    mov edi, 0x52539821
failed:
#ifdef TCG
    mov al, 'E'
    out 0xe9, al
    mov eax, edi
    .rept 4
    out 0xe9, al
    shr eax, 8
    .endr
    mov eax, 42
    out 0xf4, eax
#else
    mov [0x26000], edi
#endif
    hlt
    jmp failed
check:
    fnstsw ax
    and ax, 0x38ff
    cmp ax, 0x20   /* empty stack, only PE raised */
    jne failed
    mov eax, [ebp+12]
    cmp eax, [esi+2]
    jne failed
    mov eax, [ebp+16]
    cmp eax, [esi+6]
    jne failed
    mov ax, [ebp+20]
    cmp ax, [esi+10]
    jne failed
    add esi, 10
    ret
    .org 512
