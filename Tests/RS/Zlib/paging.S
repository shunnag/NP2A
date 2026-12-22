/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Optional prefix for both the PC-98 floppy and the QEMU reset ROM.
 * Execute the program, heap and stack at high linear addresses. Keep
 * the PC-98 display and timing mailbox at their original low aliases.
 * The test has no interrupts or separate tasks. It is not an OS.
 */
.intel_syntax noprefix
.text
.code32
    cld
    xor eax, eax
    mov edi, 0x14000
    mov ecx, 1024
    rep stosd
    mov ecx, 1024
    mov eax, 7
1:  stosd
    add eax, 4096
    loop 1b
    mov dword ptr [0x14000], 0x15007
    mov dword ptr [0x14000 + (HIGH >> 22) * 4], 0x15007
    mov eax, 0x14000
    mov cr3, eax
    mov eax, cr0
#if WP
    or eax, 0x80010000
#else
    or eax, 0x80000000
    and eax, 0xfffeffff
#endif
    mov cr0, eax
    jmp 2f
2:
#if USER
    /* Flat ring 3 descriptors. IOPL permits the two QEMU markers.
     * The PC-98 path uses only the memory mailbox and text VRAM. */
    mov eax, 0x30000 + 0x128
    lgdt [eax]
    mov ax, 0x23
    mov ds, ax
    mov es, ax
    push 0x23
    push HIGH + 0x1e000
    push 0x3002
    push 0x1b
    push HIGH + 0x30200
    iretd
    .org 0x100
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
    .quad 0x00cffa000000ffff, 0x00cff2000000ffff
    .short 39
    .long 0x30100
#else
    mov esp, HIGH + 0x1e000
    mov eax, HIGH + 0x30200
    jmp eax
#endif
    .org 0x200
