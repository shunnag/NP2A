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
	call seek_checks
	jc file_remove_error
	call remove_own
	jc file_error
	jmp file_results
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

/* Seek across 128-byte tags in a nonsequential order. Compare 16 bytes
 * before each boundary and 32 after it, including the tag. The last read
 * starts 16 bytes before EOF and must leave the next byte alone. */
seek_checks:
	movw OFF(elapsed), %ax
	movw %ax, OFF(file_ticks)
	movw OFF(elapsed+2), %ax
	movw %ax, OFF(file_ticks+2)
	movw $OFF(file_name), %dx
	movw $0x3d00, %ax
	int $0x21
	jc 2f
	movw %ax, %bx
	call start_clock
	movw $OFF(seek_table), %bp
1:	movw %ds:(%bp), %ax
	movw %ax, OFF(seek_tag)
	call seek_once
	jc 3f
	addw $2, %bp
	cmpw $OFF(seek_end), %bp
	jb 1b
	movb $0x3e, %ah
	int $0x21
	jc 2f
	call stop_clock
	clc
2:	ret
3:	movb $0x3e, %ah
	int $0x21
	stc
	ret
seek_once:
	movw %ax, %dx
	movb $7, %cl
	shlw %cl, %dx
	subw $16, %dx
	movw %dx, OFF(seek_pos)
	xorw %cx, %cx
	movw $0x4200, %ax
	cmpw $512, OFF(seek_tag)
	jne 1f
	decw %cx
	movb $2, %al
1:	int $0x21
	jc 9f
	testw %dx, %dx
	jnz 9f
	cmpw OFF(seek_pos), %ax
	jne 9f
	movb $0xcc, OFF(buffer_b+16)
	movw $OFF(buffer_b), %dx
	movw $48, %cx
	movb $0x3f, %ah
	int $0x21
	jc 9f
	movw OFF(seek_pos), %si
	andw $8191, %si
	addw $OFF(buffer_a), %si
	movw $OFF(buffer_b), %di
	movw $16, %cx
	cld
	repe cmpsb
	jne 9f
	cmpw $512, OFF(seek_tag)
	jne 2f
	cmpw $16, %ax
	jne 9f
	cmpb $0xcc, OFF(buffer_b+16)
	jne 9f
	clc
	ret
2:	cmpw $48, %ax
	jne 9f
	movw OFF(seek_tag), %ax
	cmpw (%di), %ax
	jne 9f
	addw $2, %di
	/* Wrap the expected pattern when the tag starts an 8 KiB block. */
	cmpw $OFF(buffer_a+8192), %si
	jne 3f
	movw $OFF(buffer_a), %si
3:	addw $2, %si
	movw $30, %cx
	repe cmpsb
	jne 9f
	clc
	ret
9:	stc
	ret
file_results:
	say file_label
	movw $OFF(file_ticks), %si
	call show_clock_at
	say seek_label
	jmp show_clock

seek_label: .ascii "SEEK 16 cross-tag + EOF=OK$"
.balign 2
seek_pos: .space 2
seek_tag: .space 2
file_ticks: .space 4
seek_table:
	.word 1,256,4,255,8,64,3,31,511,128,2,129,16,257,32,510,512
seek_end:
