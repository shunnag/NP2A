/* 8086 instruction set. Use only architecturally defined flags.
 * Supply known dividends separately so a bad multiply cannot trigger
 * a divide overflow while running the diagnostic. */
arithmetic:
	movw %sp, %ax
	pushw %sp
	popw %bx
	subw %bx, %ax
	movw %ax, OFF(sp_delta)
	jz 1f
	expect 2
1:	movw $-30000, %ax
	movw $3, %bx
	imulw %bx
	pushfw
	popw %cx
	movw %ax, OFF(wide)
	movw %dx, OFF(wide+2)
	expect 0xa070
	movw %dx, %ax
	expect 0xfffe
	movw %cx, %ax
	andw $0x0801, %ax
	expect 0x0801
	movw $0xfffe, %dx
	movw $0xa070, %ax
	idivw %bx
	expect -30000
	movw %dx, %ax
	expect 0
	movw $-1, %ax
	movw %ax, %bx
	mulw %bx
	expect 1
	movw %dx, %ax
	expect 0xfffe
	movw $0xfffe, %dx
	movw $1, %ax
	divw %bx
	expect 0xffff
	movw %dx, %ax
	expect 0
	movw $0x58, %ax
	addb $0x76, %al
	daa
	pushfw
	popw %bx
	movb %al, OFF(packed+1)
	expect 0x34
	movw %bx, %ax
	andw $0x11, %ax
	expect 0x11
	movw $0x34, %ax
	subb $0x76, %al
	das
	pushfw
	popw %bx
	movb %al, OFF(packed)
	expect 0x58
	movw %bx, %ax
	andw $0x11, %ax
	expect 0x11
	movw $98, %ax
	.byte 0xd4, 10             /* AAM */
	expect 0x0908
	.byte 0xd5, 10             /* AAD */
	expect 98
	say wide_label
	movw OFF(wide+2), %ax
	call hex_word
	movw OFF(wide), %ax
	call hex_word
	say packed_label
	movw OFF(packed), %ax
	call hex_word
	say sp_label
	movw OFF(sp_delta), %ax
	call hex_word
	jmp newline

wide_label: .ascii "ALU product=$"
packed_label: .ascii " DAA+DAS=$"
sp_label: .ascii " PUSH SP delta=$"
wide: .space 4
packed: .space 2
sp_delta: .space 2
