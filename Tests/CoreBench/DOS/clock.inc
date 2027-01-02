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

/* PC-9800 Technical Data Book HARDWARE, p. 89. Both ARTIC ports
 * are word reads. Bits 8..15 overlap. Retry a carry or inconsistent
 * overlap, but always return even if the timer is missing. */
#ifndef ARTIC_READ
#define ARTIC_READ(port) inw port, %ax
#endif
ticks:
	pushw %cx
	pushw %bx
	movw $16, %cx
1:	ARTIC_READ($0x5e)
	movw %ax, %dx
	ARTIC_READ($0x5c)
	movw %ax, %bx
	ARTIC_READ($0x5e)
	cmpw %dx, %ax
	jne 4f
	cmpb %bh, %dl
	je 2f
4:	loop 1b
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
