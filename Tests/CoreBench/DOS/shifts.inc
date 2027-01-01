/* 8086-compatible. Count from 00h through FFh in CL, including full
 * turns. Compare the 9- and 17-bit rings with one step of arithmetic
 * per iteration. PUSH SP selects the expected class on our test CPUs.
 * Check only result and carry. A wrong multi-bit OF must not fail DOS. */
shift_check:
	call start_clock
	xorw %cx, %cx
	xorw %si, %si
shift_seed:
	movw $0x81, %bx             /* CF:AL */
	movw $0x8003, %dx           /* word in memory */
	movw $0x8000, %di           /* incoming CF at bit 15 */
shift_next:
	movw $0x81, %ax
	clc
	rclb %cl, %al
	adcb $0, %ah
	cmpb $32, %cl
	jne 1f
	movw %ax, OFF(rcl32)
1:	rolw $1, %si
	addw %ax, %si
	cmpw %bx, %ax
	je 1f
	call shift_error
1:	movw $0x8003, OFF(rcr_data)
	stc
	rcrw %cl, OFF(rcr_data)
	sbbw %ax, %ax
	andw $0x8000, %ax
	xorw %ax, %si
	xorw OFF(rcr_data), %si
	cmpw %di, %ax
	jne 2f
	cmpw OFF(rcr_data), %dx
	je 3f
2:	call shift_error
3:	addw %bx, %bx
	cmpw $512, %bx
	jb 1f
	subw $511, %bx
1:	shrw $1, %dx
	sbbw %ax, %ax
	andw $0x8000, %ax
	orw %di, %dx
	movw %ax, %di
	incb %cl
	jz shift_end
	cmpw $2, OFF(sp_delta)
	je shift_next
	testb $31, %cl
	jnz shift_next
	jmp shift_seed
shift_error:
	cmpw $-1, OFF(shift_first)
	jne 1f
	movw %cx, OFF(shift_first)
1:	movb $1, OFF(failed)
	ret
shift_end:
	movw %si, OFF(shift_sum)
	call stop_clock
	movw $1, %ax
	movb $33, %cl
	shlw %cl, %ax
	movw %ax, OFF(shl33)
	cmpw $2, OFF(sp_delta)
	jne shift_masked
	expect 0
	movw OFF(shift_sum), %ax
	expect 0x3d67
	jmp shift_signed
shift_masked:
	expect 2
	movw OFF(shift_sum), %ax
	expect 0xfe74
shift_signed:
	movw $0x8001, %ax
	movb $255, %cl
	sarw %cl, %ax
	expect -1
	movw %ax, OFF(sar255)
	movw OFF(rcr_guard), %ax
	expect 0x345a
	movw OFF(rcr_after), %ax
	expect 0xa5cb
	say rcl_label
	movw OFF(rcl32), %ax
	call hex_word
	say shl_label
	movw OFF(shl33), %ax
	call hex_word
	say sar_label
	movw OFF(sar255), %ax
	call hex_word
	say sum_label
	movw OFF(shift_sum), %ax
	call hex_word
	say first_label
	movw OFF(shift_first), %ax
	call hex_word
	jmp show_clock

rcl_label: .ascii "SHIFT RCL32=$"
shl_label: .ascii " SHL33=$"
sar_label: .ascii " SAR255=$"
first_label: .ascii " first=$"
rcl32: .space 2
shl33: .space 2
sar255: .space 2
shift_sum: .space 2
shift_first: .word -1
.balign 2
.byte 0x98
rcr_guard: .word 0x345a
rcr_data: .space 2                 /* deliberately odd, with two guards */
rcr_after: .word 0xa5cb
