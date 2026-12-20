/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Keep every input finite and normalized. Work on four independent
 * mantissas and feed each rounded output back into the next step. */
#if defined(DOT)
    /* Nine fraction bits keep four squares and their sum exact, even
       in reference cores that use a different reduction order. */
    mov ecx, 0x007fc000
#else
    mov ecx, 0x007fffff
#endif
    movd xmm3, ecx
    pshufd xmm3, xmm3, 0
    mov ecx, 0x3f800000
    movd xmm4, ecx
    pshufd xmm4, xmm4, 0
    mov ecx, 0x3f000000
    movd xmm5, ecx
    pshufd xmm5, xmm5, 0
