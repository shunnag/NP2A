/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * PALIGNR concatenates the original destination above the source.
 * Include nonzero displacements, self reads and immediate boundaries. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov ebp, 0x40000
    xor eax, eax
1:  mov [ebp+eax], al
    inc eax
    cmp eax, 32
    jb 1b
    movaps xmm2, [ebp+16]
.macro inspect count, low, high
    movaps xmm1, [ebp]
    palignr xmm1, xmmword ptr [ebp+16], \count
    movaps [ebp+32], xmm1
    cmp dword ptr [ebp+32], \low
    jne failed
    cmp dword ptr [ebp+44], \high
    jne failed
    inc edi
.endm
    inspect 0, 0x13121110, 0x1f1e1d1c
    inspect 8, 0x1b1a1918, 0x07060504
    inspect 15, 0x0201001f, 0x0e0d0c0b
    inspect 16, 0x03020100, 0x0f0e0d0c
    inspect 17, 0x04030201, 0x000f0e0d
    inspect 31, 0xf, 0
    inspect 32, 0, 0
    inspect 255, 0, 0
    palignr xmm2, xmm2, 13
    movd eax, xmm2
    cmp eax, 0x101f1e1d
    jne failed
    inc edi
    fninit
    fld1
    palignr mm3, qword ptr [ebp+16], 0
    fnstsw ax
    test ax, 0x3800
    jnz failed
    movd eax, mm3
    cmp eax, 0x13121110
    jne failed
    inc edi
    movq mm1, [ebp]
    palignr mm1, mm3, 6
    movd eax, mm1
    cmp eax, 0x01001716
    jne failed
    inc edi
    palignr mm3, mm3, 15
    movq [ebp+32], mm3
    cmp dword ptr [ebp+32], 0x17
    jne failed
    cmp dword ptr [ebp+36], 0
    jne failed
    emms
