/*
 * Self-contained PC-98 2HD boot sectors for Scripts/benchmark-core.
 * No DOS, ROM, fonts, user files or host clock. The BIOS loads 1024 bytes
 * at 1fc0:0000. Each test updates a progress counter at physical 26000h.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
.intel_syntax noprefix
.text
.code16
boot_start:
    cli
    cld
    push cs
    pop ds
    mov ax, 0x2600
    mov es, ax
    xor di, di
    xor ax, ax
    mov cx, 12
    rep stosw

#if defined(PM)
    out 0xf2, al                    /* enable A20 */
#if defined(USER)
    lgdt [0xb0]
#else
    lgdt [0x90]
#endif
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long 0x1fd00
    .short 8

    .org 0x70
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
#if defined(CS_LIMIT)
    .quad 0x00409a05000003ff       /* executable, base 50000h, limit 3ffh */
#else
    .quad 0x00409205000003ff       /* writable, base 50000h, limit 3ffh */
#endif
#if defined(USER)
    .quad 0x00cffa000000ffff, 0x00cff2000000ffff /* user CS and DS */
    .quad 0x000089029000007e       /* 32-bit TSS at 29000h */
    .org 0xb0
    .short 55
#else
    .org 0x90
    .short 31
#endif
    .long 0x1fc70
    .short 0x7ff
    .long 0x28000

    .org 0x100
.code32
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x70000
    mov fs, ax
    mov gs, ax
#if defined(PAGING)
    /* Identity-map the first 4 MiB with initially clear A/D bits. */
    mov edi, 0x40000
    xor eax, eax
    mov ecx, 2048
    rep stosd
#if defined(USER)
    mov dword ptr [0x40000], 0x41007
#else
    mov dword ptr [0x40000], 0x41003
#endif
    mov edi, 0x41000
    mov ecx, 1024
#if defined(USER)
    mov eax, 7
#else
    mov eax, 3
#endif
1:  stosd
    add eax, 4096
    loop 1b
#if defined(USER)
    mov dword ptr [0x4114c], 0x53003 /* supervisor-only, present and writable */
#endif
    mov eax, 0x40000
    mov cr3, eax
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    jmp 2f
2:
#endif
#if defined(FAULT) || defined(REWRITE)
    /* Repair a missing or protected page, then retry the faulting instruction. */
#if defined(USER)
    lidt [0x1fcb6]
#else
    lidt [0x1fc96]
#endif
    mov dword ptr [0x28070], 0x0008ff00
    mov dword ptr [0x28074], 0x00018e00
#if defined(USER)
    /* Warm the TLB as supervisor. Changing privilege must revoke access
       even though the translation and the host pointer are cached. */
    mov dword ptr [0x53000], 0x925711ab
#if defined(SCAN) || defined(COMPARE)
    xor eax, eax
    mov edi, 0x52000
    mov ecx, 1024
    rep stosd
    mov edi, 0x56000
    mov ecx, 2048
    rep stosd
#endif
    mov edi, 0x29000
    xor eax, eax
    mov ecx, 32
    rep stosd
    mov dword ptr [0x29004], 0x6b000
    mov dword ptr [0x29008], 16
    /* Restrict port A0h via the TSS bitmap. The first IN at CPL 3
       must fault. The handler grants access and retries the same IN. */
    mov word ptr [0x29066], 0x68
    mov byte ptr [0x2907c], 1
    mov byte ptr [0x2907e], 0xff
    mov dword ptr [0x28068], 0x0008ff80
    mov dword ptr [0x2806c], 0x00018e00
    mov ax, 48
    ltr ax
    mov ax, 43
    mov ds, ax
    mov es, ax
    push 43
    push 0x69000
    pushfd
    push 35
    .byte 0x68
    .long 0x1fc00 + (user_entry - boot_start)
    iretd
user_entry:
    mov eax, 0x5a7134a6
user_input:
#if defined(SCAN) || defined(COMPARE)
    .byte 0x66, 0x67                /* the byte operation is unaffected */
#endif
    in al, 0xa0
    test al, 0x20
    jnz user_input                 /* must still consult the TSS on every IN */
    cmp byte ptr [0x2907c], 0
    jne failed
    mov al, 0x80
    test al, 0x80
    jz failed
    test al, 0x7f
    jnz failed
    cmp eax, 0x5a713480
    jne failed
#endif
#if defined(WP)
    mov eax, cr0
    or eax, 0x10000
    mov cr0, eax
#endif
#elif defined(X87) || defined(MEDIA)
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    fninit
#if defined(MADD_CW)
    mov word ptr [0x500fc], MADD_CW
    fldcw [0x500fc]
#else
#define MADD_LO 0x096f5f76
#define MADD_HI 0x407e915e
#endif
#if defined(PROJECT) || defined(CLIP)
    /* Two arrays with different strides and page boundaries. */
    mov dword ptr [0x50100], 0x44000000   /* 512 */
    mov dword ptr [0x50104], 0x3f400000   /* 3/4 */
    mov dword ptr [0x50108], 0x3f000000   /* 1/2 */
    mov esi, 0x52f00
    xor ecx, ecx
1:  movzx eax, cl
    sub eax, 128
    mov [esi], ax
    imul eax, ecx, 13
    movzx eax, al
    sub eax, 128
    mov [esi+2], ax
    mov eax, ecx
    and eax, 63
    lea eax, [eax*2+257]
    mov [esi+4], ax
    add esi, 6
    inc ecx
    cmp ecx, 400
    jb 1b
#elif defined(DOT)
    mov ecx, 400
1:  mov [0x50100], ecx
    fild dword ptr [0x50100]
    fstp dword ptr [0x52000+ecx*4-4]
    mov eax, 401
    sub eax, ecx
    mov [0x50100], eax
    fild dword ptr [0x50100]
    fstp dword ptr [0x52800+ecx*4-4]
    dec ecx
    jnz 1b
#endif
#if defined(MEDIA)
    mov eax, cr4
    or eax, 0x200
    mov cr4, eax
    mov edi, 0x52000
    mov ecx, 2048
#if defined(XMM_FLOAT)
    mov eax, 0x3fc00000
#else
    mov eax, 0x815f2f07
#endif
    rep stosd
#endif
#elif defined(LIMIT) || defined(CS_LIMIT)
    lidt [0x1fc96]
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
#elif defined(RAM_END)
    /* Give the last RAM page two different successors. At one alias
       the next byte is text VRAM. At the other it is normal RAM. */
    mov dword ptr [0x411cc], 0x9f003
    invlpg [0x73000]
    mov byte ptr [0x74000], 0x23
    mov byte ptr [0xa0000], 0x41
#elif defined(ALIAS)
    /* Disjoint linear addresses may overlap in physical memory. */
    mov dword ptr [0x41154], 0x54003
    invlpg [0x55000]
#elif defined(REMAP)
    mov byte ptr [0x60000], 0xb8   /* mov eax, imm32 */
    mov dword ptr [0x60001], 0x60003
    mov dword ptr [0x60005], 0x00c3c801 /* add eax,ecx / ret */
    mov byte ptr [0x62000], 0xb8
    mov dword ptr [0x62001], 0x62003
    mov dword ptr [0x62005], 0x00c3c829 /* sub eax,ecx / ret */
#elif defined(SCAN) || defined(COMPARE)
    mov edi, 0x210000
    mov ecx, 8192
    mov eax, 0x9a5bc123
    rep stosd
#if defined(SCAN)
    mov byte ptr [edi-1], 0
#else
    mov edi, 0x230000
    mov ecx, 8192
    rep stosd
#endif
#endif
    xor eax, eax
    mov ebx, 0x101
    mov edx, 0x452241
    xor edi, edi
    xor esi, esi
    xor ebp, ebp
again:
#if defined(RETRACE)
    mov dx, 0x60
1:  in al, dx
    and al, 0x20
    jnz 1b
2:  in al, 0xa0
    test al, 0x20
    jz 2b
#elif defined(ALU)
    mov ecx, 512
1:  add eax, ebx
    xor edx, eax
    rol edx, 7
    adc ebx, edx
    test edx, 0x200
    jz 2f
    sub ebp, eax
2:  add edi, ebp
    xor eax, edi
    dec ecx
    jnz 1b
#elif defined(DATA)
    mov ecx, 512
1:  mov eax, [0x30000+esi*4]
    add dword ptr [0x50001+edi], ebx
    xor eax, edx
    mov [0x30004+esi*4], eax
    add edx, [0x50000+edi]
    inc esi
    add edi, 20
    and esi, 0x1fff
    and edi, 0x3fff
    dec ecx
    jnz 1b
#elif defined(COPY)
#if defined(HIGH)
    mov edi, 0x210003
#else
    mov edi, 0x30003
#endif
    add eax, 0x31ccbe01
    mov ecx, 7533
    rep stosd
#if defined(HIGH)
    mov esi, 0x210003
    mov edi, 0x230001
#else
    mov esi, 0x30003
    mov edi, 0x50001
#endif
    mov ecx, 7533
    rep movsd
#if defined(HIGH)
    cmp eax, [0x230001]
    jne failed
#endif
#elif defined(BANKS)
    /* Unpaged, 32-bit XMS code and data, bank boundaries and A20.
       Warm a store with a disjoint target before rewriting its own
       next instruction. Re-enable A20 after the same code reads the
       low alias. Compare registers as well as the frame transcript. */
    mov edi, 0x218000
    mov dword ptr [edi], 0x00ba1e89  /* mov [esi],ebx / mov edx,imm32 */
    mov dword ptr [edi+3], 0x41736b21
    mov dword ptr [edi+7], 0x00c3ea31 /* xor edx,ebp / ret */
    mov ecx, 128
    mov esi, 0x110004
1:  add ebx, 0x11234567
    call edi
    cmp [esi], ebx
    jne failed
    cmp edx, 0x41736b21
    jne failed
    add esi, 0x801
    loop 1b
    lea esi, [edi+3]
    call edi
    cmp edx, ebx
    jne failed
    /* Store and load across both 32 KiB HMA slots and two XMS banks. */
    mov [0x107fff], ebx
    mov [0x11fffe], ebx
    cmp [0x107fff], ebx
    jne failed
    cmp [0x11fffe], ebx
    jne failed
    mov [0x103400], ebx
    mov ecx, ebx
    not ecx
    mov [0x3400], ecx
    mov edx, 2
    mov al, 3
    out 0xf6, al
    call read_hma
    cmp esi, ecx
    jne failed
    mov al, 2
    out 0xf6, al
    call read_hma
    cmp esi, ebx
    jne failed
    test edx, edx
    jnz failed
    jmp 2f
read_hma:
    mov esi, [0x103400]
    dec edx
    ret
2:
#elif defined(SPAN)
    /* Odd address across both page and 32 KiB boundaries, then copy
       both ways between low and extended memory. */
    inc eax
    mov edi, 0x21fff9
    mov ecx, 4101
    rep stosd
    mov edi, 0x4fffd
    mov esi, 0x21fff9
    mov ecx, 4101
    rep movsd
    mov edi, 0x237fff
    mov esi, 0x4fffd
    mov ecx, 4101
    rep movsd
    cmp eax, [edi-4]
    jne failed
#elif defined(MEDIA)
    mov esi, 0x52000
#if defined(XMM_FLOAT)
    /* Accumulate 512 aligned vectors of four squares each. Read
       across a page boundary, with no rounding for this input. */
    mov ecx, 512
    pxor xmm0, xmm0
1:  movaps xmm1, [esi]
    mulps xmm1, [esi]
    addps xmm0, xmm1
    add esi, 16
    dec ecx
    jnz 1b
    movd eax, xmm0
    cmp eax, 0x44900000           /* 512 × 1.5² = 1152 */
    jne failed
    cmp dword ptr [esi-4], 0x3fc00000
#else
    /* Blend two interleaved byte streams in RAM and accumulate sums.
       The source is overwritten only after it has been consumed. */
#if defined(MMX)
    mov ecx, 1024
    pxor mm0, mm0
    pcmpeqb mm3, mm3
1:  movq mm1, [esi]
    pxor mm1, mm3
    pavgb mm1, [esi]
    paddd mm0, mm1
    movq [esi], mm1
    add esi, 8
    dec ecx
    jnz 1b
    movd eax, mm0
    emms
    cmp eax, 0x02020000
#else
    mov ecx, 512
    pxor xmm0, xmm0
    pcmpeqb xmm3, xmm3
1:  movdqu xmm1, [esi]
    pxor xmm1, xmm3
    pavgb xmm1, [esi]
    paddd xmm0, xmm1
    movdqu [esi], xmm1
    add esi, 16
    dec ecx
    jnz 1b
    movd eax, xmm0
    cmp eax, 0x01010000
#endif
    jne failed
    cmp dword ptr [esi-4], 0x80808080
#endif
    jne failed
#elif defined(X87_PAGES)
#include "x87-pages.inc"
#elif defined(X87_FLAGS)
#include "x87-flags.inc"
#elif defined(X87_CONTROL)
#include "x87-control.inc"
#elif defined(X87)
    mov ecx, 400
#if defined(SINCOS)
    /* Preserve both results before x87-orbit rounds them to pixels.
       A different libm path can change only the last binary64 bit.
       Compare all 800 binary80 values through the ordinary RAM trace. */
    mov esi, 0x50100
    mov edi, 0x55c00
    mov dword ptr [esi+4], 0x3c800000  /* 1/64 */
1:  mov [esi], ecx
    fild dword ptr [esi]
    fmul dword ptr [esi+4]
    fsincos
    fstp tbyte ptr [edi]
    fstp tbyte ptr [edi+10]
    add edi, 20
    dec ecx
    jnz 1b
    cmp word ptr [edi-12], 0x3ffe      /* 1/2 < cos(1/64) < 1 */
    jne failed
    cmp word ptr [edi-2], 0x3ff8       /* 1/128 < sin(1/64) < 1/64 */
    jne failed
#elif defined(CLIP)
    /* Count points inside a circle. The branch observes the result
       via the traditional x87 status -> AH -> flags sequence. */
    mov dword ptr [0x5010c], 10000
    mov esi, 0x52f00
    xor ebx, ebx
1:  fild word ptr [esi]
    fmul st(0), st(0)
    fild word ptr [esi+2]
    fmul st(0), st(0)
    faddp
    ficomp dword ptr [0x5010c]
    fnstsw ax
    sahf
    jae 2f
    inc ebx
2:  add esi, 6
    dec ecx
    jnz 1b
    cmp ebx, 195
    jne failed
#elif defined(PROJECT) || defined(ORBIT)
    mov edi, 0x55c00
#if defined(INTERLEAVED)
    /* Consume each projected point immediately. This interleaves integer
       work with the x87 loop. Both orderings must produce the same checksum. */
    xor eax, eax
#endif
#if defined(ORBIT)
    /* Plot a circle with FSINCOS. 400 different k/64 radian inputs,
       descending. Scale to 16-bit coordinates before checksumming. */
    mov esi, 0x50100
    mov dword ptr [esi+4], 0x3c800000   /* 1/64 */
    mov dword ptr [esi+8], 0x46800000   /* 16384 */
1:  mov [esi], ecx
    fild dword ptr [esi]
    fmul dword ptr [esi+4]
    fsincos
    fmul dword ptr [esi+8]
    fistp word ptr [edi]
    fmul dword ptr [esi+8]
    fistp word ptr [edi+2]
#else
    /* Rotate, scale and project 400 signed XYZ triples onto the screen.
       Odd positive Z avoids midpoint ties. Check every packed XY pair. */
    mov esi, 0x52f00
1:  fld dword ptr [0x50100]
    fidiv word ptr [esi+4]
    fild word ptr [esi]
    fmul dword ptr [0x50104]
    fild word ptr [esi+2]
    fmul dword ptr [0x50108]
    fsubp st(1), st(0)
    fmul st(0), st(1)
    fistp word ptr [edi]
    fild word ptr [esi]
    fmul dword ptr [0x50108]
    fild word ptr [esi+2]
    fmul dword ptr [0x50104]
    faddp
    fmulp
    fistp word ptr [edi+2]
#if defined(INTERLEAVED)
    rol eax, 5
    xor eax, [edi]
#endif
    add esi, 6
#endif
    add edi, 4
    dec ecx
    jnz 1b
#if !defined(INTERLEAVED)
    mov esi, 0x55c00
    mov ecx, 400
    xor eax, eax
2:  rol eax, 5
    xor eax, [esi]
    add esi, 4
    dec ecx
    jnz 2b
#endif
#if defined(ORBIT)
    cmp eax, 0xd50110a0
#else
    cmp eax, 0x74790244
#endif
    jne failed
#elif defined(DOT)
    /* A dot product over two arrays, indexed by the loop counter. */
    fldz
1:  fld dword ptr [0x52000+ecx*4-4]
    fmul dword ptr [0x52800+ecx*4-4]
    faddp
    dec ecx
    jnz 1b
    fistp dword ptr [0x50100]
    cmp dword ptr [0x50100], 10746800
    jne failed
#elif defined(MADD) || defined(MEMORY)
    /* x <- x * (1 + 2^-10) + 1. Rounding to binary64 on every
       trip through memory changes the last bit of the final result. */
    mov esi, 0x51000
    mov dword ptr [esi+12], 0x3f802000
#if defined(MEMORY)
    mov dword ptr [esi+1], 0
    mov dword ptr [esi+5], 0
    mov dword ptr [esi+16], 0
    mov dword ptr [esi+20], 0x3ff00000
1:  fld qword ptr [esi+1]
    fmul dword ptr [esi+12]
    fadd qword ptr [esi+16]
    fstp qword ptr [esi+1]
    dec ecx
    jnz 1b
    cmp dword ptr [esi+1], 0x096f5f75
#else
    fld1
    fld dword ptr [esi+12]
    fldz
1:  fmul st(0), st(1)
    fadd st(0), st(2)
    dec ecx
    jnz 1b
    fstp qword ptr [esi+1]
    fstp st(0)
    fstp st(0)
    cmp dword ptr [esi+1], MADD_LO
#endif
    jne failed
    cmp dword ptr [esi+5], MADD_HI
    jne failed
#elif defined(DIVIDE)
    /* Harmonic sum. Change both divisor and accumulator each time. */
    fldz
    fldz
1:  fld1
    faddp
    fld1
    fdiv st(0), st(1)
    faddp st(2), st(0)
    dec ecx
    jnz 1b
    fstp st(0)
    fstp qword ptr [0x50100]
    cmp dword ptr [0x50100], 0xa6227d6b
    jne failed
    cmp dword ptr [0x50104], 0x401a479b
    jne failed
#elif defined(INTEGER)
    /* Sum k*(k+1) for k=400..1 with integer loads and stores. */
    mov esi, 0x51000
    mov dword ptr [esi+4], 0
1:  mov [esi], ecx
    fild dword ptr [esi]
    fld1
    faddp
    fimul word ptr [esi]
    fiadd dword ptr [esi+4]
    fistp dword ptr [esi+4]
    dec ecx
    jnz 1b
    cmp dword ptr [esi+4], 21493600
    jne failed
#elif defined(SERIES)
    /* Add sqrt(1)..sqrt(400). Both accumulator and input change on
       every iteration, including after many identical clock slices. */
    fldz
    fldz
1:  fld1
    faddp
    fld st(0)
    fsqrt
    faddp st(2), st(0)
    dec ecx
    jnz 1b
    fstp st(0)
    fistp dword ptr [0x50100]
    cmp dword ptr [0x50100], 5343
    jne failed
#else
    fld1
1:  fld1
    faddp
    fsqrt
    dec ecx
    jnz 1b
    fistp dword ptr [0x50100]
    cmp dword ptr [0x50100], 2
    jne failed
#endif
#elif defined(RAM_END)
    mov ebx, [0x26000]
    xor ebx, 0x12981298
    mov edi, 0x9fffa
    mov byte ptr [edi], 0xb8
    mov [0x73ffb], ebx
    mov byte ptr [edi+5], 0xc3
    call edi
    cmp eax, ebx
    jne failed
    mov edx, [0x73ffc]
    mov ecx, 128
1:  add dword ptr [0x9fffc], 5
    lock or dword ptr [0x73ffc], 0
    add edx, 5
    dec ecx
    jnz 1b
    cmp [0x73ffc], edx
    jne failed
    /* End a four-byte access exactly on the first character. */
    mov dword ptr [0x9fffd], 0x42617283
    cmp dword ptr [0x73ffd], 0x23617283
    jne failed
    mov dword ptr [0x73ffd], 0x24354657
    cmp dword ptr [0x9fffd], 0x42354657
    jne failed
    mov byte ptr [0x74000], 0x23
#elif defined(ALIAS)
    inc eax
    mov esi, 0x54000
    mov edi, 0x55004
    mov [esi], eax
    mov ecx, 1023
    rep movsd
    cmp eax, [0x54ffc]
    jne failed
#elif defined(REMAP)
    mov edi, 0x64000
    mov ebx, [0x26000]
    and ebx, 1
    shl ebx, 13
    or ebx, 0x60003
    mov [0x41190], ebx
    invlpg [edi]
    mov ecx, 0x129
    call edi
    test ebx, 0x2000
    jz 1f
    neg ecx
1:  add ebx, ecx
    cmp eax, ebx
    jne failed
#elif defined(LIMIT)
    mov ax, 24
    mov es, ax
    xor edi, edi
    mov eax, [0x26000]
    mov ecx, 512
    rep stosd
#elif defined(CS_LIMIT)
    /* The opcode fits in CS but the last byte of its immediate does not. */
    mov byte ptr [0x503fc], 0xb8
    .byte 0x9a
    .long 0x3fc
    .short 24
    /* ADD EAX,EBX. The opcode fits exactly. Its ModR/M byte must
       fault before the register operation becomes visible. */
    mov word ptr [0x503ff], 0xd801
    mov eax, 0x12345678
    mov ebx, 0x1357
    .byte 0x9a
    .long 0x3ff
    .short 24
    cmp eax, 0x12345678
    jne failed
    /* Keep the immediate outside CS. IN must fault without touching AL. */
    mov word ptr [0x503ff], 0xa0e4
    .byte 0x9a
    .long 0x3ff
    .short 24
    cmp eax, 0x12345678
    jne failed
    /* LOOP fits at 3fdh, but the taken target is 400h. The fault must
       occur before ECX is changed. The handler retries with RETF. */
    mov dword ptr [0x503fd], 0x00cb01e2
    mov ecx, 2
    .byte 0x9a
    .long 0x3fd
    .short 24
    cmp ecx, 2
    jne failed
    /* Address-size override tests CX only. The target would fault,
       but a count of one must fall through and keep ECX's high half. */
    mov dword ptr [0x503fc], 0xcb01e267
    mov ecx, 0x71230001
    .byte 0x9a
    .long 0x3fc
    .short 24
    cmp ecx, 0x71230000
    jne failed
#elif defined(USER)
    /* The handler grants access after the first fault. Subsequent
       transfers run at CPL 3 with the same translation cached. */
    mov eax, [0x26000]
    mov ecx, 2048
#if defined(SCAN)
    mov edi, 0x52000
    mov al, 0xab
    mov ecx, 8192
    repne scasb
    jne failed
    cmp ecx, 4095
#elif defined(COMPARE)
    mov esi, 0x52000
    mov edi, 0x56000
    repe cmpsd
    je failed
    cmp ecx, 1023
#elif defined(READ_FAULT)
    mov esi, 0x52000
    mov edi, 0x56000
    rep movsd
    cmp dword ptr [0x57000], 0x925711ab
#else
    mov edi, 0x52000
    rep stosd
    cmp [0x53000], eax
#endif
    jne failed
#elif defined(SCAN)
    xor eax, eax
    mov edi, 0x210000
    mov ecx, 32768
    repne scasb
    jne failed
    test ecx, ecx
    jne failed
#elif defined(COMPARE)
    mov edi, 0x210000
    mov esi, 0x230000
    mov ecx, 8192
    repe cmpsd
    jne failed
    test ecx, ecx
    jne failed
#elif defined(FAULT)
#if defined(WP)
    mov dword ptr [0x4114c], 0x53001
#else
    mov dword ptr [0x4114c], 0
#endif
    mov eax, cr3
    mov cr3, eax
    mov eax, [0x26000]
    mov edi, 0x52000
    mov ecx, 2048
    rep stosd
#elif defined(REWRITE)
    /* Rewrite the immediate in MOV EAX, imm32 across a page, then run it. */
    mov edi, 0x60ffe
    mov byte ptr [edi], 0xb8
    mov [edi+1], edx
    mov byte ptr [edi+5], 0xc3
    call edi
    cmp eax, edx
    jne failed
    xor eax, ebx
    add edx, eax
    mov [0x50100], edx

    /* Prime the code cache, then split ADD EAX,EBX between two pages.
       ModR/M is absent. The fault handler maps a non-contiguous page. */
    mov edi, 0x60ffc
    mov dword ptr [edi], 0x0190c089 /* mov eax,eax / nop / add opcode */
    mov word ptr [0x62000], 0xc3d8  /* ModR/M / ret */
    mov dword ptr [0x41184], 0
    invlpg [0x61000]
    mov eax, 0x73124567
    mov ecx, [0x26004]
    call edi
    inc ecx
    cmp [0x26004], ecx
    jne failed
    lea edi, [ebx+0x73124567]
    cmp eax, edi
    jne failed

    /* IN and TEST must fetch the immediate before any side effect.
       Use an unmapped second page for each and check the retry. */
    mov edi, 0x60fff
    mov byte ptr [edi], 0xe4
    mov word ptr [0x62000], 0xc3a0
    mov dword ptr [0x41184], 0
    invlpg [0x61000]
    mov eax, 0x73124567
    call edi
    inc ecx
    cmp [0x26004], ecx
    jne failed
    mov byte ptr [edi], 0xa8
    mov byte ptr [0x62000], 0x80
    mov dword ptr [0x41184], 0
    invlpg [0x61000]
    mov eax, 0x73124567
    call edi
    jnz failed
    inc ecx
    cmp [0x26004], ecx
    jne failed
#else
#error Unsupported 32-bit workload
#endif
    inc dword ptr [0x26000]
    jmp again
failed:
    mov dword ptr [0x26000], 0
    jmp failed

#if defined(X87_CONTROL)
    .org X87_TABLE_OFFSET
    .byte X87_ANSWERS
#endif
#if defined(FAULT) || defined(LIMIT) || defined(CS_LIMIT) || defined(REWRITE)
    .org 0x300
    /* Record the fault and repair the page, segment or instruction. */
#if defined(REWRITE)
    mov [0x26008], eax
    cmp eax, 0x73124567
    jne failed
    push eax
    mov eax, [esp+8]
    mov [0x2600c], eax
    cmp eax, 0x60fff
    jne failed
    mov eax, cr2
    mov [0x26010], eax
    cmp eax, 0x61000
    jne failed
    mov eax, [esp+4]
    mov [0x26014], eax
    test eax, 7
    jne failed
    mov dword ptr [0x41184], 0x62003
    invlpg [0x61000]
    pop eax
#elif defined(CS_LIMIT)
    push eax
    mov eax, [esp+8]
    cmp eax, 0x3fc
    jne 1f
    mov [0x26008], eax
    movzx eax, word ptr [esp+12]
    mov [0x2600c], eax
    mov byte ptr [0x503fc], 0xcb   /* retry with retf */
    jmp 2f
1:  cmp eax, 0x3fd
    jne 3f
    cmp ecx, 2
    jne failed
    mov byte ptr [0x503fd], 0xcb
    jmp 2f
3:  cmp eax, 0x3ff
    jne failed
    mov [0x26010], eax
    movzx eax, word ptr [esp+12]
    mov [0x26014], eax
    mov byte ptr [0x503ff], 0xcb
2:  pop eax
#else
    mov [0x26008], edi
    mov [0x2600c], ecx
#if defined(FAULT)
    push eax
    mov eax, cr2
    mov [0x26010], eax
    mov eax, [esp+4]
    mov [0x26014], eax
    pop eax
#if defined(USER)
    /* Saved ZF must describe the last completed comparison. */
#if defined(SCAN)
    test dword ptr [esp+12], 0x40
    jne failed
#elif defined(COMPARE)
    test dword ptr [esp+12], 0x40
    je failed
#endif
    mov dword ptr [0x4114c], 0x53007
    invlpg [0x53000]
#else
    mov dword ptr [0x4114c], 0x53003
#endif
#else
    push eax
    mov ax, 16
    mov es, ax
    pop eax
    add edi, 0x50000
#endif
#endif
    inc dword ptr [0x26004]
    add esp, 4
    iretd
#if defined(USER)
    .org 0x380
    /* #GP(0) at the first prefix, before modifying AL. */
    cmp eax, 0x5a7134a6
    jne failed
    cmp dword ptr [esp], 0
    jne failed
    cmp word ptr [esp+8], 35
    jne failed
    push edx
    .byte 0xba
    .long 0x1fc00 + (user_input - boot_start)
    cmp [esp+8], edx
    jne failed
    pop edx
    cmp byte ptr [0x2907c], 1
    jne failed
    mov byte ptr [0x2907c], 0
    add esp, 4
    iretd
#endif
#endif

#else
#if defined(HMA)
    /* Move the following real-mode code to FFFF:7FC0. Its instruction
     * stream crosses a 32 KiB dispatch boundary in the high memory area.
     * Exercise the ordinary word handlers and unaligned operands too. */
    out 0xf2, al
    mov ax, 0xffff
    mov es, ax
    mov si, 0x180
    mov di, 0x7fc0
    mov cx, 0x140
    rep movsw
    push es
    mov ax, 0x7fc0
    push ax
    .byte 0xcb                      /* 16-bit RETF, without a 66h prefix */
    .org 0x180
#endif
    mov ax, 0xa000
    mov es, ax
    mov ax, 0x20
    mov cx, 2000
    xor di, di
    rep stosw
    mov ax, 0xa200
    mov es, ax
    mov ax, 0xe1
    mov cx, 2000
    xor di, di
    rep stosw

#if defined(REAL_INT)
    /* Point an IVT entry into its own destination frame. The legacy
       preset reads the entry after writing the return IP and CS. */
    xor ax, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x246
    mov word ptr es:[0x240], 0x340
    mov es:[0x242], cs
    int 0x90
    cmp sp, 0x240
    jne int_failed
    mov ax, 0x6800
    mov ss, ax
    mov esp, 4
    mov word ptr es:[0x208], 0x320
    mov es:[0x20a], cs
    mov word ptr es:[0x20c], 0x320
    mov es:[0x20e], cs
    int 0x82                        /* wrap within the frame */
    cmp sp, 4
    jne int_failed
    mov sp, 0x8000
    /* The same translated CALL runs at 1fc0:0360 and 1ff0:0060.
       A cached absolute return address would corrupt the second one. */
    mov cx, 64
1:  push cx
    .byte 0x9a
    .short 0x360, 0x1fc0
    push cx
    .byte 0x9a
    .short 0x60, 0x1ff0
    cmp sp, 0x8000
    jne int_failed
    loop 1b
    mov word ptr es:[0x208], 0x280   /* same vector, new handler */
    mov al, 0xff
    out 2, al
    out 0x0a, al
#endif
#if defined(STEP)
    /* INT 1 after one ADD. Mask external interrupts while TF and IF
       are set, including on cores that only trap with both bits set. */
    xor ax, ax
    mov es, ax
    mov word ptr es:[4], 0x300
    mov es:[6], cs
    mov al, 0xff
    out 2, al
    out 0x0a, al
#endif
#if defined(TIMER)
    /* IRQ0 on INT 08h, unmask only the interval timer. */
    xor ax, ax
    mov es, ax
    mov word ptr es:[0x20], 0x300
    mov es:[0x22], cs
    mov al, 0xfe
    out 2, al
    mov al, 0x36
    out 0x77, al
    xor al, al
    out 0x71, al
    mov al, 0x08
    out 0x71, al
#endif
#if defined(OPNA_WRITES)
    /* Enable both banks. Table of (port, register, value) from benchmark-sound. */
    mov dx, 0xa460
    mov al, 1
    out dx, al
    mov si, 0x80
    mov cx, OPNA_WRITES
1:  lodsw
    mov dx, ax
    lodsw
    out dx, al
    mov al, ah
    add dx, 2
    out dx, al
    loop 1b
#elif defined(FM)
    /* OPNA channel 1, one carrier. Same ports as TestDisks.fmTone. */
    mov si, 0x380
    mov cx, 14
1:  lodsw
#ifndef FM_PORT
#define FM_PORT 0x188
#endif
    mov dx, FM_PORT
    out dx, al
    mov al, ah
    mov dx, FM_PORT + 2
    out dx, al
    loop 1b
#endif
#if defined(GRAPHICS)
#if defined(FULL)
    mov ch, 0xc0
    mov ah, 0x42
    int 0x18
#endif
    mov ah, 0x40
    int 0x18
#if defined(OVERLAY)
    mov ah, 0x0c
    int 0x18
    mov ax, 0xa000
    mov es, ax
    xor di, di
    mov cx, 2000
    mov ax, 0x0041
    rep stosw
    mov di, 0x2000
    mov cx, 2000
    mov ax, 0x00e1
    rep stosw
#endif
#if defined(PACKED)
    mov al, 7
    out 0x6a, al
    mov al, 0x21
    out 0x6a, al
#endif
#endif
    cli
    mov ax, 0x3000
    mov ds, ax
    mov ax, 0x5000
    mov es, ax
    xor ax, ax
    mov bx, 0x154
    mov dx, 0x7341
    xor di, di
    xor si, si
    xor bp, bp
#if defined(SCAN) || defined(COMPARE)
    push ds
    pop es
    mov ax, 0x714c
    mov cx, 32768
    rep stosw
#endif
again:
#if defined(HMA)
    push cs
    pop ds
    mov cx, 1024
    mov si, 0x205
1:  mov ax, [si]
    xor ax, dx
    add [si+2], ax
    adc dx, [si+1]
    xor [si+3], dl
    add si, 3
    loop 1b
#elif defined(ALU8)
    /* Mix low/high bytes and shared-register operands. */
    mov si, 1024
    mov cx, 0xf457
1:  add al, bl
    xor ah, dl
    adc bh, ah
    or bl, bh
    cmp bh, al
    sbb ch, bh
    mov al, dh
    and cl, bh
    add dl, ch
    test ah, dh
    jz 2f
    xor dl, ah
2:  add dh, al
    dec si
    jnz 1b
    mov [0], dx
#elif defined(ALU)
    mov cx, 1024
1:  add ax, dx
    xor bx, ax
    rol bx, 1
    adc dx, bx
    sub bp, 3
    mov di, bx
    test ax, 0x400
    jz 2f
    xor di, dx
2:  add si, di
    dec cx
    jnz 1b
    mov [0], si
#elif defined(DATA)
    mov cx, 1024
1:  mov ax, [si]
    add ax, [bx+si+16]
    xor [di], dx
    adc [si], bx
    add dx, ax
    mov es:[si], dx
    add si, 2
    add di, 18
    dec cx
    jnz 1b
#elif defined(COPY)
    xor di, di
    mov cx, 16384
    add ax, 0x113
    rep stosw
    push ds
    push es
    pop ds
    xor si, si
    mov cx, 16384
    rep movsw
    pop ds
#elif defined(TIMER)
    inc ax
    xor di, di
    mov cx, 32768
    sti
    rep stosw
    cli
#elif defined(REAL_INT)
    mov cx, 64
    xor di, di
    sti
    std
1:  .byte 0x9a
    .short 0x200, 0x1fc0
    jno int_failed
    cmp ax, 0x8000
    jne int_failed
    cmp sp, 0x8000
    jne int_failed
    loop 1b
    cld
    cli
    cmp di, 64
    jne int_failed
#elif defined(REAL32)
    /* 32-bit indices and dword elements with 16-bit default operands. */
    push ds
    pop es
    add eax, 0x13754923
    mov edi, 0x10003
    mov ecx, 8192
    .byte 0x67
    rep stosd
    mov esi, 0x10003
    mov edi, 0x18005
    mov ecx, 8192
    .byte 0x67
    rep movsd
    mov esi, 0x10003
    mov edi, 0x18005
    mov ecx, 8192
    .byte 0x67
    repe cmpsd
    pushf
    pop ds:[0x8104]
#elif defined(STACK)
    /* Repeated near calls with stack arguments and a branch on the
       checksum, including the original CPU's flag save/restore path. */
    mov cx, 384
1:  push dx
    push bx
    /* Clang defaults to a 32-bit return address for call/ret here. */
    .byte 0xe8                    /* call near ptr16 */
    .short checksum - . - 2
    add dx, ax
    xor bx, ax
    mov [si], dx
    add si, 2
    loop 1b
    jmp checksum_done
checksum:
    push bp
    mov bp, sp
    pushf
    mov ax, [bp+4]
    xor ax, [bp+6]
    test ax, 8
    jz 2f
    add ax, 0x7159
2:  ror ax, 1
    popf
    pop bp
    .byte 0xc2, 4, 0              /* ret 4 with a 16-bit return address */
checksum_done:
#elif defined(STEP)
    xor di, di
    mov ax, 0x7fff
    mov bx, 1
    mov dx, 0x0302
    push dx
#if defined(STEP_IRET)
    push cs
    mov si, 0x181
    push si
#endif
    jmp trace_step
    .org 0x180
trace_step:
#if defined(STEP_IRET)
    .byte 0xcf                    /* iret */
#else
    .byte 0x9d                    /* popf */
#endif
    .byte 0x01, 0xd8              /* add ax,bx */
    cmp di, 0x183                 /* saved IP after the two-byte ADD */
    jne step_failed
    cmp ax, 0x8000
    jne step_failed
    and si, 0x08d5                /* OF SF ZF AF PF CF */
    cmp si, 0x0894
    je step_done
step_failed:
    mov ax, 0x2600
    mov es, ax
    xor ax, ax
    mov es:[0], ax
    mov es:[2], ax
    jmp step_failed
step_done:
    /* By default, test normal execution after the first INT 1.
       REARM_TF also probes the next trap in the same time slice. */
after_step:
    add ax, bx
    adc dx, bx
    test dx, ax
#elif defined(IP_WRAP)
    /* Cross IP=ffffh between opcode and displacement. The untaken path
       increments BX. The taken path wraps back to fff8h and increments DX. */
    mov word ptr [1], 0xcb43
    mov word ptr [0xfff8], 0xcb42
    mov byte ptr [0], 0xf7
    mov byte ptr [0xffff], 0x74
    xor bx, bx
    xor dx, dx
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp dx, 1
    jne bad_branch
    mov byte ptr [0xffff], 0x75
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp bx, 1
    jne bad_branch
    mov byte ptr [0xffff], 0xe2
    xor cx, cx
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp cx, 0xffff
    jne bad_branch
    cmp dx, 2
    jne bad_branch
    mov cx, 1
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp bx, 2
    je branch_ok
bad_branch:
    mov ax, 0x2600
    mov es, ax
    xor ax, ax
    mov es:[0], ax
    mov es:[2], ax
    jmp bad_branch
branch_ok:
    /* ADD AX,BX crosses ffffh. The physically adjacent byte would
       decode as ADD AX,AX. Then rewrite ModR/M and execute again. */
    push es
    mov ax, 0x4000
    mov es, ax
    mov byte ptr es:[0], 0xc0
    pop es
    /* The immediate is at offset 0. The physically adjacent byte is C0h. */
    mov byte ptr [0xffff], 0xa8
    mov word ptr [0], 0xcb01
    mov al, 1
    .byte 0x9a
    .short 0xffff, 0x3000
    jz bad_branch
    mov byte ptr [0xffff], 0x01
    mov word ptr [0], 0xcbd8
    mov ax, 0x101
    mov bx, 0x222
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp ax, 0x323
    jne bad_branch
    mov byte ptr [0], 0xc0
    .byte 0x9a
    .short 0xffff, 0x3000
    cmp ax, 0x646
    jne bad_branch
#elif defined(OVERLAP)
    /* A three-byte pattern forward, then a five-byte pattern backward
       in words. Each copy must read back the newly written bytes. */
    push ds
    pop es
    add bp, 0x391
    mov [0], bp
    mov byte ptr [2], 0x73
    xor si, si
    mov di, 3
    mov cx, 24576
    rep movsb
    cmp [0x6000], bp
    jne bad_copy
    cmp byte ptr [0x6002], 0x73
    jne bad_copy
    mov [0xe000], bp
    mov [0xe002], bx
    mov byte ptr [0xe004], 0x55
    mov si, 0xe003
    mov di, 0xdffe
    mov cx, 10000
    std
    rep movsw
    cld
    cmp [0x91e0], bp
    jne bad_copy
    cmp byte ptr [0x91e4], 0x55
    je copy_ok
bad_copy:
    mov ax, 0x2600
    mov es, ax
    xor ax, ax
    mov es:[0], ax
    mov es:[2], ax
    jmp bad_copy
copy_ok:
#elif defined(REVERSE)
    /* Downward copy into an overlapping destination, then repeat at
       byte distance one in the opposite (data-dependent) direction. */
    push ds
    pop es
    std
    mov di, 0x7ffe
    mov cx, 16384
    add ax, 0x491
    rep stosw
    mov si, 0x7ffe
    mov di, 0x801e
    mov cx, 16384
    rep movsw
    mov si, 0x8000
    mov di, 0x7fff
    mov cx, 53
    rep movsb
    cld
#elif defined(SCROLL)
    mov ax, 0xa800
    mov ds, ax
    mov es, ax
    add bp, 0x317
    mov ax, bp
    xor di, di
    mov cx, 40
    rep stosw
    std
    mov si, 31918
    mov di, 31998
    mov cx, 15960
    rep movsw
    cld
#elif defined(READBACK)
    inc bp
    mov ax, bp
    and al, 1
    out 0xa6, al
    mov ax, 0xb000
    mov es, ax
    mov ax, bp
    mov di, 1
    mov cx, 16000
    rep stosw
    push es
    pop ds
    mov ax, 0x5000
    mov es, ax
    mov si, 1
    mov di, 31
    mov cx, 16000
    rep movsw
#elif defined(SCAN)
    xor di, di
    mov cx, 32768
    mov byte ptr [32767], 0
    xor ax, ax
    repne scasb
    pushf
    pop dx
#elif defined(COMPARE)
    xor si, si
    mov di, 32768
    mov cx, 16384
    repe cmpsw
    pushf
    pop dx
#elif defined(STRINGS)
    /* Vary match position, alignment, flags, DF and the terminating byte. */
    push ds
    pop es
    add bp, 73
    mov bx, bp
    and bx, 0x3fff
    mov byte ptr [bx+0x4000], 0x29
    mov di, 0x4000
    xor si, si
    mov cx, 0x4000
    repe cmpsb
    pushf
    pop ds:[0x8100]
    mov di, 0x4000
    mov cx, 0x4000
    mov al, 0x29
    repne scasb
    pushf
    pop ds:[0x8102]
    std
    mov di, 0x7fff
    mov cx, 0x4000
    repne scasb
    cld
    mov byte ptr [bx+0x4000], 0
#elif defined(TEXT)
    mov dx, 0xa000
    mov es, dx
    mov cx, 2000
    xor di, di
    mov ax, bp
    and ax, 31
    add ax, 0x41
    inc bp
    rep stosw
#elif defined(PLANAR)
    mov dx, 0xa800
    mov es, dx
    mov cx, 16000
    xor di, di
    add ax, 0x317
    rep stosw
    mov dx, 0xb000
    mov es, dx
    xor di, di
    mov cx, 16000
    not ax
    rep stosw
#elif defined(PACKED)
    mov dx, 0xe000
    mov es, dx
    mov ax, bp
    and al, 15
    mov es:[4], al
    xor al, 9
    mov es:[6], al
    mov dx, 0xa800
    mov es, dx
    mov ax, bp
    mov cx, 16384
    xor di, di
    rep stosw
    mov cx, 8192
    not eax
    rep stosd
    add bp, 0x231
#elif defined(GRCG) || defined(RMW) || defined(EGC)
    mov ax, 0xa800
    mov es, ax
#if defined(RMW) || defined(EGC)
    mov ax, bp
    and al, 1
    out 0xa6, al
    out 0xa4, al
#if defined(EGC)
    mov al, 7
    out 0x6a, al
    mov al, 5
    out 0x6a, al
#endif
    mov ax, bp
    and al, 15
    or al, 0xc0
#else
    mov al, 0x80
#endif
    out 0x7c, al
    mov ax, bp
    out 0x7e, al
    not al
    out 0x7e, al
    mov al, ah
    out 0x7e, al
    not al
    out 0x7e, al
    mov cx, 16000
    xor di, di
    rep stosw
    add bp, 0x163
#elif defined(VRAM32)
    /* Dword reads with the high bit set. An odd stride visits all
       alignments and eventually straddles a 32 KiB plane boundary. */
    mov ax, 0xa800
    mov es, ax
    mov ax, bp
    and al, 1
    out 0xa6, al
    mov eax, 0x8800ace1
    mov cx, 512
1:  mov es:[di], eax
    mov ebx, es:[di]
    cmp ebx, eax
    jne 2f
    add eax, 0x110023
    add di, 77
    and di, 0x7fff
    loop 1b
    inc bp
    jmp 3f
2:  mov ax, 0x2600
    mov es, ax
    xor eax, eax
    mov es:[0], eax
    hlt
    jmp 2b
3:
#elif defined(OVERLAY)
    mov ax, 0xa800
    mov es, ax
    xor di, di
    mov cx, 16000
    add bp, 0x37b
    mov ax, bp
    rep stosw
    sti
    hlt
    cli
#elif defined(SCATTER) || defined(STRIPES)
    /* Bound how much of each row changes between interrupts. Repeating
       writes without HLT would eventually dirty the entire plane. */
    mov ax, 0xa800
    mov es, ax
    mov di, bp
    mov cx, 400
1:  add bx, 0x3f1
#if defined(STRIPES)
    mov es:[di], bx
    mov es:[di+4], bx
    mov es:[di+8], bx
    mov es:[di+12], bx
    mov es:[di+16], bx
    mov es:[di+20], bx
    mov es:[di+24], bx
    mov es:[di+28], bx
    add di, 80
#else
    mov es:[di], bl
    add di, 163
    and di, 0x7fff
#endif
    loop 1b
    inc bp
    and bp, 31
    sti
    hlt
    cli
#elif defined(SPARSE)
    mov dx, 0xa800
    mov es, dx
    mov cx, 512
1:  mov ax, es:[di]
    xor ax, bx
    add bx, 77
    mov es:[di], ax
    add di, 82
    and di, 0x7ffe
    loop 1b
#elif defined(MIX)
    mov dx, 0xa800
    mov es, dx
    /* Keep overlapping odd/even stores. A word starting at FFFFh
       would fault on the 286 during pass 253, leaving FM running. */
    and si, 0x7fff
    mov cx, 260
1:  add ax, dx
    xor bx, ax
    rol bx, 1
    adc dx, bx
    mov [si], bx
    add ax, [di]
    inc si
    mov es:[di], ax
    add di, 82
    and di, 0x7ffe
    dec cx
    jnz 1b
#elif defined(PALETTE)
    mov dx, 0xa800
    mov es, dx
    mov cx, 16000
    xor di, di
    rep stosw
    inc bp
    mov al, 1
    out 0x6a, al
    out 0xa8, al
    mov ax, bp
    out 0xaa, al
    rol al, 1
    out 0xac, al
    rol al, 1
    out 0xae, al
#elif defined(BOUNDARY)
    /* Overlapping copies, 16-bit index wrap, DF, BIOS work byte and
       the boundary between text characters and their attributes. */
    push ds
    pop es
    add ax, 0x145
    mov di, 0xfffa              /* wrap after FFFEh, no split word */
    mov cx, 80
    rep stosw
    mov si, 2
    mov di, 5
    mov cx, 197
    rep movsb
    std
    mov di, 6
    mov cx, 144
    rep movsw
    cld
    mov dx, 0xa000
    mov es, dx
    mov di, 0x1ff3
    mov cx, 121
    rep stosw
    xor dx, dx
    mov es, dx
    mov di, 0x453
    mov cx, 10
    rep stosb
#elif defined(RS_POLL)
    /* Re-establish DX on the backward edge, then check a counted loop
       on the opposite signal level. Leave flags and indexes observable. */
1:  mov dx, 0xa0
    in al, dx
    test al, 0x20
    jz 1b
    mov [0], ax
    mov cx, 131
    mov dx, 0x60
2:  in al, dx
    and al, 0x20
    jnz 2b
    loop 2b
    pushf
    pop word ptr [2]
    mov [4], cx
    mov [6], ax
#elif defined(RETRACE)
    mov cx, 256
1:  in al, 0xa0
    test al, 0x20
    jz 1b
    loop 1b
#elif defined(DISK)
    /* Read the first 2HD sector through the floppy BIOS into ES:BP.
       Overwrite its first byte before every read to detect stale data. */
    xor bp, bp
    mov byte ptr es:[0], 0
    mov ax, 0x4690
    mov bx, 1024
    mov cx, 0x0300
    mov dx, 1
    sti
    int 0x1b
    cli
    jc disk_failed
    cmp word ptr es:[0], 0xfcfa   /* cli / cld */
    je disk_ok
disk_failed:
    mov ax, 0x2600
    mov es, ax
    xor ax, ax
    mov es:[0], ax
    mov es:[2], ax
    jmp disk_failed
disk_ok:
#elif defined(RS_DELAY)
    /* Old DOS software often waits in a register-only loop. Keep
       interrupts live. Both the pause and the state seen mid-lap
       must agree, even when the initial count wraps through zero. */
    sti
    xor cx, cx
1:  loop 1b
    mov bx, 30000
2:  dec bx
    jnz 2b
    mov dx, 0x005a
3:  inc dh
    jnz 3b
    cli
#elif defined(IDLE)
    sti
    hlt
#else
#error Unsupported 16-bit workload
#endif
    push es
    push ax
    mov ax, 0x2600
    mov es, ax
    inc word ptr es:[0]
    jnz 1f
    inc word ptr es:[2]
1:  pop ax
    pop es
#if defined(STEP) && !defined(REARM_TF)
    jmp after_step
#else
    jmp again
#endif

#if defined(REAL_INT)
    .org 0x200
    mov ax, 0x7fff
    stc
    adc ax, 0
    int 0x82
    .byte 0xcb
    .org 0x280
    pusha
    mov bp, sp
    mov ax, [bp+20]
    and ax, 0x0fd5
    cmp ax, 0x0e94                 /* OF DF IF SF AF PF */
    jne int_failed
    pushf
    pop ax
    and ax, 0x0600
    cmp ax, 0x0400                 /* DF still set, IF cleared */
    jne int_failed
    push ds
    push es
    mov ax, cs
    mov ds, ax
    mov ax, 0x1234
    int 0x83
    cmp ax, 0x1235
    jne int_failed
    pop es
    pop ds
    inc word ptr [bp]              /* increment the saved DI */
    popa
    iret
    .org 0x320
    inc ax
    iret
    .org 0x340
int_failed:
    cli
    mov ax, 0x2600
    mov es, ax
    mov dword ptr es:[0], 0
    hlt
    jmp int_failed
    .org 0x360
    mov dx, cs
    .byte 0x9a
    .short 0x180, 0x1fe0
    mov ax, cs
    cmp dx, ax
    jne 1f
    .byte 0xca, 2, 0
    .org 0x380
    mov bp, sp
    cmp [bp+2], dx
    jne 1f
    .byte 0xcb
1:  .byte 0xea
    .short 0x340, 0x1fc0
#endif
#if defined(STEP)
    .org 0x300
    mov bp, sp
    mov di, [bp]
    mov si, [bp+4]
    and word ptr [bp+4], 0xfcff   /* clear TF and IF in the return frame */
    iret
#endif
#if defined(TIMER)
    .org 0x300
    push ax
    push es
    mov ax, 0x2600
    mov es, ax
    inc word ptr es:[4]
    cmp cx, 32768
    jae 1f
    jcxz 1f
    inc word ptr es:[6]
    mov es:[8], cx
    mov es:[10], di
1:  mov al, 0x20
    out 0, al
    pop es
    pop ax
    iret
#endif
#if defined(OPNA_WRITES)
    .org 0x80
#elif defined(FM)
    .org 0x380
    .byte 0x22,0, 0x27,0, 0xb0,7, 0xb4,0xc0, 0x30,1, 0x40,0, 0x50,31
    .byte 0x60,0, 0x70,0, 0x80,15, 0x90,0, 0xa4,0x2c, 0xa0,0x9d, 0x28,16
#endif
#endif
