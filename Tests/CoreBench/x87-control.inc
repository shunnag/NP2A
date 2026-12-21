/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Run all twelve x87 precision and rounding combinations. A row made
 * by x87_answers() contains CW, two significands, two shorts and a double.
 * Keep looping to allow a state save in the middle of a calculation. */
    mov ebp, 0x50000
    mov esi, 0x1fc00 + X87_TABLE_OFFSET
    mov ebx, 12
    mov dword ptr [ebp], 2
    mov dword ptr [ebp+4], 3
    mov dword ptr [ebp+8], 0x40200000   /* 2.5 */
    mov dword ptr [ebp+24], 0x3f802000  /* 1 + 2^-10 */
next_mode:
    fldcw [esi]
    fnclex
    fild dword ptr [ebp]
    fsqrt
    mov dx, 0x3fff
    call check_extended

    /* FNSAVE resets the control word. The division after FRSTOR must
       use the original precision and round a negative result correctly. */
    fnclex
    fld1
    fchs
    fnsave [ebp+32]
    frstor [ebp+32]
    fidiv dword ptr [ebp+4]
    mov dx, 0xbffd
    call check_extended

    /* The reverse form must give the same -1/3 and exception flags. */
    fnclex
    fild dword ptr [ebp+4]
    fld1
    fchs
    fdivrp st(1), st(0)
    sub esi, 8
    call check_extended

    fld dword ptr [ebp+8]
    fld st(0)
    fchs
    fistp word ptr [ebp+14]
    fistp word ptr [ebp+12]
    mov eax, [ebp+12]
    cmp eax, [esi+2]
    jne failed

    fld1
    fld dword ptr [ebp+24]
    fldz
    mov ecx, 400
1:  fmul st(0), st(1)
    fadd st(0), st(2)
    dec ecx
    jnz 1b
    fstp qword ptr [ebp+12]
    fstp st(0)
    fstp st(0)
    mov eax, [ebp+12]
    cmp eax, [esi+6]
    jne failed
    mov eax, [ebp+16]
    cmp eax, [esi+10]
    jne failed

    /* FSCALE must retain all 64 bits of (1 + 2^-63) even at PC=00. */
    mov dword ptr [ebp+12], 1
    mov dword ptr [ebp+16], 0x80000000
    mov word ptr [ebp+20], 0x3fff
    fld1
    fld tbyte ptr [ebp+12]
    fscale
    fstp tbyte ptr [ebp+12]
    fstp st(0)
    cmp dword ptr [ebp+12], 1
    jne failed
    cmp dword ptr [ebp+16], 0x80000000
    jne failed
    cmp word ptr [ebp+20], 0x4000
    jne failed

    /* Compare both subtract directions with adding -1. Subtracting
       one from the FSCALE result leaves exactly 1 + 2^-62 at PC=11
       but must round at PC=00 and PC=10. */
    fld tbyte ptr [ebp+12]
    fld1
    fchs
    faddp st(1), st(0)
    fld tbyte ptr [ebp+12]
    fld1
    fsubp st(1), st(0)
    fcomp st(1)
    fnstsw ax
    sahf
    jp failed
    jne failed
    fld1
    fld tbyte ptr [ebp+12]
    fsubrp st(1), st(0)
    fcompp
    fnstsw ax
    sahf
    jp failed
    jne failed
    add esi, 14
    dec ebx
    jnz next_mode
    jmp done

check_extended:
    fstp tbyte ptr [ebp+12]
    fnstsw ax
    and ax, 0x38ff
    cmp ax, 0x20             /* empty stack, only inexact */
    jne failed
    mov eax, [ebp+12]
    cmp eax, [esi+2]
    jne failed
    mov eax, [ebp+16]
    cmp eax, [esi+6]
    jne failed
    cmp dx, [ebp+20]
    jne failed
    add esi, 8
    ret
done:
