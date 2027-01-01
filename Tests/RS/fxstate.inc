/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Abridged tags refer to PHYSICAL x87 registers, data to LOGICAL ST(i).
 * Exercise the control word, MXCSR mask, software space and both forms
 * of #GP without allowing a rejected restore to change live registers. */
    mov dword ptr [0x28068], 0x0008ff80
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28038], 0x0008ffa0
    mov dword ptr [0x2803c], 0x00018e00
    lidt [0x1fc6e]
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x600
    mov cr4, eax
    xor ebp, ebp
    xor ebx, ebx
    mov dword ptr [0x4001c], -1
    mov dword ptr [0x401d0], 0x8675309
    mov dword ptr [0x401fc], 0x51525354
    mov dword ptr [0x42000], 0x3f80
    ldmxcsr [0x42000]
    fninit
    fld1
    fldz
    pcmpeqd xmm7, xmm7
    fxsave [0x40000]
    cmp dword ptr [0x4001c], 0xffff
    jne failed
    cmp word ptr [0x40002], 0x3000
    jne failed
    cmp byte ptr [0x40004], 0xc0
    jne failed
    cmp word ptr [0x40028], 0
    jne failed
    cmp word ptr [0x40038], 0x3fff
    jne failed
    cmp dword ptr [0x40018], 0x3f80
    jne failed
    cmp dword ptr [0x4011c], -1
    jne failed
    cmp dword ptr [0x401d0], 0x8675309
    jne failed
    cmp dword ptr [0x401fc], 0x51525354
    jne failed
    inc edi
    pxor xmm7, xmm7
    fninit
    fxsave [0x40001]
    fxrstor [0x40002]
    cmp ebp, 2
    jne failed
    inc edi
    mov dword ptr [0x40018], 0x10000
    fxrstor [0x40000]
    cmp ebp, 3
    jne failed
    movd eax, xmm7
    test eax, eax
    jnz failed
    fnstsw ax
    test ax, ax
    jnz failed
    stmxcsr [0x42000]
    cmp dword ptr [0x42000], 0x3f80
    jne failed
    inc edi
    mov dword ptr [0x40018], 0x5f80
    mov word ptr [0x40000], 0x007f
    mov eax, cr0
    or eax, 8
    mov cr0, eax
    fxrstor [0x40000]
    cmp ebx, 1
    jne failed
    stmxcsr [0x42000]
    cmp dword ptr [0x42000], 0x5f80
    jne failed
    movd eax, xmm7
    cmp eax, -1
    jne failed
    fnstenv [0x43000]
    cmp word ptr [0x43008], 0x1fff
    jne failed
    inc edi
    fstp st(0)
    mov dword ptr [0x42000], 0x33000000
    fadd dword ptr [0x42000]
    fld1
    fsubp st(1), st(0)
    fstp dword ptr [0x42000]
    cmp dword ptr [0x42000], 0
    jne failed
    inc edi
    /* Chosen RS policy: OSFXSR=0 leaves XMM and MXCSR untouched. */
    mov eax, cr4
    and eax, ~0x200
    mov cr4, eax
    mov dword ptr [0x40018], -1
    mov dword ptr [0x40110], 0
    fxrstor [0x40000]
    fxsave [0x40000]
    or eax, 0x200
    mov cr4, eax
    movd eax, xmm7
    cmp eax, -1
    jne failed
    cmp dword ptr [0x40110], 0
    jne failed
    cmp dword ptr [0x40018], -1
    jne failed
    cmp ebp, 3
    jne failed
    lfence
    mfence
    sfence
    jmp fx_ok
    .org 0x380
    pop edx
    test edx, edx
    jne failed
    inc ebp
    add dword ptr [esp], 7
    iretd
    .org 0x3a0
    clts
    inc ebx
    iretd
fx_ok:
