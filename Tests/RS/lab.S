/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * CPU Lab runs entirely inside a PC-9821. All progress, checksums and
 * text come from actual 32-bit guest processors. No host calls or writes
 * to the disk. The second stage is loaded at physical address 20000h.
 */
.intel_syntax noprefix
.text
#define SCREEN(row,col) (0xa0000+160*(row)+2*(col))
#define ATTR 0x2000
#define PAGE 0x22000
#define ANSWERS (PAGE+8000)
#define RESULT 0x26000
#define CORES 0x26004
#define READY 0x26008
#define TICKETS 0x2600c
#define DONE 0x26010
#define FAILURES 0x26014
#define RELEASE 0x26018
#define SIGNATURE 0x2601c
#define LANE 0x26100
#define TOTAL (3*GROUPS)
#ifdef LAB_X87
#define PASSED_MASK 0xfff
#else
#define PASSED_MASK 7
#endif
#define AT(label) (0x20000+(label-start))

.macro message label
    .byte 0xbe                  /* MOV ESI, imm32 */
    .long AT(\label)
.endm

.code16
start:
    /* Additional CPU entry at SIPI vector 20h. The loader left its
       GDT in the boot sector. No guest stack is shared during setup. */
    cli
    cld
    mov ax, 0x1fc0
    mov ds, ax
    lgdt [0x118]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    .byte 0x66, 0xea
    .long AT(ap)
    .short 8
    .org 0x40
.code32
bsp:
    cli
    mov esp, 0x70000
    mov edi, RESULT
    xor eax, eax
    mov ecx, 1024
    rep stosd
    mov dword ptr [RESULT], 0x52530001
    mov al, 1        /* PC-98 semigraphics for the progress meter */
    out 0x68, al
    mov esi, PAGE
    mov edi, 0xa0000
    mov ecx, 1000
    rep movsd
    mov edi, 0xa2000
    mov ecx, 1000
    rep movsd
    /* Check CPUID availability before using it on an older preset. */
    pushfd
    pop eax
    mov edx, eax
    xor eax, 0x200000
    push eax
    popfd
    pushfd
    pop ecx
    push edx
    popfd
    xor ecx, edx
    test ecx, 0x200000
    jz unsupported
    mov eax, 1
    cpuid
    mov [SIGNATURE], eax
    cmp eax, 0x306d4
    jne unsupported
    test edx, 0x04000000
    jz unsupported
    mov ecx, 1
    test edx, 0x200
    jz detected
    mov ecx, ebx
    shr ecx, 16
    and ecx, 0xff
    cmp ecx, 1
    jb unsupported                  /* a single BSP can have an APIC */
    cmp ecx, 8
    ja unsupported
detected:
    mov [CORES], ecx
    mov edi, SCREEN(3,33)
    call hex
    mov al, cl
    add al, '0'
    mov byte ptr [SCREEN(3,5)], al
    mov byte ptr [SCREEN(18,21)], al
    cmp ecx, 1
    jne 1f
    mov byte ptr [SCREEN(3,16)], ' '
1:  imul eax, ecx, TOTAL
    mov edi, SCREEN(18,50)
    call decimal
    /* Hide unused processor rows. */
    imul edi, ecx, 160
    add edi, SCREEN(8,0)
    mov eax, 0x00200020
    mov edx, 8
    sub edx, ecx
    imul ecx, edx, 40
    rep stosd
    cmp dword ptr [CORES], 1
    je solo
    mov dword ptr [0xfee000f0], 0x1ff
    mov dword ptr [0xfee00350], 0x10000
    mov dword ptr [0xfee00300], 0xcc500
    mov dword ptr [0xfee00300], 0xc8500
    mov dword ptr [0xfee00300], 0xc4620
    mov dword ptr [0xfee00300], 0xc4620
solo:
    xor ebx, ebx
    jmp cpu

ap:
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov ebx, [0xfee00020]
    shr ebx, 24
    test ebx, ebx
    jz park
    cmp ebx, [CORES]
    jae park
    imul esp, ebx, 4096
    add esp, 0x70000
    mov dword ptr [0xfee000f0], 0x1ff
    mov dword ptr [0xfee00350], 0x10000
cpu:
    /* The two tests share the CPU number, screen row, progress,
       ticket accounting and pass mask within each 64-byte record. */
    mov eax, cr0
    and eax, -13
    mov cr0, eax
    mov eax, cr4
    or eax, 0x200
    mov cr4, eax
    imul ebp, ebx, 64
    add ebp, LANE
    mov [ebp], ebx
    imul edi, ebx, 160
    add edi, SCREEN(8,0)
    mov [ebp+4], edi
    add edi, 2*72
    message running
    call text
    lock bts [READY], ebx
    test ebx, ebx
    jnz sync
    mov ecx, [CORES]
    mov eax, 1
    shl eax, cl
    dec eax
    mov ecx, 8000000
1:  cmp [READY], eax
    je 2f
    loop 1b
    jmp fail
2:  mov dword ptr [RELEASE], 1
sync:
    cmp dword ptr [RELEASE], 1
    jne sync
#ifdef LAB_X87
#include "lab-x87.inc"
#else
    call setup
next1:
    mov ecx, 65536
    jmp int_loop
int_loop:
#define INTEGER
#define kernel int_loop
#include "Work/loop.inc"
#undef kernel
#undef INTEGER
    call progress
    jnz next1
    call verify
    call setup
next2:
    mov ecx, 65536
    jmp ram_loop
ram_loop:
#define RAM
#define kernel ram_loop
#include "Work/loop.inc"
#undef kernel
#undef RAM
    call progress
    jnz next2
    call verify
    call setup
next3:
    mov ecx, 65536
    jmp pixel_loop
pixel_loop:
#define PIXELS
#define kernel pixel_loop
#include "Work/loop.inc"
#undef kernel
#undef PIXELS
    call progress
    jnz next3
    call verify
#endif
    mov edi, [ebp+4]
    add edi, 2*72
    message passed
    mov eax, 0x00810081
    cmp dword ptr [ebp+32], PASSED_MASK
    je 1f
    lock inc dword ptr [FAILURES]
    mov eax, 0x00410041
    message error
1:  mov [edi+ATTR], eax
    mov [edi+ATTR+4], eax
    call text
    lock inc dword ptr [DONE]
    cmp ebp, LANE
    jne park
    mov ecx, [CORES]
1:  cmp [DONE], ecx
    jne 1b
    mov al, cl
    add al, '0'
    mov [SCREEN(18,17)], al
    mov eax, [TICKETS]
    mov edi, SCREEN(18,44)
    call decimal
    imul eax, [CORES], TOTAL
    cmp [TICKETS], eax
    jne fail
    lea edx, [eax-1]
    imul eax, edx
    shr eax, 1
    mov edi, LANE
1:  sub eax, [edi+16]
    add edi, 64
    loop 1b
    test eax, eax
    jne fail
    cmp [FAILURES], eax
    jne fail
    message success
    mov eax, 0x00850085
    mov dword ptr [RESULT], 0x52539821
    jmp finish
unsupported:
    message legacy
    jmp stop
fail:
    message failure
stop:
    mov dword ptr [RESULT], 0xbad09821
    mov eax, 0x00450045
finish:
    mov edi, SCREEN(21,3)+ATTR
    mov ecx, 37
    rep stosd
    mov edi, SCREEN(21,3)
    mov eax, 0x00200020
    mov ecx, 37
    rep stosd
    mov edi, SCREEN(21,5)
    call text
park:
    cli
    hlt
    jmp park

#ifndef LAB_X87
setup:
    mov eax, [ebp]
    imul esi, eax, 64
    add esi, 0x27000
    add eax, 0x139ac574
    mov ebx, 0x9bb80395
    mov edx, 0x681dbb27
    mov edi, 0x52685201
    mov [esi], eax
    mov [esi+4], ebx
    mov [esi+8], edx
    mov [esi+12], edi
    movdqu xmm2, [esi]
    pxor xmm0, xmm0
    ret
#endif

progress:
    pushad
    mov eax, 1
    lock xadd [TICKETS], eax
    add [ebp+16], eax
    mov ecx, [ebp+12]
#ifndef LAB_X87
    test ecx, 3
    jnz 1f
    shr ecx, 2
#endif
    mov edi, [ebp+4]
    /* Middle two rows of a 2x4 character. Leave a half-cell
       between the three stages and a gap between adjacent CPUs. */
    mov eax, 0x66
    mov edx, ecx
    and edx, 3
    cmp edx, 3
    jne 2f
    mov al, 0x06
2:  mov [edi+2*57+ecx*2], ax
    mov word ptr [edi+2*57+ecx*2+ATTR], 0xb1
1:  cmp ebp, LANE
    jne 3f
    mov eax, [TICKETS]
    mov edi, SCREEN(18,44)
    call decimal
3:  inc dword ptr [ebp+12]
    test dword ptr [ebp+12], GROUPS-1
    popad
    ret

#ifndef LAB_X87
verify:
    mov [esi+16], eax
    mov [esi+20], ebx
    mov [esi+24], edx
    mov [esi+28], edi
    movdqu [esi+32], xmm0
    /* Same final fold as the external C oracle. */
    mov eax, 0x98210198
    mov ecx, 4
    add esi, 16
1:  rol eax, 5
    xor eax, [esi]
    add esi, 4
    loop 1b
    sub esi, 32
    mov ecx, 4
2:  rol eax, 5
    xor eax, [esi]
    add esi, 4
    loop 2b
    mov ebx, [ebp+8]
    cmp ebx, 2
    jne 4f
    add esi, 16
    mov ecx, 4
3:  rol eax, 5
    xor eax, [esi]
    add esi, 4
    loop 3b
4:  mov [ebp+ebx*4+20], eax
    imul edx, [ebp], 12
    lea edx, [edx+ebx*4+ANSWERS]
    cmp [edx], eax
    jne 5f
    bts [ebp+32], ebx
5:  imul edi, ebx, 28
    add edi, [ebp+4]
    add edi, 2*15
    call hex
    inc dword ptr [ebp+8]
    ret
#endif

decimal:
    pushad
    add edi, 4
    mov ebx, 10
    mov ecx, 3
1:  xor edx, edx
    div ebx
    add dl, '0'
    mov [edi], dx
    sub edi, 2
    loop 1b
    popad
    ret

hex:
    pushad
    mov ebx, eax
    mov ecx, 8
1:  rol ebx, 4
    mov eax, ebx
    and eax, 15
    cmp al, 10
    jb 2f
    add al, 7
2:  add al, '0'
    stosw
    loop 1b
    popad
    ret

text:
    xor eax, eax
1:  lodsb
    test al, al
    jz 2f
    stosw
    jmp 1b
2:  ret

running: .asciz " RUN"
passed:  .asciz "PASS"
error:   .asciz "FAIL"
#ifdef LAB_X87
success: .asciz "PASS    All CPUs passed 12 x87 modes. Register and memory results OK."
failure: .asciz "FAIL    Check CPU startup, APIC ID, x87 result or shared counter."
#else
success: .asciz "PASS    All processors match the reference. Shared counter verified."
failure: .asciz "FAIL    Processor startup, checksum or shared counter mismatch."
#endif
legacy:  .asciz "SELECT  RS-CPU (IA-32) in PC-9821 settings, then reset the machine."
#ifdef LAB_X87
#include "Work/win32-x87.S"
#endif
