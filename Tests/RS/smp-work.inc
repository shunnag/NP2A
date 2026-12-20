/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * One package, one independent job per fitted CPU. A barrier separates
 * warm-up and timing. Every input and every result is private to its CPU.
 */
    mov edi, 0xbad00010
    cmp ebp, CPUS
    jne bad
    mov eax, 0x139ac574
    add eax, esi
    mov ebx, 0x9bb80395
    mov edx, 0x681dbb27
    mov edi, 0x52685201
    shl esi, 6
    add esi, 0x26100
    mov [esi], eax
    mov [esi+4], ebx
    mov [esi+8], edx
    mov [esi+12], edi
    mov dword ptr [esi+48], 0
#if defined(PIXELS)
    mov ecx, cr0
    and ecx, -13
    mov cr0, ecx
    mov ecx, cr4
    or ecx, 0x200
    mov cr4, ecx
    movdqu xmm2, [esi]
    pxor xmm0, xmm0
#endif
    mov ecx, 65536
    jmp enter
enter:
#if defined(MP_OVERLAP)
    // Jobs differ by four bytes and access sixteen. No two neighbours
    // have equal starting addresses, yet a parallel copy would be wrong.
    push esi
    sub esi, 0x26100
    shr esi, 4
    add esi, 0x26d00
#endif
#if defined(MP_SKEW)
    // Different lengths exercise early loop exits on individual CPUs.
    add ecx, esi
    sub ecx, 0x26100
#endif
    jmp kernel
kernel:
#include "Work/loop.inc"
#if defined(MP_OVERLAP)
    pop esi
#endif
    cmp dword ptr [esi+48], 0
    jne complete
    inc dword ptr [esi+48]
    lock inc dword ptr [0x2600c]
1:  cmp [0x2600c], ebp
    jne 1b
    cmp esi, 0x26100
    jne 2f
    mov dword ptr [0x26000], 0x52530001
2:  cmp dword ptr [0x26000], 0x52530001
    jne 2b
    mov ecx, GROUPS * 65536
    jmp enter
complete:
    mov [esi+16], eax
    mov [esi+20], ebx
    mov [esi+24], edx
    mov [esi+28], edi
#if defined(PIXELS)
    movdqu [esi+32], xmm0
#endif
    lock inc dword ptr [0x26004]
    cmp esi, 0x26100
    jne park
3:  cmp [0x26004], ebp
    jne 3b
    mov dword ptr [0x26008], 0x9821
    mov dword ptr [0x26000], 0x52530001 + GROUPS
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
