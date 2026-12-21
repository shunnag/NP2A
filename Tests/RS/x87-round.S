/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Use the same checks and integer-generated table on the PC-98, in
 * a QEMU TCG ROM and in a Win32 process with a user-mode FPU. */
#ifdef _WIN32
.intel_syntax noprefix
.text
.set @feat.00, 1
.globl _check_rounds
_check_rounds:
    push ebp
    push ebx
    push edi
    push esi
    mov esi, [esp+20]
    sub esp, 28
    mov ebp, esp
    fnstcw [ebp+24]
#else
#include "Work/boot.inc"
    mov eax, cr0
    and eax, -13
    mov cr0, eax
#endif
    fninit
#ifdef TCG
    mov al, 'S'
    out 0xe9, al
#endif
    mov edi, 0xbad00000
#ifndef _WIN32
    mov esi, 0x10200
    mov ebp, 0x40000
#endif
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
#ifdef TCG
    /* The QEMU-only extension lives directly in the BIOS ROM. Run the
       exact Win32 and CPU Lab kernel, and pack the mode and error into the low two bytes. */
    mov esi, 0xf0000 + PAIR_ANSWERS
    mov ebx, 0xf0000 + PAIR_CODE
    mov edi, 0xbad10000
pair_mode:
    push 2
    push esi
    call ebx
    add esp, 8
    test eax, eax
    jz 1f
    or edi, eax
    jmp failed
1:  add esi, 20
    add edi, 0x100
    cmp edi, 0xbad10c00
    jb pair_mode
#endif
    mov edi, 0x52539821
failed:
#ifdef _WIN32
    fninit
    fldcw [ebp+24]
    mov eax, edi
    lea esp, [ebp+28]    /* a failing check can leave a return address */
    pop esi
    pop edi
    pop ebx
    pop ebp
    ret
#else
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
#endif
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
#ifndef _WIN32
    .org 512
#endif
