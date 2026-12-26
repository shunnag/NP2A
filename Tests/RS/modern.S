/*
 * NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Self-checking PC-98 boot sectors. No external BIOS or system image.
 * EDI is a checkpoint code, returned on failure instead of the success
 * word. Each user-visible profile is selected via the normal preset API.
 */
.intel_syntax noprefix
.text
.code16
start:
    cli
    cld
    push cs
    pop ds
    mov ax, 0x2600
    mov es, ax
    xor di, di
    xor eax, eax
    stosd
    /* LES must remain LES when C4 is followed by a memory ModR/M. */
    mov dword ptr [0x500], 0x2600beef
    les si, [0x500]
    cmp si, 0xbeef
    je 1f
    mov dword ptr es:[0], 0xbad1
    hlt
1:
#if defined(SEP)
    call sep_real
#elif defined(FRAMES)
    call stack16
#endif
    out 0xf2, al
    lgdt [0x68]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fc80
    .short 8
    .org 0x50
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .short 23
    .long 0x1fc50
    .short 0x7ff
    .long 0x28000
    .org 0x80
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x70000
    mov edi, 0xbad00001
#if defined(PRIV386) || defined(PRIV486)
#define TASK_TEST
#else
    xor eax, eax
    cpuid
#if defined(ENTERWORD)
#define ENTERPAGE
#endif
#if defined(SEP) || defined(SEPV86) || defined(TASKMAP) || defined(VMGATE) || defined(TASK16) || defined(ENTERPAGE) || defined(VME)
#define TASK_TEST
    cmp eax, 1
    jb failed
#elif defined(SHIFTS) || defined(KERNELCS) || defined(KERNELPG) || defined(REPPAGES) || defined(X87PAGES)
    cmp eax, 1
    jb failed
#elif defined(TEXTBASE) || defined(MEDIA) || defined(MEDIAPAGES) || defined(XMMMOVES) || defined(ALIGNVECTOR)
    mov eax, 1
    cpuid
    test ecx, 0x100000
    jz failed
#elif defined(LEGACY)
    cmp eax, 1
    jne failed
    mov eax, 1
    cpuid
    cmp eax, 0x306d4
    je failed
    test ecx, 0x400000
    jnz failed
#else
    cmp eax, 7
    jne failed
    cmp ebx, 0x756e6547
    jne failed
    cmp edx, 0x49656e69
    jne failed
    cmp ecx, 0x6c65746e
    jne failed
#endif

#endif
#if defined(TEXTCMP) || defined(TEXTBASE)
#include "text.inc"
#elif defined(TEXTFAULT)
#include "text-fault.inc"
#elif defined(REPPAGES)
#include "rep-pages.inc"
#elif defined(KERNELCS) || defined(KERNELPG)
#include "kernel.inc"
#elif defined(COLDREGIONS) || defined(NULLREGIONS) || defined(STACKREGIONS) || defined(READREGIONS)
#include "cold.inc"
#elif defined(FETCH)
#include "fetch.inc"
#elif defined(REGIONS) || defined(PGREGIONS)
#include "region.inc"
#elif defined(TASK_TEST)
#include "task.inc"
#elif defined(PORTS)
#include "ports.inc"
#elif defined(TIMESTAMPS)
#include "timestamps.inc"
#elif defined(FXPAGES)
#include "fxpages.inc"
#elif defined(X87PAGES)
#include "x87-pages.inc"
#elif defined(GUARDS)
#include "packed-guards.inc"
#elif defined(SSEFLOAT)
#include "sse-float.inc"
#elif defined(ALIGNVECTOR)
#include "align-vector.inc"
#elif defined(XMMWORDS) || defined(RECIP)
#include "xmm-words.inc"
#elif defined(XMMMOVES) || defined(XMMPAGES)
#include "xmm-moves.inc"
#elif defined(SHIFTS)
#include "sse-shifts.inc"
#elif defined(MEDIA)
#include "media.inc"
#elif defined(MEDIAPAGES)
#include "media-pages.inc"
#elif defined(HORIZONTAL)
#include "horizontal.inc"
#elif defined(FPLOOP)
#include "fp-loop.inc"
#elif defined(FPSTRIDE)
#include "fp-stride.inc"
#elif defined(FPTRAPS)
#include "fp-traps.inc"
#elif defined(CVT)
#include "sse-cvt.inc"
#elif defined(FXSTATE)
#include "fxstate.inc"
#elif defined(PRECISION)
#include "precision.inc"
#elif defined(LAZY)
    /* Simulate Linux setting TS between two SSE instructions. The #NM
       handler installs the owner's state before the original retries. */
    mov dword ptr [0x28038], 0x0008ff00
    mov dword ptr [0x2803c], 0x00018e00
    mov dword ptr [0x28068], 0x0008ff50
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28030], 0x0008ff90
    mov dword ptr [0x28034], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    mov dword ptr [0x26004], 0
    mov dword ptr [0x26008], 0
    mov dword ptr [0x2600c], 0
    mov dword ptr [0x40000], 0x1f80
    mov dword ptr [0x40004], 0x3f80
    mov dword ptr [0x40008], 0xa55a
    ldmxcsr [0x40000]
    mov eax, cr0
    or eax, 8
    mov cr0, eax
mx_store:
    stmxcsr [0x40008]
    cmp dword ptr [0x26004], 1
    jne failed
    cmp dword ptr [0x40008], 0x3f80
    jne failed
    inc edi
    mov cr0, eax
mx_load:
    ldmxcsr [0x40000]
    cmp dword ptr [0x26004], 2
    jne failed
    stmxcsr [0x40008]
    cmp dword ptr [0x40008], 0x1f80
    jne failed
    inc edi
    mov dword ptr [0x40004], 0x80003f80
    ldmxcsr [0x40004]
    cmp dword ptr [0x26008], 1
    jne failed
    stmxcsr [0x40008]
    cmp dword ptr [0x40008], 0x1f80
    jne failed
    inc edi
    mov eax, cr4
    and eax, ~0x200
    mov cr4, eax
    ldmxcsr [0x40000]
    stmxcsr [0x40000]
    cmp dword ptr [0x2600c], 2
    jne failed
    or eax, 0x200
    mov cr4, eax
    inc edi
    mov eax, cr0
    or eax, 4
    mov cr0, eax
    ldmxcsr [0x40000]
    stmxcsr [0x40000]
    cmp dword ptr [0x2600c], 4
    jne failed
#elif defined(FAULTS)
    inc edi
    mov dword ptr [0x26004], 0
    mov dword ptr [0x26008], 0
    mov dword ptr [0x28030], 0x0008ff00
    mov dword ptr [0x28034], 0x00018e00
    mov dword ptr [0x28070], 0x0008ff40
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    .byte 0xc4, 0xe2, 0x74, 0xf2, 0xc0 /* VEX.L=1 */
    .byte 0xf0, 0x0f, 0x38, 0xf0, 0x06 /* LOCK MOVBE */
    cmp dword ptr [0x26004], 2
    jne failed
    inc edi
    /* Identity-map memory, except the final bytes of two accesses. */
    push edi
    mov edi, 0x40000
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [0x40000], 0x41003
    mov eax, 3
    mov ecx, 1024
1:  stosd
    add eax, 4096
    loop 1b
    pop edi
    mov dword ptr [0x41184], 0x61002
    mov dword ptr [0x41188], 0x62002
    mov byte ptr [0x60fff], 0xc4
    mov dword ptr [0x61000], 0xc2f270e2 /* andn eax, ecx, edx */
    mov byte ptr [0x61004], 0xc3
    mov dword ptr [0x61ffe], 0x55555555
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    mov eax, 0x60fff
    mov ecx, 0x12345678
    mov edx, -1
    call eax
    cmp eax, 0xedcba987
    jne failed
    inc edi
    mov ebx, 0x12349876
    mov eax, 0xff
cross:
    pext ebx, eax, dword ptr [0x61ffe]
    cmp ebx, 0xf
    jne failed
    cmp dword ptr [0x26008], 2
    jne failed
#elif defined(FRAMES)
    .byte 0x9b /* WAIT in 32-bit code is a separate instruction */
    inc edi
    mov ebp, 0x60f40
    mov dword ptr [ebp-4], 0x12345678
    mov dword ptr [ebp-8], 0x3456789a
    enter 12, 3
    cmp ebp, 0x6fffc
    jne failed
    cmp esp, 0x6ffe4
    jne failed
    cmp dword ptr [ebp-4], 0x12345678
    jne failed
    cmp dword ptr [ebp-8], 0x3456789a
    jne failed
    cmp dword ptr [ebp-12], ebp
    jne failed
    leave
    cmp ebp, 0x60f40
    jne failed
    cmp esp, 0x70000
    jne failed

    inc edi
    mov eax, 0x12345678
    mov ebx, 0x8899aabb
    pushad
    cmp dword ptr [esp+12], 0x70000
    jne failed
    mov dword ptr [esp+12], -1
    xor eax, eax
    inc ebx
    popad
    cmp esp, 0x70000
    jne failed
    cmp eax, 0x12345678
    jne failed
    cmp ebx, 0x8899aabb
    jne failed

    inc edi
    push eax
    push dword ptr [esp]
    pop dword ptr [esp+4]
    cmp dword ptr [0x70000], eax
    jne failed
    pop ebx
    cmp ebx, eax
    jne failed
    push 0x1ff00
    call dword ptr [esp]
    pop edx
    cmp edx, 0x1ff00
    jne failed
    cmp eax, 0x12345679
    jne failed
    cmp esp, 0x70000
    jne failed
    push ds
    pop fs
    mov dword ptr fs:[0x30303], edx
    cmp dword ptr [0x30303], edx
    jne failed
#elif defined(MATH)
    mov dword ptr [0x28000], 0x0008ff00
    mov dword ptr [0x28004], 0x00018e00
    mov dword ptr [0x26004], 0
    lidt [0x1fc6e]
    inc edi
    mov eax, 0x1ae78947
    mov ecx, 0x6d
    idiv cl
    cmp eax, 0x1ae78947
    jne failed
    mov ax, 0x7dbd
    mov cl, 0x85
    idiv cl
    cmp ax, 0x7dbd
    jne failed
    mov ax, 0x741e
    mov cl, 0x98
    idiv cl
    cmp ax, 0x741e
    jne failed
    cmp dword ptr [0x26004], 3
    jne failed
    inc edi
    mov ax, -128
    mov cl, 1
    idiv cl
    cmp ax, 0x80
    jne failed
    mov eax, 0x80000000
    cdq
    mov ecx, -1
    idiv ecx
    cmp eax, 0x80000000
    jne failed
    cmp edx, -1
    jne failed
    mov edx, 0x80000000
    xor eax, eax
    idiv ecx
    cmp edx, 0x80000000
    jne failed
    test eax, eax
    jnz failed
    xor ecx, ecx
    div ecx
    cmp dword ptr [0x26004], 6
    jne failed
    inc edi
    mov eax, -2147483648
    cdq
    mov ecx, 1
    idiv ecx
    cmp eax, 0x80000000
    jne failed
    test edx, edx
    jnz failed
    imul ebx, eax, -1
    jno failed
    jnc failed
    cmp ebx, eax
    jne failed
    mov ecx, -1
    mul ecx
    jno failed
    cmp edx, 0x7fffffff
    jne failed
    cmp eax, 0x80000000
    jne failed
    mov ecx, -13
    imul eax, ecx, -1234567
    jo failed
    cmp eax, 16049371
    jne failed
    mov ax, 0x8000
    mov edx, 0x12340000
    cwd
    cmp edx, 0x1234ffff
    jne failed
#elif defined(PSE)
    /* Identity + three high aliases. The PC-98 RAM used here lies low. */
    inc edi
    mov eax, 1
    cpuid
    and edx, 0x30048               /* PSE, PAE, PAT and PSE-36 */
    cmp edx, 8
    jne failed
    mov dword ptr [0x26004], 0
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x40000], 0x83
    mov dword ptr [0x40004], 0x81  /* supervisor read only */
    mov dword ptr [0x40008], 0x2083 /* reserved bit */
    mov dword ptr [0x4000c], 0x83
    mov eax, cr4
    or eax, 16
    mov cr4, eax
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000             /* PSE + WP */
    mov cr0, eax
    inc edi
    mov dword ptr [0x51000], 0x01234567
    cmp dword ptr [0x00451000], 0x01234567
    jne failed
    cmp dword ptr [0x40004], 0xa1
    jne failed
    /* Re-enter the leaf after #PF with its permission fixed. */
    mov dword ptr [0x00451000], 0x89abcdef
    cmp dword ptr [0x51000], 0x89abcdef
    jne failed
    cmp dword ptr [0x40004], 0xe3
    jne failed
    inc edi
    mov eax, [0x00851000]          /* reserved, repair and retry */
    cmp eax, 0x89abcdef
    jne failed
    cmp dword ptr [0x26004], 2
    jne failed
    /* Fill two DTLB entries and one ITLB entry from the same PDE. */
    inc edi
    mov dword ptr [0x52000], 0x76543210
    mov word ptr [0x53000], 0xc340 /* inc eax; ret */
    mov esi, 0x00c53000
    xor eax, eax
    call esi
    cmp eax, 1
    jne failed
    cmp dword ptr [0x00c51000], 0x89abcdef
    jne failed
    cmp dword ptr [0x00c52000], 0x76543210
    jne failed
    cmp dword ptr [0x4000c], 0xa3
    jne failed
    /* Replace it with a normal page table. Invalidate using an address
       that was never cached or touched, in a fourth subpage. */
    mov word ptr [0x54000], 0xc348 /* dec eax; ret */
    mov dword ptr [0x41144], 0x52003
    mov dword ptr [0x41148], 0x51003
    mov dword ptr [0x4114c], 0x54003
    mov dword ptr [0x4000c], 0x41003
    invlpg [0x00c01000]
    cmp dword ptr [0x00c51000], 0x76543210
    jne failed
    cmp dword ptr [0x00c52000], 0x89abcdef
    jne failed
    call esi
    test eax, eax
    jnz failed
#elif defined(ATOMIC)
    inc edi
    mov dword ptr [0x26004], 0
    mov dword ptr [0x26008], 0
    mov dword ptr [0x28030], 0x0008ff00
    mov dword ptr [0x28034], 0x00018e00
    mov dword ptr [0x28070], 0x0008ff40
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov esi, 0x60000
    .byte 0xf0, 0x01, 0xc0         /* LOCK ADD reg, reg */
    .byte 0xf0, 0x39, 0x06         /* LOCK CMP mem, reg */
    .byte 0xf0, 0x89, 0x06         /* LOCK MOV mem, reg */
    .byte 0xf0, 0x0f, 0xa3, 0x06   /* LOCK BT mem, reg */
    .byte 0xf0, 0x0f, 0xb1, 0xc0   /* LOCK CMPXCHG reg, reg */
    .byte 0x0f, 0xc7, 0xc8         /* CMPXCHG8B reg */
    mov ebp, esp
    mov dword ptr [esi], 0
    .byte 0x66, 0x8f, 0x0e         /* POP /1 must not touch the stack */
    .byte 0xc6, 0x3e, 0x42         /* MOV /7 must not write to [esi] */
    .byte 0x66, 0xc7, 0xf0         /* MOV /6 */
    cmp ebp, esp
    jne failed
    cmp dword ptr [esi], 0
    jne failed
    cmp dword ptr [0x26004], 9
    jne failed
    inc edi
    /* Low memory, with one read-only page and one absent page. */
    push edi
    mov edi, 0x41000
    mov eax, 3
    mov ecx, 256
1:  stosd
    add eax, 4096
    loop 1b
    pop edi
    mov dword ptr [0x40000], 0x41003
    mov dword ptr [0x41180], 0x60001
    mov dword ptr [0x41184], 0x61002
    mov dword ptr [esi], 0x12345678
    mov dword ptr [esi+4092], 0xfeedface
    mov dword ptr [esi+4096], 0x89abcdef
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    /* A comparison failure is still a write access. */
    xor eax, eax
    mov ebx, 0x42
    stc
mismatch:
    lock cmpxchg [esi], ebx
    je failed
    jnc failed
    cmp eax, 0x12345678
    jne failed
    cmp [esi], eax
    jne failed
    test byte ptr [0x41180], 0x40
    jz failed
    inc edi
    add esi, 4092
    mov edx, 0xaabbccdd
    mov ecx, 0x99887766
    cmp eax, eax
    stc
pair:
    lock cmpxchg8b [esi]
    je failed
    jnc failed
    cmp eax, 0xfeedface
    jne failed
    cmp edx, 0x89abcdef
    jne failed
    cmp [esi], eax
    jne failed
    cmp [esi+4], edx
    jne failed
    inc edi
    cmp dword ptr [0x26008], 2
    jne failed
    test byte ptr [0x41184], 0x40
    jz failed
    lock cmpxchg8b [esi]
    jne failed
    cmp [esi], ebx
    jne failed
    cmp [esi+4], ecx
    jne failed
    cmp eax, 0xfeedface
    jne failed
    cmp edx, 0x89abcdef
    jne failed
    /* Misaligned, split 64-bit success and a split 32-bit add. */
    inc edi
    add esi, 1
    mov eax, [esi]
    mov edx, [esi+4]
    cmpxchg8b [esi]
    jne failed
    cmp [esi], ebx
    jne failed
    cmp [esi+4], ecx
    jne failed
    lock xadd [esi], ecx
    cmp ecx, 0x42
    jne failed
    cmp dword ptr [esi], 0x998877a8
    jne failed
    cmp dword ptr [esi+4], 0x99887766
    jne failed
#elif defined(LOCKS)
    inc edi
    mov esi, 0x51000
    mov dword ptr [esi], 0
    mov dword ptr [esi-4], 0
    mov ecx, -17
    lock bts word ptr [esi], cx
    jc failed
    cmp dword ptr [esi-4], 0x8000
    jne failed
    bt dword ptr [esi], ecx
    jnc failed
    lock btr dword ptr [esi], ecx
    jnc failed
    mov ecx, 47
    lock btc dword ptr [esi-4], ecx
    jc failed
    lock bts dword ptr [esi], 15
    jnc failed
    lock btc dword ptr [esi], 15
    jnc failed
    lock btr word ptr [esi], 15
    jc failed
    cmp dword ptr [esi], 0
    jne failed
    cmp dword ptr [esi-4], 0
    jne failed
    mov edx, 1
    mov ecx, -1
    bts edx, ecx
    jc failed
    btc dx, 0
    jnc failed
    btr edx, ecx
    jnc failed
    or edx, edx
    jnz failed
    inc edi
    mov eax, 0x12348081
    xadd ah, al
    jno failed
    jnc failed
    cmp eax, 0x12340180
    jne failed
    xadd ax, ax
    cmp eax, 0x12340300
    jne failed
    cmpxchg ah, al
    je failed
    cmp eax, 0x12340303
    jne failed
    mov ebx, 0x89abcdef
    cmpxchg ah, bl
    jne failed
    cmp eax, 0x1234ef03
    jne failed
    cmpxchg eax, ebx
    jne failed
    cmp eax, ebx
    jne failed
    inc edi
    mov dword ptr [esi], 0x7fffffff
    stc
    lock inc dword ptr [esi]
    jno failed
    jnc failed
    lock dec dword ptr [esi]
    jno failed
    jnc failed
    lock not byte ptr [esi+1]
    jno failed
    jnc failed
    lock neg word ptr [esi]
    jnc failed
    cmp dword ptr [esi], 0x7fffff01
    jne failed
    mov eax, 0x800000fe
    stc
    lock adc [esi], eax
    jnc failed
    jnz failed
    lock sbb dword ptr [esi], -2
    jnc failed
    lock add word ptr [esi], 0x4000
    lock or byte ptr [esi], ah
    lock xor dword ptr [esi], 0xdead0000
    lock sub byte ptr [esi], al
    lock and dword ptr [esi], 0xffffff0f
    cmp dword ptr [esi], 0xdead4003
    jne failed
    inc edi
    mov eax, 0x11223344
    lock cmpxchg [esi], ah
    je failed
    cmp eax, 0x11223303
    jne failed
    lock cmpxchg [esi], ah
    jne failed
    lock xadd [esi+1], ah
    cmp eax, 0x11224003
    jne failed
    cmp dword ptr [esi], 0xdead7333
    jne failed
    /* Address-size override with both a register and an immediate. */
    mov bx, 0xe004
    mov dword ptr [0xe000], 0
    mov cx, -17
    lock btc word ptr [bx], cx
    jc failed
    lock bts dword ptr [bx-4], 19
    jc failed
    cmp dword ptr [0xe000], 0x88000
    jne failed
#elif defined(MAPSELF) || defined(CR3SELF)
    /* Change the mapping containing the instruction itself. The very
       next instruction must come from the other physical page. */
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
    lidt [0x1fc6e]
    mov dword ptr [0x26004], 0
    mov dword ptr [0x40000], 0x83
    mov dword ptr [0x40004], 0x41003
    mov dword ptr [0x40008], 0
    mov dword ptr [0x41000], 0x60003
#ifdef CR3SELF
    mov dword ptr [0x42000], 0x83
    mov dword ptr [0x42004], 0x43003
    mov dword ptr [0x43000], 0x61003
    mov dword ptr [0x44000], 0x83
    mov dword ptr [0x44004], 0x41003
#endif
    .byte 0xbe
    .long 0x1fc00 + (stub - start)
    mov edi, 0x60000
    .byte 0xb9
    .long stub_end - stub
    rep movsb
    mov esi, 0x60000
    mov edi, 0x61000
    .byte 0xb9
    .long stub_end - stub
    rep movsb
    .byte 0xc6, 0x05
    .long 0x61000 + (landing - stub) + 2
    .byte 0x61
    mov edi, 0xbad00002
    mov eax, 0x10
    mov cr4, eax
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    mov esi, 0x400000
    mov ebp, 0x400ffb
    mov ecx, 9
    mov ebx, 2048
1:
#ifdef CR3SELF
    mov cr2, ebx
    mov eax, cr0
    and eax, 0x80010000
    cmp eax, 0x80010000
    jne failed
    mov edx, 0x42000
#else
    mov edx, 0x61003
#endif
    call esi
    cmp eax, 0x61
    jne failed
#ifdef CR3SELF
    mov ecx, cr3
    cmp ecx, edx
    jne failed
    mov eax, cr2
    cmp eax, ebx
    jne failed
    mov edx, 0x40000
#else
    mov edx, 0x60003
#endif
    call esi
    cmp eax, 0x60
    jne failed
    invlpg [0x800123]            /* no mapping, must not touch memory */
    dec ebx
    jnz 1b
    /* Now revoke the executable page. The fetch should fault with
       flags from the previous block and resume on the new mapping. */
    inc edi
#ifdef CR3SELF
    mov dword ptr [0x41000], 0
    mov edx, 0x44000
#else
    xor edx, edx
#endif
    call esi
    cmp eax, 0x61
    jne failed
    cmp dword ptr [0x26004], 1
    jne failed
    jmp mapped
stub:
    xor eax, eax
    sub eax, 1
#ifdef CR3SELF
    mov cr3, edx
#else
    mov [0x41000], edx
    invlpg [ebp+ecx*4-32]      /* last byte, SS plus SIB */
#endif
landing:
    .byte 0x83, 0xd0, 0x60     /* adc eax, 60h or 61h */
    ret
stub_end:
mapped:
#elif defined(PGE)
    /* Test RS's retention policy, including the global bit of a PSE
       leaf. A real CPU may evict translations at any time. */
    inc edi
    mov eax, 1
    cpuid
    and edx, 0x2008
    cmp edx, 0x2008
    jne failed
    mov dword ptr [0x40000], 0x83
    mov dword ptr [0x40004], 0x42003
    mov dword ptr [0x40008], 0x183
    mov dword ptr [0x41000], 0x83
    mov dword ptr [0x41004], 0x43003
    mov dword ptr [0x41008], 0x44003
    mov dword ptr [0x42004], 0x51103
    mov dword ptr [0x42008], 0x52003
    mov dword ptr [0x4200c], 0x53103
    mov dword ptr [0x43004], 0x54103
    mov dword ptr [0x43008], 0x55003
    mov dword ptr [0x4300c], 0x56103
    mov dword ptr [0x44158], 0x57003
    mov dword ptr [0x51000], 11
    mov dword ptr [0x52000], 22
    mov word ptr [0x53000], 0xc340
    mov dword ptr [0x54000], 44
    mov dword ptr [0x55000], 55
    mov word ptr [0x56000], 0xc348
    mov word ptr [0x57000], 0xc340
    mov eax, 0x90
    mov cr4, eax
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
    inc edi
    mov ebx, 0x00403000
    mov esi, 0x00856000
    xor eax, eax
    call ebx
    call esi
    test eax, eax
    jnz failed
    cmp dword ptr [0x00401000], 11
    jne failed
    cmp dword ptr [0x00402000], 22
    jne failed
    cmp word ptr [esi], 0xc348
    jne failed
    inc edi
    mov ecx, 0x41000
    mov cr3, ecx
    cmp dword ptr [0x00401000], 11
    jne failed
    cmp dword ptr [0x00402000], 55
    jne failed
    cmp word ptr [esi], 0xc348
    jne failed
    call ebx
    cmp eax, 1
    jne failed
    call esi
    test eax, eax
    jnz failed
    inc edi
    invlpg [0x00800418]
    cmp word ptr [esi], 0xc340
    jne failed
    call esi
    cmp eax, 1
    jne failed
    cmp dword ptr [0x00401000], 11
    jne failed
    call ebx
    cmp eax, 2
    jne failed
    inc edi
    invlpg [ebx]
    call ebx
    cmp eax, 1
    jne failed
    invlpg [0x00401abc]
    cmp dword ptr [0x00401000], 44
    jne failed
    inc edi
    mov eax, 0x40000
    mov cr3, eax
    cmp dword ptr [0x00401000], 44
    jne failed
    mov eax, 0x10
    mov cr4, eax
    cmp dword ptr [0x00401000], 11
    jne failed
    mov cr3, ecx
    cmp dword ptr [0x00401000], 44
    jne failed
#elif defined(ALIGN)
    inc edi
    xor eax, eax
    mov fs, ax                 /* null, so an actual load would #GP */
    mov ecx, 8192
    stc
1:  .byte 0x66,0x66,0x66,0x66,0x66,0x66,0x64,0x0f,0x1f,0x84,0x00
    .long 0xfec00010
    inc eax
    dec ecx
    jnz 1b
    jnc failed
    cmp eax, 8192
    jne failed
    inc edi
    push edi
    mov edi, 0x36000
    mov ecx, 1024
    mov eax, 0x21212121
    rep stosd
    pop edi
    mov byte ptr [0x36fed], 0xdf
    mov ebx, 24
2:  mov ecx, 0x36000
    mov edx, 0x1000
    mov eax, -33
3:  movsx esi, byte ptr [ecx]
    cmp esi, eax
    je 4f
    inc ecx
    dec edx
    jnz 3b
    jmp failed
    .space 20
4:  jne failed
    jc failed
    cmp edx, 19
    jne failed
    cmp esi, -33
    jne failed
    cmp ecx, 0x36fed
    jne failed
    dec ebx
    jnz 2b
#elif defined(MODEL)
    inc edi
    mov eax, 1
    cpuid
    cmp eax, 0x306d4
    jne failed
    and ecx, 0x1cc00000
    cmp ecx, 0xc00000
    jne failed
    inc edi
    mov eax, 7
    xor ecx, ecx
    cpuid
    cmp ebx, 0x80108
    jne failed
    or eax, edx
    or eax, ecx
    jnz failed
    mov eax, 7
    mov ecx, 1
    cpuid
    or ebx, ecx
    or ebx, edx
    or ebx, eax
    jnz failed
    inc edi
    mov eax, 0x80000001
    cpuid
    cmp ecx, 32
    jne failed
    test edx, 0x20000000
    jnz failed
    mov eax, 0x80000002
    cpuid
    cmp eax, 0x4132504e
    jne failed
    /* Deliberately reuse C4 for LES in protected mode. */
    mov dword ptr [0x30000], 0x87654321
    mov word ptr [0x30004], 16
    les ebx, [0x30000]
    cmp ebx, 0x87654321
    jne failed
#elif defined(VECTORS) || defined(STATE)
    inc edi
    mov eax, 1
    cpuid
    and edx, 0x07800000
    cmp edx, 0x07800000           /* MMX, FXSR, SSE, SSE2 */
    jne failed
    and ecx, 0x00180201
    cmp ecx, 0x00180201           /* SSE3, SSSE3, SSE4.1, SSE4.2 */
    jne failed
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    fninit
#if defined(STATE)
    /* Writing an MMX register establishes MMX state even when the
       producing instruction was introduced with SSE. */
    inc edi
    fld1
    pmulhuw mm1, mm0
    fnstsw ax
    test ax, 0x3800
    jnz failed
    emms
    inc edi
    fld1
    pinsrw mm1, eax, 2
    fnstsw ax
    test ax, 0x3800
    jnz failed
    emms
    inc edi
    fld1
    pextrw eax, mm1, 3
    fnstsw ax
    test ax, 0x3800
    jnz failed
    emms
    inc edi
    fld1
    pmovmskb eax, mm1
    fnstsw ax
    test ax, 0x3800
    jnz failed
    emms
    inc edi
    fld1
    pcmpeqd xmm0, xmm0
    pcmpeqd xmm1, xmm1
    fxsave [0x40000]
    pxor xmm1, xmm1
    fxrstor [0x40000]
    movd edx, xmm1
    cmp edx, -1
    jne failed
    fnstsw ax
    and ax, 0x3800
    cmp ax, 0x3800
    jne failed
    fistp dword ptr [0x30000]
    cmp dword ptr [0x30000], 1
    jne failed
#else
    inc edi
    mov dword ptr [0x30000], 0x12348000
    mov dword ptr [0x30004], 0
    mov dword ptr [0x30008], 0
    mov dword ptr [0x3000c], 0x00010002
    pxor xmm0, xmm0
    psubsw xmm0, [0x30000]
    movdqu [0x30010], xmm0
    cmp dword ptr [0x30010], 0xedcc7fff
    jne failed
    cmp dword ptr [0x3001c], 0xfffffffe
    jne failed
    inc edi
    mov eax, 0x3f800000           /* 1.0 */
    movd xmm1, eax
    shufps xmm1, xmm1, 0
    haddps xmm1, xmm1
    movd eax, xmm1
    cmp eax, 0x40000000
    jne failed
    inc edi
    mov eax, 0x01020304
    movd xmm2, eax
    mov eax, 0x80030201
    movd xmm3, eax
    pshufb xmm2, xmm3
    movd eax, xmm2
    cmp eax, 0x00010203
    jne failed
    inc edi
    mov eax, 12345
    movd xmm4, eax
    pmulld xmm4, xmm4
    movd eax, xmm4
    cmp eax, 152399025
    jne failed
    inc edi
    pxor xmm5, xmm5
    pcmpeqd xmm6, xmm6
    pcmpgtq xmm5, xmm6
    pmovmskb eax, xmm5
    cmp eax, 65535
    jne failed
#endif
#elif defined(COUNT)
    inc edi
    xor eax, eax
    tzcnt edx, eax
    jnc failed
    jz failed
    cmp edx, 32
    jne failed
    mov ebx, 0x81230000
    lzcnt bx, ax
    jnc failed
    cmp ebx, 0x81230010
    jne failed
    mov eax, 1
    tzcnt edx, eax
    jnz failed
    jc failed
    mov eax, 0x80000000
    lzcnt edx, eax
    jnz failed
    jc failed
    inc edi
    mov dword ptr [0x30001], 0xf0f00fff
    popcnt ebx, dword ptr [0x30001]
    jc failed
    jo failed
    cmp ebx, 20
    jne failed
    mov ebx, 0x7fffffff
    inc ebx
    mov ecx, 0
    popcnt bx, cx
    jnz failed
    jo failed
    cmp ebx, 0x80000000
    jne failed
    inc edi
    mov eax, 0x12345678
    movbe [0x30010], eax
    cmp dword ptr [0x30010], 0x78563412
    jne failed
    movbe ebx, [0x30010]
    cmp ebx, eax
    jne failed
    movbe [0x30011], ax
    movbe cx, [0x30011]
    cmp cx, ax
    jne failed
    inc edi
    mov edx, 0x9a00
    crc32 eax, dh
    cmp eax, 0x0219ecbb
    jne failed
    mov dx, 0x1234
    crc32 eax, dx
    cmp eax, 0x43ac224f
    jne failed
    mov dword ptr [0x30003], 0x11223344
    crc32 eax, dword ptr [0x30003]
    cmp eax, 0xfe83c77c
    jne failed
#elif defined(BMI1)
    inc edi
    mov eax, 0x55aadec0
    mov edx, 0x8000ffff
    andn ebx, eax, edx
    jns failed
    jc failed
    cmp ebx, 0x8000213f
    jne failed
    inc edi
    mov ecx, 0x080c
    bextr ebx, eax, ecx
    cmp ebx, 0xad
    jne failed
    mov ecx, 0xff20
    bextr ebx, eax, ecx
    jnz failed
    jc failed
    inc edi
    blsi ebx, eax
    jnc failed
    cmp ebx, 0x40
    jne failed
    blsmsk esi, eax
    jc failed
    cmp esi, 0x7f
    jne failed
    blsr ebx, eax
    jc failed
    cmp ebx, 0x55aade80
    jne failed
    inc edi
    xor eax, eax
    blsmsk ebx, eax
    jnc failed
    jz failed
    cmp ebx, -1
    jne failed
    blsi ebx, eax
    jc failed
    jnz failed
    blsr ebx, eax
    jnc failed
    jnz failed
#elif defined(BMI2)
    inc edi
    mov eax, 0x81234567
    mov ecx, 32
    bzhi ebx, eax, ecx
    jnc failed
    cmp ebx, eax
    jne failed
    mov ecx, 12
    bzhi ebx, eax, ecx
    jc failed
    cmp ebx, 0x567
    jne failed
    inc edi
    mov ecx, 0x55555555
    mov edx, 0xf0f0
    stc
    pdep ebx, edx, ecx
    jnc failed
    cmp ebx, 0x55005500
    jne failed
    mov [0x30123], ecx
    pext ebx, ebx, dword ptr [0x30123]
    cmp ebx, edx
    jne failed
    inc edi
    mov ecx, 36
    stc
    sarx ebx, eax, ecx
    jnc failed
    cmp ebx, 0xf8123456
    jne failed
    shrx ebx, eax, ecx
    cmp ebx, 0x08123456
    jne failed
    shlx ebx, eax, ecx
    cmp ebx, 0x12345670
    jne failed
    rorx ebx, eax, 4
    cmp ebx, 0x78123456
    jne failed
    inc edi
    mov edx, 0x91234123
    mov eax, 0xf1234567
    mulx ebx, ecx, eax
    cmp ebx, 0x88b62f7c
    jne failed
    cmp ecx, 0xc086a415
    jne failed
    mulx eax, eax, eax
    cmp eax, ebx
    jne failed
#elif defined(ADX)
    inc edi
    mov ebx, -1
    mov ecx, 0
    mov edx, 0x7fffffff
    add edx, 1
    stc
    adcx ebx, ecx
    jnc failed
    jno failed
    jns failed
    jz failed
    adox ebx, ecx
    jo failed
    jnc failed
    jns failed
    jz failed
    cmp ebx, 1
    jne failed
    inc edi
    mov dword ptr [0x30101], -1
    clc
    adox ebx, dword ptr [0x30101]
    jno failed
    jc failed
    adcx ebx, dword ptr [0x30101]
    jno failed
    jc failed
    cmp ebx, -1
    jne failed
#endif
    mov edi, 0x52539821
failed:
    mov [0x26000], edi
1:  hlt
    jmp 1b
#if defined(MAPSELF) || defined(CR3SELF)
    .org 0x300
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 4
    .long 0x400000 + (landing - stub)
    jne failed
    test dword ptr [esp+12], 1
    jz failed
    push eax
    mov eax, cr2
    .byte 0x3d
    .long 0x400000 + (landing - stub)
    jne failed
    pop eax
    cmp dword ptr [0x41000], 0
    jne failed
    inc dword ptr [0x26004]
    mov dword ptr [0x41000], 0x61003
    add esp, 4
    iretd
#endif
#if defined(READREGIONS)
    .org 0x300
    mov byte ptr es:[0x1fc65], 0x92
    mov ax, 16
    mov ds, ax
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 4
    .long 0x1fc00 + (store - start)
    jne failed
    inc dword ptr [esi+4]
    add esp, 4
    iretd
#elif defined(NULLREGIONS)
    .org 0x300
    push eax
    mov ax, 16
    mov ds, ax
    pop eax
    cmp ecx, 8192
    jne failed
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 4
    .long 0x1fc00 + (load - start)
    jne failed
    inc dword ptr [esi+4]
    add esp, 4
    iretd
#elif defined(CVT)
    .org 0x3b0
    inc esi
    cmp esi, 1
    jne 1f
    cmp eax, 0x45556677
    jne failed
    jmp 2f
1:  test dword ptr [esp+8], 0x800
    jz failed
    test dword ptr [esp+8], 1
    jnz failed
2:  stmxcsr [ebp]
    cmp dword ptr [ebp], 0x1f01
    jne failed
    or byte ptr [ebp], 0x80
    ldmxcsr [ebp]
    iretd
#elif defined(LAZY)
    .org 0x300
    clts
    inc dword ptr [0x26004]
    cmp dword ptr [0x26004], 1
    jne 1f
    cmp dword ptr [0x40008], 0xa55a
    jne failed
    mov edx, [esp]
    cmp edx, [0x1ff48]
    jne failed
    ldmxcsr [0x40004]
    iretd
1:  mov edx, [esp]
    cmp edx, [0x1ff4c]
    jne failed
    iretd
    .org 0x348
    .long 0x1fc00 + (mx_store - start)
    .long 0x1fc00 + (mx_load - start)
    .org 0x350
    pop edx
    test edx, edx
    jnz failed
    inc dword ptr [0x26008]
    add dword ptr [esp], 7
    iretd
    .org 0x390
    inc dword ptr [0x2600c]
    add dword ptr [esp], 7
    iretd
#elif defined(FAULTS)
    .org 0x300
    inc dword ptr [0x26004]
    add dword ptr [esp], 5
    iretd
    .org 0x340
    push eax
    mov eax, cr2
    cmp eax, 0x61000
    jne 1f
    cmp dword ptr [esp + 8], 0x60fff
    jne failed
    cmp dword ptr [esp], 0x60fff
    jne failed
    or dword ptr [0x41184], 1
    jmp 2f
1:  cmp eax, 0x62000
    jne failed
    cmp ebx, 0x12349876
    jne failed
    .byte 0x81, 0x7c, 0x24, 0x08
    .long 0x1fc00 + (cross - start)
    jne failed
    or dword ptr [0x41188], 1
2:  invlpg [eax]
    inc dword ptr [0x26008]
    pop eax
    add esp, 4
    iretd
#endif
#if defined(FRAMES)
    .org 0x300
    inc eax
    ret
.code16
stack16:
    mov bx, ss
    mov edx, esp
    mov ax, 0x3000
    mov ss, ax
    mov esp, 0xfffc
    mov dword ptr ss:[0xfffc], 0xbad7a113
    mov dword ptr ss:[0], 0
    /* POP dword [ESP]. The post-increment ESP is zero here. */
    .byte 0x67, 0x66, 0x8f, 0x04, 0x24
    test esp, esp
    jnz 1f
    cmp dword ptr ss:[0], 0xbad7a113
    jne 1f
    /* Each stack transaction overwrites the HLT bytes following it
       with EB 00. Invalidate the successor even if only the last
       word of a large frame overlaps the cached instructions. */
    mov ax, cs
    mov ss, ax
    mov sp, 0x360
    mov ax, 0x00eb
    jmp 2f
    .org 0x35d
2:  pusha
    hlt
    hlt
    mov sp, 0x380
    mov bp, ax
    jmp 2f
    .org 0x37a
2:  enter 4, 1
    hlt
    hlt
    mov sp, 0x3a0
    mov [0x500], ax
    jmp 2f
    .org 0x39a
2:  push word ptr [0x500]
    hlt
    hlt
    jmp 2f
    .org 0x3ba
2:  pop word ptr [0x3be]
    hlt
    hlt
    mov ss, bx
    mov esp, edx
    ret
1:  mov dword ptr es:[0], 0xbad00022
    hlt
    jmp 1b
#endif
#if defined(MATH)
    .org 0x300
    /* Every fault must point back to the two-byte DIV or IDIV itself. */
    push eax
    mov eax, [esp+4]
    cmp word ptr [eax], 0xf9f6
    je 2f
    cmp word ptr [eax], 0xf9f7
    je 2f
    cmp word ptr [eax], 0xf1f7
    jne failed
2:  pop eax
    inc dword ptr [0x26004]
    add dword ptr [esp], 2
    iretd
#endif
#if defined(PSE)
    .org 0x300
    push eax
    mov eax, cr2
    cmp eax, 0x00451000
    jne 1f
    cmp dword ptr [esp+4], 3   /* present and write */
    jne failed
    cmp dword ptr [0x40004], 0xa1
    jne failed
    or dword ptr [0x40004], 2
    jmp 2f
1:  cmp eax, 0x00851000
    jne failed
    cmp dword ptr [esp+4], 9   /* present and reserved bit */
    jne failed
    cmp dword ptr [0x40008], 0x2083
    jne failed
    mov dword ptr [0x40008], 0x83
2:  invlpg [eax]
    inc dword ptr [0x26004]
    pop eax
    add esp, 4
    iretd
#endif
#if defined(ATOMIC)
    .org 0x300
    inc dword ptr [0x26004]
    cmp dword ptr [0x26004], 4
    jb 1f
    cmp dword ptr [0x26004], 5
    ja 1f
    inc dword ptr [esp]
1:  add dword ptr [esp], 3
    iretd
    .org 0x340
    push eax
    mov eax, [esp+16]
    and eax, 0x41
    cmp eax, 0x41                  /* CF and ZF as at entry */
    jne failed
    mov eax, cr2
    cmp eax, 0x60000
    jne 1f
    cmp dword ptr [esp+4], 3
    jne failed
    cmp dword ptr [esp], 0
    jne failed
    .byte 0x81, 0x7c, 0x24, 0x08
    .long 0x1fc00 + (mismatch - start)
    jne failed
    cmp dword ptr [eax], 0x12345678
    jne failed
    or dword ptr [0x41180], 2
    jmp 2f
1:  cmp eax, 0x61000
    jne failed
    cmp dword ptr [esp+4], 2
    jne failed
    cmp dword ptr [esp], 0x12345678
    jne failed
    cmp edx, 0xaabbccdd
    jne failed
    .byte 0x81, 0x7c, 0x24, 0x08
    .long 0x1fc00 + (pair - start)
    jne failed
    cmp dword ptr [esi], 0xfeedface
    jne failed
    or dword ptr [0x41184], 1
2:  invlpg [eax]
    inc dword ptr [0x26008]
    pop eax
    add esp, 4
    iretd
#endif
