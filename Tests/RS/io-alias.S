/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Disposable emulator boot sector. Probe reads, A20 and the CPU reset
 * alias observed during Windows 2000 device detection. */
.intel_syntax noprefix
.text
.code16
start:
    cli
    mov ax, 0x2600
    mov ds, ax
    mov dword ptr [0], 0xbad00000
    in al, 0xf0
    cmp al, 0xff
    je stop
    mov bl, al

.macro check high, mirrored
    mov word ptr [0], (\high << 8) + 0xf0
    mov dx, (\high << 8) + 0xf0
    in al, dx
.if \mirrored
    cmp al, bl
.else
    cmp al, 0xff
.endif
    jne stop
    mov al, 3
    out 0xf6, al
    in al, 0xf2
    test al, 1
    jz stop
    mov dl, 0xf2
    mov word ptr [0], dx
    xor al, al
    out dx, al
    in al, 0xf2
    test al, 1
.if \mirrored
    jnz stop
.else
    jz stop
.endif

    /* With SHUT0 clear the PC-98 BIOS loads SS:SP from 0000:0404
       and executes RETF on reset. A masked OUT falls through instead. */
    mov dl, 0xf0
    mov word ptr [0], dx
    mov ax, 0x2600
    mov ss, ax
    mov sp, 0x1000
    push cs
    .byte 0x68                   /* push imm16 */
    .word 1f - start
    xor ax, ax
    mov es, ax
    mov word ptr es:[0x404], sp
    mov word ptr es:[0x406], ss
    mov al, 0x0e
    out 0x37, al
    xor al, al
    out dx, al
.if \mirrored
    jmp stop
.else
    jmp 2f
.endif
1:
.if !\mirrored
    jmp stop
.endif
2:  mov al, 0x0f
    out 0x37, al
    mov ax, 0x2600
    mov ds, ax
.endm

#ifdef IO16
#define ALIAS 0
#else
#define ALIAS 1
#endif
    check 0x01, ALIAS
    check 0x02, ALIAS
    check 0x03, ALIAS
    check 0x04, 0
    check 0x10, ALIAS
    check 0x00, 1
    mov dword ptr [0], 0x52539821
stop:
    hlt
    jmp stop
