/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Default masked x87 exceptions. Check the status word after each pop
 * and verify that exact operations preserve existing sticky flags. */
    mov ebp, 0x50000
    mov dword ptr [ebp], 0
    mov dword ptr [ebp+4], 3
    fnclex

    fld1
    fidiv dword ptr [ebp]
    fstp tbyte ptr [ebp+8]
    cmp dword ptr [ebp+8], 0
    jne failed
    cmp dword ptr [ebp+12], 0x80000000
    jne failed
    cmp word ptr [ebp+16], 0x7fff
    jne failed
    mov dx, 0x04                 /* divide by zero */
    call check_flags
    fld1
    fadd st(0), st(0)
    fstp st(0)
    call check_flags
    fldz
    fidiv dword ptr [ebp]
    fstp st(0)
    mov dx, 0x05                 /* invalid and previous zero divide */
    call check_flags

    fnclex
    mov dword ptr [ebp+8], -1
    mov dword ptr [ebp+12], -1
    mov word ptr [ebp+16], 0x7ffe
    fld tbyte ptr [ebp+8]
    fadd st(0), st(0)            /* largest finite number, doubled */
    fstp st(0)
    mov dx, 0x28                 /* overflow and inexact */
    call check_flags

    fnclex
    mov dword ptr [ebp+8], 0
    mov dword ptr [ebp+12], 0x80000000
    mov word ptr [ebp+16], 1
    fld tbyte ptr [ebp+8]
    fidiv dword ptr [ebp+4]     /* smallest normal number, divided by 3 */
    fstp st(0)
    mov dx, 0x30                 /* underflow and inexact */
    call check_flags
    fnclex
    xor edx, edx
    call check_flags
    jmp flags_ok

check_flags:
    fnstsw ax
    and ax, 0x38ff               /* TOP and exception bits */
    cmp ax, dx
    jne failed
    ret
flags_ok:
