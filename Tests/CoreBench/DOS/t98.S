/* T98 - PC-98 text controller and cursor check. Real mode 8086.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 * Standard 80 x 25 text DOS, page zero, graphics off. */
.text
.code16
#define OFF(x) (x-origin+0x100)
.macro say msg
	movw $OFF(\msg), %dx
	movb $9, %ah
	int $0x21
.endm
origin:
	cld
	movw $0x81, %si
	xorw %cx, %cx
	movb 0x80, %cl
	jcxz usage
1:	lodsb
	cmpb $' ', %al
	loope 1b
	cmpb $'/', %al
	jne usage
	jcxz usage
	lodsb
	decw %cx
	andb $0xdf, %al
	cmpb $'V', %al
	je 2f
	cmpb $'A', %al
	jne usage
	incb OFF(automatic)
2:	jcxz start
	lodsb
	cmpb $' ', %al
	loope 2b
	je start
usage:
	say help
	movw $0x4c02, %ax
	int $0x21
mode_error:
	say mode_label
	movw $0x4c02, %ax
	int $0x21

start:
	cmpw $OFF(saved)+6000+1024, %sp
	jb usage
	xorw %ax, %ax
	movw %ax, %es
	cmpb $15, %es:0x53b
	jne mode_error
	movb %es:0x53c, %al
	testb $3, %al
	jnz mode_error
	cmpw $0, %es:0x548
	jne mode_error
	testb $0x80, %es:0x54c
	jnz mode_error
	andb $4, %al
	shrb $1, %al
	shrb $1, %al
	movb %al, OFF(old_vl)
	movb %es:0x53d, %al
	andb $0x20, %al
	movb %al, OFF(old_blink)
	call master_idle
	jnc 9f
	jmp early_error
9:	movb $0xe0, %al
	outb %al, $0x62
	movw $OFF(old_cursor), %si
	movw $5, %bx
1:	xorw %cx, %cx
2:	inb $0x60, %al
	testb $1, %al
	jnz 3f
	loop 2b
	jmp early_error
3:	inb $0x62, %al
	movb %al, (%si)
	incw %si
	decw %bx
	jnz 1b
	call master_idle
	jc early_error
	movw OFF(old_cursor), %ax
	cmpw $2000, %ax
	jb 4f
	jmp mode_error
4:
	movw %ax, OFF(old_pos)
	call save_text
	movw $OFF(first), %si
	call issue_master
	jc restore
	/* Select vertical rules. Keep every text byte constant after drawing. */
	xorb %al, %al
	outb %al, $0x68
	call paint
	call pause
	jc restore
	/* Keep the same cursor address. Change only the top scanline. */
	movw $OFF(shorter), %si
	call issue_master
	jc restore
	call pause
	jc restore
	movw $OFF(narrow), %si
	call issue_master
	jc restore
	call pause
	jc restore
	call layout
	jmp restore

early_error:
	say io_label
	jmp fail
restore:
	pushw %cs
	popw %ds
	cld
	movb $4, %al
	outb %al, $0x68
	call put_back
	movb OFF(old_vl), %al
	outb %al, $0x68
	movw $OFF(normal), %si
	call issue_master
	cmpb $0, OFF(failed)
	jne early_error
	say passed
	movw $0x4c00, %ax
	int $0x21
fail:
	say bad
	movw $0x4c01, %ax
	int $0x21

/* Hide the cursor at the standard pitch. During the next four changes
 * the only video output is a single byte at 68h. */
layout:
	movw $OFF(plain), %si
	call issue_master
	jc 1f
	call pause
	jc 1f
	movb $5, %al
	outb %al, $0x68
	call pause
	jc 1f
	movb $4, %al
	outb %al, $0x68
	call pause
	jc 1f
	movb $1, %al
	outb %al, $0x68
	call pause
	jc 1f
	xorb %al, %al
	outb %al, $0x68
	jmp pause
1:	ret

/* Save only the first 2000 display words and their even attributes.
 * Never write into the memory-switch area at the end of TRAM. */
save_text:
	movw $0xa000, %ax
	movw %ax, %es
	xorw %di, %di
	movw $OFF(saved), %bx
	movw $OFF(saved)+4000, %si
	movw $2000, %cx
1:	movw %es:(%di), %ax
	movw %ax, (%bx)
	addw $2, %bx
	movb %es:0x2000(%di), %al
	movb %al, (%si)
	addw $2, %di
	incw %si
	loop 1b
	ret

paint:
	movw $0xa000, %ax
	movw %ax, %es
	xorw %di, %di
	movw $2000, %cx
	movw $0x20, %ax
	rep stosw
	movw $0x2000, %di
	movw $OFF(attributes), %si
	movw $2000, %cx
1:	lodsb
	stosb
	incw %di
	loop 1b
	/* The host can now sample the completed card in text RAM. */
	xorw %di, %di
	movw $OFF(tag), %si
	movw $9, %cx
	rep movsw
	ret

put_back:
	movw $0xa000, %ax
	movw %ax, %es
	xorw %di, %di
	movw $OFF(saved), %si
	movw $2000, %cx
	rep movsw
	movw $0x2000, %di
	movw $2000, %cx
1:	lodsb
	stosb
	incw %di
	loop 1b
	xorw %di, %di
	movw $OFF(saved), %si
	movw $2000, %cx
	repe cmpsw
	jne io_failure
	movw $0x2000, %di
	movw $2000, %cx
2:	lodsb
	cmpb %es:(%di), %al
	jne io_failure
	addw $2, %di
	loop 2b
	ret

/* Records contain the number of data bytes, the command and the data.
 * Wait for an empty FIFO before each packet, never more than four bytes. */
issue_master:
	call master_idle
	jc 3f
	lodsb
	cmpb $0xff, %al
	je 2f
	xorb %ah, %ah
	movw %ax, %cx
	lodsb
	outb %al, $0x62
	jcxz issue_master
1:	lodsb
	outb %al, $0x60
	loop 1b
	jmp issue_master
2:	clc
3:	ret
master_idle:
	xorw %cx, %cx
1:	inb $0x60, %al
	andb $0x0f, %al
	cmpb $4, %al
	je 2f
	loop 1b
io_failure:
	movb $1, OFF(failed)
	stc
	ret
2:	clc
	ret

pause:
	cmpb $0, OFF(automatic)
	jne frames
	xorb %ah, %ah
	int $0x18
	pushw %cs
	popw %ds
	cld
	cmpb $0x1b, %al
	je 1f
	clc
	ret
1:	stc
	ret
frames:
	movw $64, %bx
	xorb %ah, %ah
1:	xorw %cx, %cx
2:	inb $0x60, %al
	andb $0x20, %al
	cmpb %ah, %al
	je 3f
	loop 2b
	jmp io_failure
3:	xorb $0x20, %ah
	decw %bx
	jnz 1b
	clc
	ret

help: .ascii "T98:USAGE  PC-98 DOS 80x25.  /V step with a key, Esc exits.  /A auto.\r\n"
      .ascii "Cursor, pitch, 80/40/80 columns and rules. Standard cursor on return.\r\n$"
mode_label: .ascii "T98:MODE  Use PC-98 80x25 text DOS, page 0 with graphics off.\r\n$"
io_label: .ascii "T98:ERROR  GDC timeout or text memory error.\r\n$"
passed: .ascii "T98:OK  Text words and attributes restored. Check the screen too.\r\n$"
bad: .ascii "T98:FAIL\r\n$"
automatic: .byte 0
failed: .byte 0
old_vl: .byte 0
old_cursor: .space 5
first: .byte 1,0x47,80,2,0x49
       .word 80*12+39
       .byte 3,0x4b,0x8f,0x20,0x7b,0xff
shorter: .byte 3,0x4b,0x8f,0x2d,0x7b,0xff
plain: .byte 1,0x47,80,3,0x4b,0x0f,0x20,0x7b,0xff
narrow: .byte 1,0x47,78,0xff
normal: .byte 1,0x47,80,2,0x49
old_pos: .word 0
         .byte 3,0x4b,0x8f
old_blink: .byte 0,0x7b,0xff
tag: .word 'T','9','8',':','R','E','A','D','Y'
attributes:
#include "pattern.inc"
saved:
