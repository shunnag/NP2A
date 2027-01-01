/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Identical memory kernel to the PC-98 boot benchmark. Paged ring 3.
 * Every process sees the same address and has private physical memory.
 */
.intel_syntax noprefix
.text
.globl compute
compute:
    push esi
    push edi
    push ebx
    mov esi, [esp+16]
    mov eax, [esi]
    mov ebx, [esi+4]
    mov edx, [esi+8]
    mov edi, [esi+12]
    add esi, 16
    mov ecx, [esp+20]
    .p2align 5
kernel:
#define RAM 1
#include "loop.inc"
    mov [esi-16], eax
    mov [esi-12], ebx
    mov [esi-8], edx
    mov [esi-4], edi
    pop ebx
    pop edi
    pop esi
    ret
