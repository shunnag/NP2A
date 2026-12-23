/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Exercise both register banks through the actual IA-32 decoder. */
    mov eax, 1
    cpuid
    and edx, 0x04800000             /* MMX and SSE2 */
    cmp edx, 0x04800000
    jne failed
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
    inc edi
    /* The count lives in bits 63:0. The high half of the input is
       deliberately nonzero. Keep negative and positive dwords. */
    mov dword ptr [ebp+16], 0x81234567
    mov dword ptr [ebp+20], 0x12345678
    mov dword ptr [ebp+24], 0xf0000000
    mov dword ptr [ebp+28], 0x76543210
    movaps xmm4, [ebp+16]
    mov eax, 4
    movd xmm3, eax
    movaps xmm2, xmm4
    psrad xmm2, xmm3
    movaps [ebp+32], xmm2
    cmp dword ptr [ebp+32], 0xf8123456
    jne failed
    cmp dword ptr [ebp+36], 0x01234567
    jne failed
    cmp dword ptr [ebp+40], 0xff000000
    jne failed
    cmp dword ptr [ebp+44], 0x07654321
    jne failed
    inc edi
    movaps [ebp+32], xmm3
    mov dword ptr [ebp+40], -1
    movaps xmm2, xmm4
    pslld xmm2, [ebp+32]
    movaps [ebp+32], xmm2
    cmp dword ptr [ebp+32], 0x12345670
    jne failed
    cmp dword ptr [ebp+44], 0x65432100
    jne failed
    inc edi
    psrad xmm4, 0
    movaps [ebp+32], xmm4
    cmp dword ptr [ebp+32], 0x81234567
    jne failed
    psrad xmm4, 255
    movaps [ebp+32], xmm4
    cmp dword ptr [ebp+40], -1
    jne failed
    cmp dword ptr [ebp+44], 0
    jne failed
    inc edi
    movq mm1, [ebp+16]
    psrad mm1, 0
    movq [ebp+32], mm1
    cmp dword ptr [ebp+32], 0x81234567
    jne failed
    psraw mm1, 255
    movq [ebp+32], mm1
    emms
    cmp dword ptr [ebp+32], 0xffff0000
    jne failed
    cmp dword ptr [ebp+36], 0
    jne failed
