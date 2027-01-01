/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * One PC-98 boot record used without modification on 2, 4 and 8 CPUs.
 * The guest discovers the package, starts its APs and checks the result.
 * MP_SINGLE_APIC exercises only the BSP on the optional one-CPU board.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    xor ax, ax
    out 0xf2, al
    mov ax, 0x1fc0
    mov ds, ax
    lgdt [0x58]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fc70
    .short 8
#if defined(MP_TABLE)
    .org 0x30
    .long 0x17860598
    .byte 0x42
#endif
    .org 0x40
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x1fc40
    .short 0x7ff
    .long 0x28000
    .org 0x70
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov edi, 0xbad00001
    mov eax, 1
    cpuid
    test edx, 0x200
#if defined(MP_WORK) && CPUS == 1
    jnz bad
    mov esp, 0x70000
    xor esi, esi
    mov ebp, 1
    mov edi, 0x26000
    mov ecx, 7
    xor eax, eax
    rep stosd
    jmp common
#endif
    jz bad
#ifdef MP_SINGLE_APIC
    test edx, 0x10000000     /* APIC, no HTT */
    jnz bad
#endif
    shr ebx, 16
    movzx ebp, bl
    shr ebx, 8
    mov esi, ebx
    mov esp, esi
    shl esp, 12
    add esp, 0x70000
    inc edi
    mov ecx, 0x1b
    rdmsr
    mov edx, eax
    and edx, 0xfffff800
    cmp edx, 0xfee00800
    jne bad
    test eax, 0x100
    setz dl
    test esi, esi
    setnz cl
    cmp dl, cl
    jne bad
    inc edi
    mov eax, [0xfee00020]
    shr eax, 24
    cmp eax, esi
    jne bad
#ifdef MP_SINGLE_APIC
    cmp ebp, 1
    jne bad
    test esi, esi
    jnz bad
#else
    mov eax, 0xb
    mov ecx, 1
    cpuid
    cmp edx, esi
    jne bad
    cmp ebx, ebp
    jne bad
#endif
    mov dword ptr [0xfee000f0], 0x1ff
    mov dword ptr [0xfee00350], 0x10000
    lidt [0x1fc5e]
    test esi, esi
    jnz common

    /* Locate an explicit MP 1.4 table and count all enabled entries. */
    mov ecx, 0xf0000
    inc edi
1:  cmp dword ptr [ecx], 0x5f504d5f
    je found
    add ecx, 16
    cmp ecx, 0x100000
    jb 1b
    jmp bad
found:
    mov ebx, [ecx+4]
    mov [0x26020], ecx
    cmp dword ptr [ebx], 0x504d4350
    jne bad
    movzx ecx, word ptr [ebx+34]
    lea edx, [ebx+44]
    xor eax, eax
2:  cmp byte ptr [edx], 0
    jne 3f
    test byte ptr [edx+3], 1
    jz bad
    cmp byte ptr [edx+1], al
    jne bad
    inc eax
    add edx, 12
3:  add edx, 8
    loop 2b
    cmp eax, ebp
    jne bad
#if !defined(MP_WORK)
    mov [0x2601c], eax
#endif
    mov edi, 0x26000
    mov ecx, 7
    xor eax, eax
    rep stosd
#if !defined(MP_WORK)
    /* The worker kernels initialize their own result buffers and never
       send vector 81h. Keep room for the FP kernel in one 1 KiB sector. */
    mov edi, 0x26100
    mov ecx, 8
    rep stosd
#endif
    mov esi, 0x1fc00
    mov edi, 0x30000
    mov ecx, 16
    rep movsd
    xor esi, esi
#if !defined(MP_WORK) && !defined(MP_LIVE)
    mov dword ptr [0x28408], 0x0008ffb0
    mov dword ptr [0x2840c], 0x00018e00
#endif
#if defined(MP_LIVE)
    mov dword ptr [0x28410], 0x0008ffe0
#else
    mov dword ptr [0x28410], 0x0008ffd0
#endif
    mov dword ptr [0x28414], 0x00018e00
#ifndef MP_SINGLE_APIC
    mov dword ptr [0xfee00300], 0x000cc500
    mov dword ptr [0xfee00300], 0x000c8500
    mov dword ptr [0xfee00300], 0x000c4630
    mov dword ptr [0xfee00300], 0x000c4630
#endif
common:
#if defined(MP_PAGES)
#include "smp-paging.inc"
#elif defined(MP_TRACE)
#include "smp-trace.inc"
#elif defined(MP_HALT)
#include "smp-halt.inc"
#elif defined(MP_IDLE)
#include "smp-idle.inc"
#elif defined(MP_IDLE_PAIR)
#include "smp-idle-pair.inc"
#elif defined(MP_CAS)
#include "smp-cas.inc"
#elif defined(MP_WAIT)
#include "smp-wait.inc"
#elif defined(MP_SPIN)
#include "smp-spin.inc"
#elif defined(MP_WORK)
#include "smp-work.inc"
#elif defined(MP_LIVE)
#include "smp-live.inc"
#elif defined(MP_IRQ)
#include "smp-irq.inc"
#else
    /* Windows 2000 probes the version with a byte compare. Check
       nonzero byte lanes too, with a different ID on every AP. */
    mov edi, 0xbad00009
    cmp byte ptr [0xfee00030], 0x14
    jne bad
    cmp word ptr [0xfee00031], 0x0500
    jne bad
    cmp word ptr [0xfee00032], 5
    jne bad
    movzx eax, byte ptr [0xfee00023]
    cmp eax, esi
    jne bad
    test esi, esi
    jnz 1f
    mov dword ptr [0xfec00000], 1
    cmp byte ptr [0xfec00010], 0x11
    jne bad
    cmp word ptr [0xfec00012], 15
    jne bad
1:
    /* All CPUs contend for the same cache line. The first and last
       ticket, counter and per-CPU sums are checked outside as well. */
    mov edi, 0xbad00005
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x200
    mov cr4, eax
    movd xmm0, esi
    mov ecx, 32768
    push esi
1:  mov eax, 1
    lock xadd [0x26004], eax
    add [0x26100+esi*4], eax
    xor edx, edx
    cmp eax, 0x80000
    jae bad
    loop 1b
    movd eax, xmm0
    cmp eax, esi
    jne bad
    pop eax
    cmp eax, esi
    jne bad
    mov ecx, ebp
    mov ebx, 1
    shl ebx, cl
    dec ebx
    lock bts dword ptr [0x26008], esi
    test esi, esi
    jz bsp
    sti
    hlt
    cli
    bt dword ptr [0x2600c], esi
    jnc bad
    lock bts dword ptr [0x26010], esi
    jmp local_timer
bsp:
    cmp [0x26008], ebx
    jne bsp
    mov eax, ebp
    shl eax, 15
    cmp [0x26004], eax
    jne bad
    mov dword ptr [0xfee00300], 0xc0081
local_timer:
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x82
    mov dword ptr [0xfee00380], 8192
    sti
    hlt
    cli
    bt dword ptr [0x26014], esi
    jnc bad
    lock bts dword ptr [0x26018], esi
    test esi, esi
    jnz park
1:  cmp [0x26018], ebx
    jne 1b
    dec ebx
    cmp [0x26010], ebx
    jne bad
    cmp [0x2600c], ebx
    jne bad
    mov dword ptr [0x26000], 0x52539821
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    mov [0x26024], esi
    jmp park

    .org 0x3b0
ipi:
    lock bts dword ptr [0x2600c], esi
    mov dword ptr [0xfee000b0], 0
    iretd
    .org 0x3d0
timer:
    lock bts dword ptr [0x26014], esi
    mov dword ptr [0xfee000b0], 0
    iretd
#endif
