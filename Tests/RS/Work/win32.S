/* Same 32-bit integer kernels as the PC-9821 boot disks, Win32 cdecl.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
.intel_syntax noprefix
.text
/* No exception handlers. Mark this object SafeSEH compatible. */
.set @feat.00, 1
.globl _run_x86
_run_x86:
    push ebp
    push ebx
    push edi
    push esi
    mov esi, [esp + 20]
    mov ebp, [esp + 24]
    mov eax, [esi]
    mov ebx, [esi + 4]
    mov edx, [esi + 8]
    mov edi, [esi + 12]
    add esi, 16
group:
    mov ecx, 65536
    .p2align 5
kernel:
#include "loop.inc"
    sub ebp, 1
    jnz group
    mov [esi - 16], eax
    mov [esi - 12], ebx
    mov [esi - 8], edx
    mov [esi - 4], edi
    pop esi
    pop edi
    pop ebx
    pop ebp
    ret

#if defined(BRANCH)
/* Skip this one test when a guest predates CPUID or CMOV. */
.globl _has_cmov
_has_cmov:
    push ebx
    pushfd
    pop ecx
    mov eax, ecx
    xor eax, 0x200000
    push eax
    popfd
    pushfd
    pop eax
    push ecx
    popfd
    xor eax, ecx
    and eax, 0x200000
    jz 1f
    xor eax, eax
    cpuid
    test eax, eax
    jz 1f
    mov eax, 1
    cpuid
    mov eax, edx
    and eax, 0x8000
1:  pop ebx
    ret
#endif
