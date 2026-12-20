/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
.intel_syntax noprefix
.text
.globl _run_x86
_run_x86:
    push rbp
    push rbx
    mov r8, rdi
    mov ebp, esi
    lea rsi, [r8+16]
    mov eax, [r8]
    mov ebx, [r8+4]
    mov edx, [r8+8]
    mov edi, [r8+12]
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING) || defined(DOT)
    movdqu xmm0, [r8+32]
    movdqu xmm2, [r8]
#endif
#if defined(FLOATING) || defined(DOT)
#include "float.inc"
#endif
group:
    mov ecx, 65536
    .p2align 5
kernel:
#include "loop.inc"
    sub ebp, 1
    jnz group
    mov [r8], eax
    mov [r8+4], ebx
    mov [r8+8], edx
    mov [r8+12], edi
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING) || defined(DOT)
    movdqu [r8+32], xmm0
#endif
    pop rbx
    pop rbp
    ret
