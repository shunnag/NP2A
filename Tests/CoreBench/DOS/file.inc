/* /W never opens an existing file for writing. Give each 128-byte chunk
 * a unique tag so stale sectors and repeated blocks can be detected. */
file_check:
	movw $OFF(file_name), %dx
	xorw %cx, %cx
	movw $0x5b00, %ax
	int $0x21
	jnc 1f
	jmp file_error
1:	movw %ax, %bx
	call start_clock
	xorw %bp, %bp
write_block:
	call stamp_block
	movw $OFF(buffer_a), %dx
	movw $8192, %cx
	movb $0x40, %ah
	int $0x21
	jc file_close_error
	cmpw $8192, %ax
	jne file_close_error
	incw %bp
	cmpw $8, %bp
	jne write_block
	movb $0x3e, %ah
	int $0x21
	jc file_remove_error
	movw $OFF(file_name), %dx
	movw $0x3d00, %ax
	int $0x21
	jc file_remove_error
	movw %ax, %bx
	xorw %bp, %bp
read_block:
	call stamp_block
	movw $OFF(buffer_b), %dx
	movw $8192, %cx
	movb $0x3f, %ah
	int $0x21
	jc file_close_error
	cmpw $8192, %ax
	jne file_close_error
	movw $OFF(buffer_a), %si
	movw $OFF(buffer_b), %di
	movw $4096, %cx
	repe cmpsw
	jne file_close_error
	incw %bp
	cmpw $8, %bp
	jne read_block
	movw $OFF(buffer_b), %dx
	movw $1, %cx
	movb $0x3f, %ah
	int $0x21
	jc file_close_error
	testw %ax, %ax
	jnz file_close_error
	movb $0x3e, %ah
	int $0x21
	jc file_remove_error
	call stop_clock
	call remove_own
	jc file_error
	say file_label
	jmp show_clock
file_close_error:
	movb $0x3e, %ah
	int $0x21
file_remove_error:
	call remove_own
file_error:
	movb $1, OFF(failed)
	say file_bad
	ret
remove_own:
	movw $OFF(file_name), %dx
	movb $0x41, %ah
	int $0x21
	ret
stamp_block:
	movw $OFF(buffer_a), %si
	movw %bp, %ax
	movw $6, %cx
	shlw %cl, %ax
	movw $64, %cx
1:	movw %ax, (%si)
	incw %ax
	addw $128, %si
	loop 1b
	ret
file_name: .asciz "N98TEST.TMP"
file_label: .ascii "FILE 64KiB write+close+read+compare=OK$"
file_bad: .ascii "FILE check failed or N98TEST.TMP already present\r\n$"
