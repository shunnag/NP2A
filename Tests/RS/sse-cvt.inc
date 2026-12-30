/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Register class, high half, implicit zeroing, scalar alignment, MXCSR
 * rounding, NaN priority, orderedness, #XM before writing EFLAGS/EAX. */
    mov dword ptr [0x28098], 0x0008ffb0
    mov dword ptr [0x2809c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
.macro control csr
    mov dword ptr [ebp], \csr
    ldmxcsr [ebp]
.endm
.macro status csr
    stmxcsr [ebp+4]
    cmp dword ptr [ebp+4], \csr
    jne failed
    inc edi
.endm
    control 0x3f80
    mov eax, -17
    pcmpeqd xmm6, xmm6
    cvtsi2ss xmm6, eax
    movss [ebp+9], xmm6
    cvtss2sd xmm6, [ebp+9]
    movupd [ebp+16], xmm6
    cmp dword ptr [ebp+20], 0xc0310000
    jne failed
    cmp dword ptr [ebp+24], -1
    jne failed
    cvtsd2si ebx, xmm6
    cmp ebx, -17
    jne failed
    status 0x3f80
    mov dword ptr [ebp+9], 0xbfe00000
    cvtss2si ebx, [ebp+9]
    cvttss2si edx, [ebp+9]
    cmp ebx, -2
    jne failed
    cmp edx, -1
    jne failed
    status 0x3fa0
    control 0x1f80
    movss xmm2, [ebp+9]
    roundss xmm1, xmm2, 10
    movd eax, xmm1
    cmp eax, 0xbf800000
    jne failed
    status 0x1f80
    cvtss2sd xmm3, xmm2
    cvttsd2si ebx, xmm3
    cmp ebx, -1
    jne failed
    roundsd xmm3, xmm3, 4
    cvtsd2ss xmm4, xmm3
    movd eax, xmm4
    cmp eax, 0xc0000000
    jne failed
    status 0x1fa0
    mov dword ptr [ebp+16], 3
    mov dword ptr [ebp+20], -7
    mov dword ptr [ebp+24], 125
    mov dword ptr [ebp+28], -123456
    cvtdq2ps xmm5, [ebp+16]
    roundps xmm0, xmm5, 4
    cvtps2dq xmm0, xmm0
    cvttps2dq xmm5, xmm5
    pxor xmm0, xmm5
    movups [ebp+32], xmm0
    cmp dword ptr [ebp+44], 0
    jne failed
    movdqu [ebp+32], xmm5
    cmp dword ptr [ebp+44], -123456
    jne failed
    inc edi
    cvtdq2pd xmm4, [ebp+16]
    roundpd xmm4, xmm4, 0
    cvtpd2ps xmm4, xmm4
    movups [ebp+32], xmm4
    cmp dword ptr [ebp+36], 0xc0e00000
    jne failed
    cmp dword ptr [ebp+40], 0
    jne failed
    cvtps2pd xmm4, xmm4
    cvtpd2dq xmm7, xmm4
    cvttpd2dq xmm4, xmm4
    movups [ebp+32], xmm4
    cmp dword ptr [ebp+36], -7
    jne failed
    movd eax, xmm7
    cmp eax, 3
    jne failed
    inc edi
    control 0x1f80
    mov eax, 0x7fc00001
    movd xmm0, eax
    mov dword ptr [ebp+9], 1
    movaps xmm1, xmm0
    cmpss xmm1, [ebp+9], 0xfb
    movd eax, xmm1
    cmp eax, -1
    jne failed
    ucomiss xmm0, [ebp+9]
    pushfd
    pop eax
    and eax, 0x8d5
    cmp eax, 0x45
    jne failed
    status 0x1f80
    cmpps xmm1, xmm1, 7
    movups [ebp+32], xmm1
    cmp dword ptr [ebp+32], 0
    jne failed
    cmp dword ptr [ebp+36], -1
    jne failed
    inc edi
    xor esi, esi
    control 0x1f00
    mov eax, 0x45556677
    cvttss2si eax, xmm0
    cmp eax, 0x80000000
    jne failed
    cmp esi, 1
    jne failed
    status 0x1f81
    control 0x1f00
    mov eax, 0x7fffffff
    add eax, 1
    comiss xmm0, xmm1
    jno 1f
    jmp failed
1:  jnc failed
    cmp esi, 2
    jne failed
    status 0x1f81
