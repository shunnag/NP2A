/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The estimate instructions ignore rounding and exception masks. The
 * scalar form reads only the last dword and keeps three old lanes. */
    mov dword ptr [ebp], 0x40800000
    mov dword ptr [ebp+4], 0x80000000
    mov dword ptr [ebp+8], 0x7f800002
    mov dword ptr [ebp+12], 0x80000001
    mov dword ptr [ebp+48], 0x6021
    ldmxcsr [ebp+48]
    mov dword ptr [esi-4], 0x40800000
    inc edi
    mov ecx, 1024
1:  rcpps xmm0, [ebp]
    movaps [ebp+16], xmm0
    rsqrtps xmm0, [ebp]
    movaps [ebp+32], xmm0
    movaps xmm1, [ebp]
    rcpss xmm1, [esi-4]
    movaps [ebp+64], xmm1
    rsqrtss xmm1, [esi-4]
    movaps [ebp+80], xmm1
    rsqrtps xmm3, xmm0
    rcpps xmm3, xmm3
    dec ecx
    jnz 1b
    cmp ebx, 0
    jne failed
    cmp dword ptr [ebp+16], 0x3e800000
    jne failed
    cmp dword ptr [ebp+32], 0x3f000000
    jne failed
    cmp dword ptr [ebp+64], 0x3e800000
    jne failed
    cmp dword ptr [ebp+80], 0x3f000000
    jne failed
    inc edi
    mov eax, 16
2:  cmp dword ptr [ebp+eax+4], 0xff800000
    jne failed
    cmp dword ptr [ebp+eax+8], 0x7fc00002
    jne failed
    cmp dword ptr [ebp+eax+12], 0xff800000
    jne failed
    add eax, 16
    cmp eax, 48
    jne 2b
    inc edi
    mov eax, 64
3:  cmp dword ptr [ebp+eax+4], 0x80000000
    jne failed
    cmp dword ptr [ebp+eax+8], 0x7f800002
    jne failed
    cmp dword ptr [ebp+eax+12], 0x80000001
    jne failed
    add eax, 16
    cmp eax, 96
    jne 3b
    stmxcsr [ebp+52]
    cmp dword ptr [ebp+52], 0x6021
    jne failed
    inc edi
    mov eax, 0xf1234567
    movd xmm2, eax
    mov word ptr [esi-2], 0
    mov word ptr [0x66000], 0x4080
word_cross:
    rsqrtss xmm2, [esi-2]
    movd eax, xmm2
    cmp eax, 0x3f000000
    jne failed
    cmp ebx, 1
    jne failed
    inc edi
    rcpps xmm2, [ebp+1]
    cmp ebx, 2
    jne failed
    movd eax, xmm2
    cmp eax, 0x3f000000
    jne failed
    inc edi
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    rcpss xmm2, xmm2
    movd eax, xmm2
    cmp eax, 0x40000000
    jne failed
    cmp ebx, 3
    jne failed
