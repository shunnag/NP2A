/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * One package, one independent job per fitted CPU. A barrier separates
 * warm-up and timing. The shared-operand tests deliberately include
 * common reads, interleaved results and conflicting partial stores.
 */
    mov edi, 0xbad00010
    cmp ebp, CPUS
    jne bad
#if defined(MP_PAGED_WORK)
    /* Same user buffer address, different CR3 and backing RAM per CPU.
       The negative control maps different addresses onto the SAME RAM. */
    imul edx, esi, 4096
    lea eax, [edx+0x40000]
    mov dword ptr [eax], 0x83
    mov dword ptr [eax+0xfec], 0xfec00083
    lea ebx, [edx+0x50003]
    mov [eax+8], ebx
#if defined(MP_ALIAS)
    mov dword ptr [edx+esi*4+0x50000], 0x60003
#elif defined(MP_EDGE)
    /* The same three linear addresses on every CPU. Page three
       aliases page two of the preceding CPU through a different CR3. */
    /* Keep all sixteen pages above the stacks at 6F000h..76FFFh. */
    lea ebx, [edx*2+0x80003]
    mov [edx+0x50000], ebx
    add ebx, 4096
    mov [edx+0x50004], ebx
    sub ebx, 8192
    mov [edx+0x50008], ebx
#else
    lea ebx, [edx+0x60003]
#if defined(MP_CODE)
    /* The BSP's private word is below, but shares the physical
       page with, all running code. Reserve no such writable page. */
    test esi, esi
    jnz 1f
    mov ebx, 0x1f003
1:
#endif
    mov [edx+0x50000], ebx
#if defined(MP_MIRROR)
    mov [edx+0x50004], ebx
#endif
#endif
    mov cr3, eax
    mov eax, cr4
    or eax, 16
    mov cr4, eax
    mov eax, cr0
    or eax, 0x80010000
    mov cr0, eax
#if !defined(MP_NOIRQ)
    mov dword ptr [0xfee003e0], 0xb
    mov dword ptr [0xfee00320], 0x20082
    imul eax, esi, 317
    add eax, 124987
    mov [0xfee00380], eax
    sti
#endif
#if defined(MP_SLEEP)
    /* The APs with odd IDs sleep while the even ones execute in
       distinct address spaces. Wake them only by their own timers.
       They must all rejoin the same barrier before the second job. */
    test esi, 1
    jz 2f
    mov ecx, 40
1:  hlt
    loop 1b
    lock bts dword ptr [0x26600], esi
2:
#endif
#endif
init_job:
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
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING) || defined(DOT)
    mov ecx, cr0
    and ecx, -13
    mov cr0, ecx
    mov ecx, cr4
    or ecx, 0x200
    mov cr4, ecx
    movdqu xmm2, [esi]
    pxor xmm0, xmm0
#endif
#if (defined(FLOATING) || defined(DOT)) && !defined(MP_STREAM)
#include "Work/float.inc"
#endif
#if defined(MP_STREAM)
    push esi
    call user_buffer
    mov edi, esi
#if defined(MP_CROSS)
    mov ecx, 2048
#else
    mov ecx, 1024
#endif
    cld
#if defined(FLOATING)
    /* Keep all 1024 single-precision inputs positive, normal and
       distinct, and give each CPU a different starting mantissa. */
    push eax
    ror eax, 13
1:  stosd
    add eax, 0x5003
    loop 1b
    pop eax
#else
    rep stosd
#endif
    xor edi, edi
    pop esi
#elif defined(MP_PAGED_WORK)
    push esi
    call user_buffer
    mov [esi], eax
    mov [esi+4], ebx
    mov [esi+8], edx
    mov [esi+12], edi
    pop esi
#endif
#if defined(MP_FIXED)
    /* Warm-up is not part of the result. Reinitialize every job,
       including the first on each CPU, after the start barrier. */
    cmp dword ptr [0x26000], 0x52530001
    jne warm
    mov dword ptr [esi+48], 1
    mov ecx, GROUPS * 65536
    jmp enter
warm:
#endif
    mov ecx, 65536
    jmp enter
#if defined(MP_PAGED_WORK)
user_buffer:
#if defined(MP_ALIAS)
    mov esi, [0xfee00020]
    shr esi, 12
    add esi, 0x800000
#else
    mov esi, 0x800000
#endif
    ret
#elif defined(MP_STREAM)
user_buffer:
    sub esi, 0x26100
    shl esi, 7
    add esi, 0x40000   /* 8 KiB per job */
    ret
#endif
enter:
#if defined(MP_PAGED_WORK) || defined(MP_STREAM)
    push esi
    call user_buffer
#endif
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
#if defined(MP_MIXED)
    /* Send odd CPUs through a single trace of comparable length.
       Do not use elapsed host time to choose a path. */
    test dword ptr [0xfee00020], 0x1000000
    jz kernel
1:  add eax, [esi]
    xor edx, eax
    rol eax, 3
    xor [esi+4], edx
    add edx, [esi+4]
    ror edx, 5
    sub ecx, 1
    jnz 1b
    jmp done_job
#endif
    jmp kernel
kernel:
#if defined(MP_GRAPH) && defined(MP_EDGE)
    /* The page reached halfway through the kernel is also written
       by another CPU. Stop before that first non-private word. */
    add eax, [esi+edi*4]
    xor eax, ebx
    jns 1f
    add edx, 0x8a3e72d1
    adc ebx, eax
    xor ebx, edx
    sub ebx, 0x32cdd351
    adc eax, ebx
    jmp 2f
1:  xor edx, eax
    sub ebx, edx
2:  inc dword ptr [esi+8192]
    inc edi
    and edi, 2047
    sub ecx, 1
    jnz kernel
#elif defined(MP_GRAPH)
    /* This is a diamond, not a single trace with a short skip.
       Deadlines may land anywhere, including between carry users. */
#if defined(MP_TREE)
    add eax, [esi+4]
    xor eax, [esi+8]
#else
    add eax, ebx
    xor eax, edx
#endif
    jns 1f
    add edx, 0x8a3e72d1
    adc edi, eax
    xor ebx, edx
    sub ebx, 0x32cdd351
    adc eax, edi
    jmp 2f
1:  xor edx, eax
    lea ebx, [ebx+edx*4+147]
    add edi, ebx
    xor eax, edi
2:  add edx, eax
    xor ebx, edi
#if defined(MP_MIRROR)
    mov [esi+4100], ebx
    mov [esi+4104], edx
#elif defined(MP_TREE)
    mov [esi+4], ebx
    mov [esi+8], edx
#endif
    sub ecx, 1
    jnz kernel
#elif defined(MP_EDGE)
    /* The next page just beyond each first page is written by
       the following CPU. The final partial quantum must see the
       same value as the serial scheduler when EDI reaches 1024. */
    add eax, [esi+edi*4]
#if defined(MP_PAGED_WORK)
    inc dword ptr [esi+8192]
#else
    inc dword ptr [esi-4096]
#endif
    rol eax, 3
    inc edi
    and edi, 2047
    sub ecx, 1
    jnz kernel
#elif defined(MP_STREAM) && defined(FLOATING)
    /* Different page per CPU. Walk one page of 256 vectors, then
       restart. The two half steps can be split by the APIC timer. */
    mov edi, 256
1:  movaps xmm1, [esi]
    .rept 4
    sqrtps xmm1, xmm1
    addps xmm0, xmm1
    .endr
    add esi, 8
    add esi, 8
    dec edi
    jnz 1b
    sub esi, 4096
    sub ecx, 256
    jnz kernel
#elif defined(MP_STREAM)
    /* A changing pointer revisits every word. A second virtual page
       can map the same physical data. The load must observe the
       intermediate store before the last write to that word. */
    add eax, [esi+edi*4]
    xor [esi+edi*4], ebx
    rol eax, 5
#if defined(MP_MIRROR)
    mov edx, [esi+edi*4+4096]
#else
    mov edx, [esi+edi*4]
#endif
    xor ebx, eax
    add edx, ebx
    mov [esi+edi*4], edx
#if defined(MP_CROSS)
    inc edi
    and edi, 2047
#else
    add edi, 37
    and edi, 1023
#endif
    sub ecx, 1
    jnz kernel
#elif defined(MP_TABLE)
    /* A common read-only constant in the boot sector, plus a private
       page with two different widths, duplicate addresses and an
       independent register base. All CPUs must see the same table. */
    add eax, [0x1fc30]
    xor [esi], eax
    movzx ebx, byte ptr [0x1fc34]
    add ebx, [esi]
    xor [esi+8], ebx
    ror eax, 3
    sub ecx, 1
    jnz kernel
#elif defined(MP_SPARSE)
    /* Each span crosses other CPUs' spans. Individual words do not.
       Preloaded slots retain their original relative displacements. */
    add eax, [esi]
    mov [esi+0x900], eax
    add ebx, [esi+0x900]
    xor [esi+4], ebx
    ror eax, 3
    sub ecx, 1
    jnz kernel
#elif defined(MP_PARTIAL)
    /* Read only the last byte of the preceding CPU's output via
       an unaligned word, while writing to a private address. */
    movzx ebx, word ptr [esi-61]
    add eax, ebx
    mov [esi], eax
    ror eax, 3
    sub ecx, 1
    jnz kernel
#else
#include "Work/loop.inc"
#endif
done_job:
#if defined(MP_OVERLAP) || defined(MP_PAGED_WORK) || defined(MP_STREAM)
    pop esi
#endif
    cmp dword ptr [esi+48], 0
    jne complete
    inc dword ptr [esi+48]
    lock inc dword ptr [0x2600c]
    /* The negative controls count every committed group. Keep barrier
       polls out of the worker kernels, even if a timer splits the last
       iteration and one CPU can legally poll while another finishes. */
#if defined(MP_ALIAS) || defined(MP_CODE) || defined(MP_PARTIAL) || defined(MP_OVERLAP)
#define MP_POLL pause
#else
#define MP_POLL
#endif
1:  MP_POLL
    cmp [0x2600c], ebp
    jne 1b
    cmp esi, 0x26100
    jne 2f
    mov dword ptr [0x26000], 0x52530001
2:  MP_POLL
    cmp dword ptr [0x26000], 0x52530001
    jne 2b
#if defined(MP_FIXED)
next_job:
    sub esi, 0x26100
    shr esi, 6
    jmp init_job
#else
    mov ecx, GROUPS * 65536
    jmp enter
#endif
complete:
#if defined(MP_PAGED_WORK) && !defined(MP_NOIRQ)
    cli
    mov dword ptr [0xfee00380], 0
#endif
#if defined(MP_PAGED_WORK) || defined(MP_STREAM)
    pushad
    mov edi, esi
    call user_buffer
    mov ecx, 4
    rep movsd
    popad
#endif
    mov [esi+16], eax
    mov [esi+20], ebx
    mov [esi+24], edx
    mov [esi+28], edi
#if defined(PIXELS) || defined(SHUFFLE) || defined(FLOATING) || defined(DOT)
    movdqu [esi+32], xmm0
#endif
#if defined(MP_FIXED)
    /* Cyclic distribution of the same eight seeded jobs on any
       CPU count. Recover the original CPU ID for the end barrier. */
    add esi, CPUS * 64
    cmp esi, 0x26100 + 8 * 64
    jb next_job
    sub esi, 8 * 64
#endif
    lock inc dword ptr [0x26004]
    cmp esi, 0x26100
    jne park
3:  MP_POLL
#undef MP_POLL
    cmp [0x26004], ebp
    jne 3b
    mov dword ptr [0x26008], 0x9821
#if defined(MP_FIXED)
    mov dword ptr [0x26010], 8
    mov dword ptr [0x26000], 0x52530001 + GROUPS * (8 / CPUS)
#else
    mov dword ptr [0x26000], 0x52530001 + GROUPS
#endif
park:
    cli
    hlt
    jmp park
bad:
    mov [0x26000], edi
    jmp park
#if defined(MP_PAGED_WORK)
    .org 0x3d0
timer:
    /* Include the interrupted PC and loop counter in the frame trace. */
    push eax
    push edx
    mov eax, [0xfee00020]
    shr eax, 24
    inc dword ptr [0x26400+eax*4]
    mov edx, [esp+8]
    xor edx, ecx
    add [0x26500+eax*4], edx
    mov dword ptr [0xfee000b0], 0
    pop edx
    pop eax
    iretd
#endif
