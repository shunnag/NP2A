/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Independent 32-bit guest with no emulation helpers linked into it.
 * Output 2 bytes (exceptions, Boolean) for each input and predicate. */
#define TCG
#include "Work/boot.inc"
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x200
    mov cr4, eax
    mov al, 'S'
    out 0xe9, al
    mov al, 'E'
    out 0xe9, al
    mov ebp, 0x40000
    mov dword ptr [ebp], 0x1f80
.macro compare value, offset, run
    mov eax, 1
    movd xmm0, eax
    pxor xmm1, xmm1
    movups [ebp+8], xmm1
    mov dword ptr [ebp+8+\offset], \value
    movups xmm1, [ebp+8]
    call \run
    movaps xmm2, xmm1
    movaps xmm1, xmm0
    movaps xmm0, xmm2
    call \run
.endm
    compare 0x7fc00001, 0, compare_s
    compare 0x7f800001, 0, compare_s
    compare 0x3f800000, 0, compare_s
    compare 0x7ff80001, 4, compare_d
    compare 0x7ff00001, 4, compare_d
    compare 0x3ff00000, 4, compare_d
    mov eax, 42
    out 0xf4, eax
    hlt
.macro group inst
    .irp k,0,1,2,3,4,5,6,7
    movaps xmm2, xmm0
    ldmxcsr [ebp]
    \inst xmm2, xmm1, \k
    stmxcsr [ebp+4]
    mov eax, [ebp+4]
    and al, 63
    out 0xe9, al
    movd eax, xmm2
    out 0xe9, al
    .endr
    ret
.endm
compare_s:
    group cmpss
compare_d:
    group cmpsd
    .org 1024
    .org 0xfff0
    .byte 0xea
    .word 0, 0xf000
    .org 0x10000
