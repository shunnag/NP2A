/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Both CPU profiles must read all input lanes before replacing them. */
    inc edi
    movaps xmm2, [ebp]
    unpcklps xmm2, xmm2             /* lane 3 uses the original lane 1 */
    movaps [ebp+16], xmm2
    cmp dword ptr [ebp+20], 0x03020100
    jne failed
    cmp dword ptr [ebp+28], 0x07060504
    jne failed
    inc edi
    movaps xmm2, [ebp]
    shufpd xmm2, xmm2, 0xfd         /* swap halves, ignore bits 2..7 */
    movaps [ebp+16], xmm2
    cmp dword ptr [ebp+16], 0x0b0a0908
    jne failed
    cmp dword ptr [ebp+28], 0x07060504
    jne failed
