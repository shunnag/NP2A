/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Compare the register and unaligned memory versions of the recurrence
 * in Tests/CoreBench/boot.S in a paged Win32 process. */
.intel_syntax noprefix
.text
#ifndef LAB_X87
.set @feat.00, 1
.globl _run_pair
#endif
_run_pair:
    push esi
    push edi
    mov edi, [esp+12]       /* control word and four expected DWORDs */
    mov edx, [esp+16]       /* number of pairs */
    sub esp, 32
    mov esi, esp
    fnstcw [esi+24]
    fninit
    fldcw [edi]
    mov dword ptr [esi+12], 0x3f802000    /* 1 + 2^-10 */
    mov dword ptr [esi+16], 0
    mov dword ptr [esi+20], 0x3ff00000    /* 1 */
next_pair:
    mov ecx, 400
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
    mov eax, 1
    mov ecx, [esi+1]
    cmp ecx, [edi+4]
    jne done
    mov ecx, [esi+5]
    cmp ecx, [edi+8]
    jne done

    mov ecx, 400
    mov dword ptr [esi+1], 0
    mov dword ptr [esi+5], 0
2:  fld qword ptr [esi+1]
    fmul dword ptr [esi+12]
    fadd qword ptr [esi+16]
    fstp qword ptr [esi+1]
    dec ecx
    jnz 2b
    mov eax, 2
    mov ecx, [esi+1]
    cmp ecx, [edi+12]
    jne done
    mov ecx, [esi+5]
    cmp ecx, [edi+16]
    jne done

    fnstcw [esi+26]
    fnstsw [esi+28]
    mov eax, 3
    mov cx, [esi+26]
    cmp cx, [edi]
    jne done
    mov cx, [esi+28]
    and cx, 0x38ff
    cmp cx, 0x20          /* PE, TOP == 0 */
    jne done
    dec edx
    jnz next_pair
    xor eax, eax
done:
    fninit
    fldcw [esi+24]
    add esp, 32
    pop edi
    pop esi
    ret
