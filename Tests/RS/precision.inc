/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * The two operands below are exactly representable in all three
 * precisions. The residual (1 + x) - 1, however, depends on PC.
 * Exercise both memory arithmetic and the register-only RS path. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    fninit
    sub esp, 16
    mov dword ptr [esp+4], 0x33000000  /* 2^-25 */
    mov dword ptr [esp+8], 0x24800000  /* 2^-54 */
    mov dword ptr [esp+12], 0x3f800000
.macro residual cw, a, b
    inc edi
    mov word ptr [esp], \cw
    fldcw [esp]
    fnclex
    fld1
    fadd dword ptr [esp+4]
    fsub dword ptr [esp+12]
    fstp dword ptr [esp]
    cmp dword ptr [esp], \a
    jne failed
    inc edi
    fld1
    fld dword ptr [esp+8]
    faddp st(1), st(0)
    fld1
    fsubp st(1), st(0)
    fstp dword ptr [esp]
    cmp dword ptr [esp], \b
    jne failed
    fnstsw ax
    and eax, 0x3820
    .if \b == 0
        cmp eax, 0x20
    .endif
    jne failed
.endm
    residual 0x007f, 0, 0
    residual 0x027f, 0x33000000, 0
    residual 0x037f, 0x33000000, 0x24800000

    /* Saving the x87 resets PC. Restoring it must bind PC and RC
       again. Upward rounding produces one single-precision ulp. */
    inc edi
    mov word ptr [esp], 0x087f
    fldcw [esp]
    fnsave [0x40000]
    fnstcw [esp]
    cmp word ptr [esp], 0x37f
    jne failed
    frstor [0x40000]
    fld1
    fadd dword ptr [esp+4]
    fsub dword ptr [esp+12]
    fstp dword ptr [esp]
    cmp dword ptr [esp], 0x34000000
    jne failed
    add esp, 16
    fninit
