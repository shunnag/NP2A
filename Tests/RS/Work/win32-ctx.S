/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Both participants are bound to the same CPU. No calls with a live x87
 * stack. An aligned 32-bit turn counter in shared memory is the only
 * communication during the test. Only its current owner advances it. */
.intel_syntax noprefix
.text
.set @feat.00, 1
.globl _check_context
_check_context:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    sub esp, 60
    mov ebx, [ebp+8]       /* pointer to turn */
    mov edx, [ebp+12]      /* first turn, 0 or 1 */
    mov esi, [ebp+20]      /* expected state */
    fnstcw [esp+52]
    fninit
    fldcw [esi]
    fld1
    test edx, edx
    jz 1f
    fldz
1:  fld tbyte ptr [esi+4]  /* keep a non-binary64 value live throughout */
    cmp dword ptr [ebp+16], 0
    je next_turn
    stmxcsr [esp+56]
    ldmxcsr [esi+16]
    movups xmm0, [esi+20]
    movups xmm7, [esi+36]
next_turn:
    mov ecx, 0x02000000
spin:
    mov eax, [ebx]
    cmp eax, edx
    je inspect
    cmp eax, -1
    je peer_failed
    dec ecx
    jne spin
    mov eax, 1
    jmp failed
inspect:
    fnstcw [esp]
    fnstsw [esp+2]
    mov eax, 2
    mov ecx, [esp]
    cmp ecx, [esi]
    jne failed
    fld st(0)
    fstp tbyte ptr [esp+4]
    mov eax, 3
    mov ecx, 5
    lea edi, [esp+4]
    add esi, 4
    repe cmpsw
    jne failed
    mov esi, [ebp+20]
    cmp dword ptr [ebp+16], 0
    je advance
    stmxcsr [esp+16]
    mov eax, 4
    mov ecx, [esp+16]
    cmp ecx, [esi+16]
    jne failed
    movups [esp+20], xmm0
    movups [esp+36], xmm7
    mov eax, 5
    mov ecx, 8
    lea edi, [esp+20]
    add esi, 20
    repe cmpsd
    jne failed
    mov esi, [ebp+20]
advance:
    lea eax, [edx+1]
    mov [ebx], eax
    add edx, 2
    cmp edx, 18              /* one initial check and eight returns */
    jb next_turn
    xor eax, eax
    jmp finish
failed:
    mov dword ptr [ebx], -1
    jmp finish
peer_failed:
    mov eax, 6
finish:
    fninit
    fldcw [esp+52]
    cmp dword ptr [ebp+16], 0
    je 2f
    ldmxcsr [esp+56]
2:  add esp, 60
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret
