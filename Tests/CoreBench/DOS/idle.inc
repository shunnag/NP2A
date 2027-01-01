/* DX = status port. Wait for empty command FIFO and no drawing. */
idle:
	movw $0x4000, %cx
1:	inb %dx, %al
	andb $0x0d, %al
	cmpb $4, %al
	je 2f
	loop 1b
io_error:
	movb $1, OFF(failed)
	stc
	ret
2:	clc
	ret
