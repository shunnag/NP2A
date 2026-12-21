/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Exercise the modern CPU's TSC and TSC_AUX from ring 0 and ring 3.
 * Included at 1FC80h after the common feature / boot checks.
 */
    mov eax, 1
    cpuid
    and edx, 0x30
    cmp edx, 0x30
    jne failed
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 27
    jz failed
    mov dword ptr [0x28068], 0x0008ff00
    mov dword ptr [0x2806c], 0x00018e00
    mov dword ptr [0x28408], 0x0008ff80
    mov dword ptr [0x2840c], 0x0001ee00
    mov dword ptr [0x26004], 0
    lidt [0x1fc6e]
    inc edi
    mov ecx, 0xc0000103
    mov eax, 0xfeed9821
    xor edx, edx
    wrmsr
    inc edx
    xor eax, eax
    wrmsr                         /* #GP 1, high bits reserved */
    cmp dword ptr [0x26004], 1
    jne failed
    rdmsr
    cmp eax, 0xfeed9821
    jne failed
    test edx, edx
    jnz failed
    inc edi
    mov ecx, 0x10
    mov edx, 0x12345
    mov eax, 0xffff0000
    wrmsr
    rdmsr
    cmp edx, 0x12345
    jne failed
    cmp eax, 0xffff0000
    jbe failed
    mov esi, eax
    rdtscp
    cmp ecx, 0xfeed9821
    jne failed
    cmp eax, esi
    jbe failed
    inc edi
    mov ecx, eax
    mov ebx, 394947
1:  rdtsc
    sub eax, ecx
    cmp eax, ebx
    jb 1b
    cmp edx, 0x12346
    jne failed
    cmp eax, 395100
    ja failed
    /* Install a 32-bit TSS and ring 3 segments. */
    push edi
    mov edi, 0x30000
    mov esi, 0x1fc50
    mov ecx, 6
    rep movsd
    pop edi
    mov dword ptr [0x30018], 0x10000067
    mov dword ptr [0x3001c], 0x00008903
    mov dword ptr [0x30020], 0xffff
    mov dword ptr [0x30024], 0x00cffa00
    mov dword ptr [0x30028], 0xffff
    mov dword ptr [0x3002c], 0x00cff200
    mov dword ptr [0x31004], 0x6f000
    mov word ptr [0x31008], 16
    mov word ptr [0x31066], 104
    lgdt [0x1ff60]
    mov ax, 24
    ltr ax
    mov eax, cr4
    or eax, 4
    mov cr4, eax
    mov ax, 43
    mov ds, ax
    mov es, ax
    push 43
    push 0x69000
    push 2
    push 35
    push dword ptr [0x1ff68]
    iretd
user_clock:
    inc edi
    mov ecx, 0xc0000103
    rdtsc                         /* #GP 2 */
    rdtscp                        /* #GP 3 */
    rdmsr                         /* #GP 4 */
    wrmsr                         /* #GP 5, handler clears CR4.TSD */
    cmp dword ptr [0x26004], 5
    jne user_end
    inc edi
    rdtsc
    mov esi, eax
    rdtscp
    cmp ecx, 0xfeed9821
    jne user_end
    cmp eax, esi
    jbe user_end
    mov edi, 0x52539821
user_end:
    int 0x81
    ud2
    .org 0x300
    pop edx
    test edx, edx
    jnz failed
    inc dword ptr [0x26004]
    cmp dword ptr [0x26004], 3
    jne 1f
    inc dword ptr [esp]
1:  add dword ptr [esp], 2
    cmp dword ptr [0x26004], 5
    jne 2f
    mov eax, cr4
    and eax, ~4
    mov cr4, eax
2:  iretd
    .org 0x360
    .short 47
    .long 0x30000
    .short 0
    .long 0x1fc00 + (user_clock-start)
    .org 0x380
    jmp failed                    /* report EDI at CPL 0 */
