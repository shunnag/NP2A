/* N98 - PC-98 DOS checks and fixed-work measurements.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
 * 8086, real mode, one segment. /F requires a working 287 or newer, /P a 387+.
 * The Intel ELF assembler has no .COM origin. Use section differences so
 * the extracted text contains no link-time relocations.
 */
.text
.code16
#define OFF(x) (x-origin+0x100)
.macro say msg
	movw $OFF(\msg), %dx
	movb $9, %ah
	int $0x21
.endm
.macro expect value
	cmpw $\value, %ax
	je 1f
	movb $1, OFF(failed)
1:
.endm

origin:
	cld
	movw $0x81, %si
	xorw %cx, %cx
	movb 0x80, %cl
	jcxz launch
parse:
	lodsb
	cmpb $' ', %al
	je next
	cmpb $'/', %al
	je next
	andb $0xdf, %al
	cmpb $'F', %al
	jne 1f
	movb $1, OFF(do_fpu)
	jmp next
1:	cmpb $'P', %al
	jne 1f
	movb $1, OFF(do_fpu)
	movb $1, OFF(do_prec)
	jmp next
1:	cmpb $'W', %al
	jne 1f
	movb $1, OFF(do_file)
	jmp next
1:	cmpb $'G', %al
	jne 1f
	movb $1, OFF(do_gdc)
	jmp next
1:	cmpb $'C', %al
	jne 1f
	movb $1, OFF(do_charger)
	movb $1, OFF(do_gdc)
	jmp next
1:	cmpb $'L', %al
	jne 1f
	movb $1, OFF(do_figures)
	movb $1, OFF(do_gdc)
	jmp next
1:	cmpb $'X', %al
	jne 1f
	movb $1, OFF(do_wmask)
	movb $1, OFF(do_gdc)
	jmp next
1:	say usage
	movw $0x4c02, %ax
	int $0x21
next:	loop parse
launch:
	/* Keep the scratch buffers and the DOS stack disjoint. */
	cmpw $OFF(buffer_end)+1024, %sp
	jae 1f
	say small
	movw $0x4c02, %ax
	int $0x21
1:	say banner
	call cpu_check
	call arithmetic
	call memory_check
	cmpb $0, OFF(do_fpu)
	je 1f
	call fpu_check
	cmpb $0, OFF(do_prec)
	je 1f
	call precision
1:	cmpb $0, OFF(do_file)
	je 1f
	call file_check
1:	call retrace
	cmpb $0, OFF(do_gdc)
	je 1f
	call gdc_check
1:	cmpb $0, OFF(failed)
	je 1f
	say error
	movw $0x4c01, %ax
	int $0x21
1:	say success
	movw $0x4c00, %ax
	int $0x21

/* Hex output via standard output, including redirection. */
hex_word:
	pushw %ax
	movb %ah, %al
	call hex_byte
	popw %ax
hex_byte:
	pushw %ax
	shrb $1, %al
	shrb $1, %al
	shrb $1, %al
	shrb $1, %al
	call hex_digit
	popw %ax
hex_digit:
	andb $15, %al
	addb $'0', %al
	cmpb $'9', %al
	jbe 1f
	addb $7, %al
1:	movb %al, %dl
	movb $2, %ah
	int $0x21
	ret
newline:
	say crlf
	ret

/* Read the 24-bit ARTIC as high 16, low 8, high 16. Bound retries on
 * systems without the counter. No changes to the PIT or interrupt vectors. */
ticks:
	pushw %cx
	pushw %bx
	movw $16, %cx
1:	inw $0x5e, %ax
	movw %ax, %dx
	inb $0x5c, %al
	movb %al, %bl
	inw $0x5e, %ax
	cmpw %dx, %ax
	je 2f
	/* Retry on a carry between the two ports. */
	loop 1b
	jmp 3f
2:	movb %dl, %ah
	movb %bl, %al
	movb %dh, %dl
	xorb %dh, %dh
	popw %bx
	popw %cx
	ret
3:	movb $1, OFF(no_clock)
	jmp 2b
start_clock:
	call ticks
	movw %ax, OFF(t0)
	movw %dx, OFF(t0+2)
	ret
stop_clock:
	call ticks
	subw OFF(t0), %ax
	sbbw OFF(t0+2), %dx
	movw %ax, OFF(elapsed)
	movb %dl, OFF(elapsed+2)
	ret
show_clock:
	movw $OFF(elapsed), %si
show_clock_at:
	say elapsed_label
	cmpb $0, OFF(no_clock)
	jne 2f
	movw (%si), %ax
	orb 2(%si), %al
	testw %ax, %ax
	jnz 1f
2:	say missing
	ret
1:	movb 2(%si), %al
	call hex_byte
	movw (%si), %ax
	call hex_word
	jmp newline

cpu_check:
	movw $0x7fff, %ax
	addw $1, %ax
	pushfw
	popw %ax
	andw $0x08d5, %ax
	expect 0x0894
	movw %ax, OFF(flags)
	movw $0x8000, %ax
	subw $1, %ax
	pushfw
	popw %ax
	andw $0x08d5, %ax
	expect 0x0814
	movw %ax, OFF(flags+2)
	movw $0x8000, %ax
	cwtd
	movw $7, %bx
	idivw %bx
	expect -4681
	movw %dx, %ax
	expect -1
	call start_clock
	xorw %cx, %cx
	movw $0xcafe, %ax
	movw $25173, %bx
1:	mulw %bx
	addw $13849, %ax
	adcw $0, %dx
	xorw %dx, %ax
	rolw $1, %ax
	loop 1b
	movw %ax, OFF(result)
	call stop_clock
	say cpu_label
	movw OFF(flags), %ax
	call hex_word
	movw OFF(flags+2), %ax
	call hex_word
	say sum_label
	movw OFF(result), %ax
	expect 0x67c7
	call hex_word
	jmp show_clock

memory_check:
	pushw %ds
	popw %es
	movw $OFF(buffer_a), %di
	movw $4096, %cx
	movw $0x1357, %ax
1:	stosw
	addw $0x9e37, %ax
	loop 1b
	movw $0xa55a, OFF(buffer_b-2)
	movw $0x5aa5, OFF(buffer_b+8192)
	call start_clock
	movw $128, %bx
2:	movw $OFF(buffer_a), %si
	movw $OFF(buffer_b), %di
	movw $4096, %cx
	rep movsw
	decw %bx
	jnz 2b
	call stop_clock
	movw $OFF(buffer_b), %si
	movw $4096, %cx
	xorw %dx, %dx
3:	lodsw
	rolw $1, %dx
	addw %ax, %dx
	loop 3b
	movw %dx, OFF(result)
	/* Shift right by one byte. Walk the overlap backwards. */
	movw $OFF(buffer_b+8190), %si
	leaw 1(%si), %di
	movw $8191, %cx
	std
	rep movsb
	cld
	movw $OFF(buffer_a), %si
	movw $OFF(buffer_b+1), %di
	movw $8191, %cx
	repe cmpsb
	je 4f
	movb $1, OFF(failed)
4:	movw OFF(buffer_b-2), %ax
	expect 0xa55a
	movw OFF(buffer_b+8192), %ax
	expect 0x5aa5
	say ram_label
	movw OFF(result), %ax
	expect 0x782a
	call hex_word
	jmp show_clock

fpu_check:
	/* Preserve the caller's registers, control word and pending exceptions. */
	fnsave OFF(fpu_save)
	fwait
	fninit
	filds OFF(five)
	fidivs OFF(two)
	fistps OFF(result)
	fwait
	movw OFF(result), %ax
	expect 2
	fldcw OFF(round_up)
	filds OFF(five)
	fidivs OFF(two)
	fistps OFF(result+2)
	fwait
	movw OFF(result+2), %ax
	expect 3
	fninit
	filds OFF(nine)
	fsqrt
	fld1
	call start_clock
	movw $8192, %cx
1:	fadd %st(1), %st
	loop 1b
	fistps OFF(result+4)
	fwait
	call stop_clock
	frstor OFF(fpu_save)
	say fpu_label
	movw OFF(result), %ax
	call hex_word
	movw OFF(result+2), %ax
	call hex_word
	movw OFF(result+4), %ax
	expect 24577
	call hex_word
	jmp show_clock

#include "arithmetic.inc"
#include "precision.inc"
#include "file.inc"
#include "video.inc"
#include "figures.inc"

banner: .ascii "N98:BEGIN  PC-98 DOS 3  hex ARTIC ticks (307200 Hz)\r\n$"
usage: .ascii "N98 [/F 287+] [/P 387+] [/G GDC] [/L] [/C] [/X WMASK] [/W N98TEST.TMP]\r\n$"
small: .ascii "Insufficient DOS memory.\r\n$"
error: .ascii "N98:FAIL\r\n$"
success: .ascii "N98:OK\r\n$"
crlf: .ascii "\r\n$"
cpu_label: .ascii "CPU flags=$"
ram_label: .ascii "RAM 1MiB sum=$"
fpu_label: .ascii "FPU round+add=$"
sum_label: .ascii " sum=$"
elapsed_label: .ascii " t=$"
missing: .ascii "N/A\r\n$"
do_fpu: .byte 0
do_file: .byte 0
do_gdc: .byte 0
failed: .byte 0
no_clock: .byte 0
.balign 2
two: .word 2
five: .word 5
nine: .word 9
round_up: .word 0x0b7f
flags: .space 4
result: .space 6
t0: .space 4
elapsed: .space 4
fpu_save: .space 108
/* Beyond the loaded .COM bytes, within the PSP allocation. */
buffer_a:
.set buffer_b, buffer_a+8192+3
.set buffer_end, buffer_b+8192+2
