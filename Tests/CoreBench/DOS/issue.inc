/* Wait for space separately for each command and parameter. */
send:
	pushw %ax
	pushw %cx
	movw $0x4000, %cx
1:	inb $0xa0, %al
	testb $2, %al
	jz 2f
	loop 1b
	popw %cx
	popw %ax
	jmp io_error
2:	popw %cx
	popw %ax
	outb %al, %dx
	clc
	ret

/* A table entry contains parameter count, command, then parameters.
 * FF terminates a sequence. Input SI, output DX = A0h. */
issue:
	movw $0xa0, %dx
	call idle
	jc 4f
1:	lodsb
	cmpb $0xff, %al
	je 3f
	xorb %ah, %ah
	movw %ax, %cx
	lodsb
	movw $0xa2, %dx
	call send
	jc 4f
	movw $0xa0, %dx
	jcxz 1b
2:	lodsb
	call send
	jc 4f
	loop 2b
	jmp 1b
3:	clc
4:	ret
