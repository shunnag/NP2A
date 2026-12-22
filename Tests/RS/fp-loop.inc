/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * A late underflow, after earlier successful iterations wrote to the
 * same address. Replaying on a partially updated operand is observable.
 * Independent loops also recheck MXCSR after compilation. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
    mov ebx, 0x41007
    pxor xmm0, xmm0
    movups [ebx], xmm0
    mov eax, 0x3f000000
    movd xmm1, eax
.macro half input, expected, control, flags
    mov dword ptr [ebx], \input
    mov dword ptr [ebp], \control
    ldmxcsr [ebp]
    mov ecx, 130
    call half_loop
    cmp dword ptr [ebx], \expected
    jne failed
    stmxcsr [ebp+4]
    cmp dword ptr [ebp+4], \flags
    jne failed
    inc edi
.endm
    half 0x3f800000, 0x00080000, 0x1f80, 0x1f82
    half 0x3f800000, 0,          0x9f80, 0x9fb0
    half 0x3f800000, 0,          0x1fc0, 0x1fc0
    half 0xbf800000, 0x80080000, 0x1f80, 0x1f82
    mov eax, 0x33000000
    movd xmm2, eax
    pcmpeqd xmm4, xmm4
.macro rounded csr, expect
    mov dword ptr [ebp], \csr
    ldmxcsr [ebp]
    mov dword ptr [ebx], 0x3f800000
    mov ecx, 10000
    call scalar_loop
    cmp dword ptr [ebx], \expect
    jne failed
    stmxcsr [ebp+4]
    cmp dword ptr [ebp+4], \csr + 32
    jne failed
    movups [ebp+16], xmm4
    cmp dword ptr [ebp+20], -1
    jne failed
    inc edi
.endm
    rounded 0x1f80, 0x3f800000
    rounded 0x5f80, 0x3f802710
    rounded 0x3f80, 0x3f800000
    jmp float_done
half_loop:
    movups xmm0, [ebx]
    mulps xmm0, xmm1
    movups [ebx], xmm0
    dec ecx
    jnz half_loop
    ret
scalar_loop:
    movups xmm0, [ebx]
    movss xmm4, xmm0
    addss xmm4, xmm2
    movss xmm0, xmm4
    movups [ebx], xmm0
    dec ecx
    jnz scalar_loop
    ret
float_done:
