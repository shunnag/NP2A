/* /P only, requires an 80387 or newer coprocessor.
 * Save the caller's environment before rounding constants or operating
 * on the x87 register stack. Read quotient bits before any further math. */
precision:
	fnsave OFF(fpu_save)
	fwait
	fninit
	filds OFF(two)
	filds OFF(seven)
	fprem
	fstsw %ax
	andw $0x4700, %ax
	movw %ax, OFF(quot)
	expect 0x4200
	fistps OFF(result)
	fwait
	movw OFF(result), %ax
	expect 1
	filds OFF(seven)
	fprem1
	fstsw %ax
	andw $0x4700, %ax
	movw %ax, OFF(quot+2)
	expect 0x0100
	fistps OFF(result)
	fwait
	movw OFF(result), %ax
	expect -1
	fninit
	filds OFF(twentyfive)
	fidivs OFF(two)
	fxtract
	fscale
	fimuls OFF(two)
	fistps OFF(rebuilt)
	fistps OFF(rebuilt+2)
	fwait
	movw OFF(rebuilt), %ax
	expect 25
	movw OFF(rebuilt+2), %ax
	expect 3
	filds OFF(three)
	fidivs OFF(two)
	filds OFF(eight)
	fscale
	fistps OFF(scaled)
	fchs
	filds OFF(eight)
	fscale
	fistps OFF(scaled+2)
	fwait
	movw OFF(scaled), %ax
	expect 16
	movw OFF(scaled+2), %ax
	expect 4
	fninit
	fbld OFF(bcd_source)
	fiadds OFF(one)
	fbstp OFF(bcd_out)
	fwait
	/* The upper seven bits in the sign byte are reserved. */
	andb $0x80, OFF(bcd_out+9)
	pushw %es
	pushw %ds
	popw %es
	movw $OFF(bcd_out), %si
	movw $OFF(bcd_target), %di
	movw $10, %cx
	cld
	repe cmpsb
	popw %es
	je 1f
	movb $1, OFF(failed)
1:	fldcw OFF(round_down)
	fldpi
	fstpt OFF(pi_down)
	fldcw OFF(round_up)
	fldpi
	fstpt OFF(pi_up)
	fwait
	frstor OFF(fpu_save)
	say prec_label
	movw OFF(quot), %ax
	call hex_word
	movw OFF(quot+2), %ax
	call hex_word
	say extract_label
	movw OFF(rebuilt), %ax
	call hex_word
	movw OFF(rebuilt+2), %ax
	call hex_word
	say scale_label
	movw OFF(scaled), %ax
	call hex_word
	movw OFF(scaled+2), %ax
	call hex_word
	call newline
	say bcd_label
	movw $OFF(bcd_out+8), %si
	movw $5, %cx
1:	movw (%si), %ax
	call hex_word
	subw $2, %si
	loop 1b
	say pi_label
	movw OFF(pi_down), %ax
	expect 0xc234
	call hex_word
	movw OFF(pi_up), %ax
	expect 0xc235
	call hex_word
	jmp newline

prec_label: .ascii "387 rem=$"
extract_label: .ascii " ext=$"
scale_label: .ascii " scale=$"
bcd_label: .ascii "387 BCD=$"
pi_label: .ascii " PI low=$"
.balign 2
one: .word 1
three: .word 3
seven: .word 7
eight: .word 8
twentyfive: .word 25
round_down: .word 0x077f
quot: .space 4
rebuilt: .space 4
scaled: .space 4
bcd_source: .byte 0x78,0x56,0x34,0x12,0x90,0x78,0x56,0x34,0x12,0x80
bcd_target: .byte 0x77,0x56,0x34,0x12,0x90,0x78,0x56,0x34,0x12,0x80
bcd_out: .space 10
pi_down: .space 10
pi_up: .space 10
do_prec: .byte 0
