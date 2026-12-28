/* SCSI IPL for Scripts/test-core-devices. Snapshot the Tab bit just
 * after the first disk command, before a later IRQ can disguise a miss.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
.intel_syntax noprefix
.text
.code16
    cli
    xor ax, ax
    mov ss, ax
    mov sp, 0x7000
    mov ds, ax
    sti
    mov al, byte ptr [0x584]   /* BIOS boot device */
    cmp al, 0xa0
    jne stop
    mov ah, 7                  /* retract, no disk data transfer */
    int 0x1b
    jc stop
    mov al, byte ptr [0x52b]   /* PC-98 key group 1 */
    and al, 0x80               /* Tab, scan code 0fh */
    mov ah, 0x5a
    mov dx, 0x2600
    mov es, dx
    mov word ptr es:[0], ax
stop:
    hlt
    jmp stop
