/* Exercise the real DOS timer reader with deterministic port samples.
 * This COM is for the host test only. N98 and G98 always use IN AX. */
.text
.code16
#define OFF(x) (x-origin+0x100)
#define ARTIC_READ(port) lodsw
.macro say msg
	movw $OFF(\msg), %dx
	movb $9, %ah
	int $0x21
.endm
origin:
	cld
	movw $OFF(port_words), %si
	movw $0xa55a, %bx
	movw $0x5aa5, %cx
	call start_clock
	call stop_clock
	cmpw $0xa55a, %bx
	jne bad
	cmpw $0x5aa5, %cx
	jne bad
	cmpw $OFF(stale), %si
	jne bad
	cmpw $0xfff4, OFF(t0)
	jne bad
	cmpw $0x00ff, OFF(t0+2)
	jne bad
	cmpw $0x0020, OFF(elapsed)
	jne bad
	cmpb $0, OFF(elapsed+2)
	jne bad
	cmpb $0, OFF(no_clock)
	jne bad
	call ticks
	cmpw $OFF(after_stale), %si
	jne bad
	cmpb $1, OFF(no_clock)
	jne bad
	call check_totals
	say success
	movw $0x4c00, %ax
	int $0x21
bad:	say error
	movw $0x4c01, %ax
	int $0x21

/* First the retry limit above, then RAM totals 0, 1, 256 and 65536.
 * Mirror DOS output so the host can check the real formatter. */
check_totals:
	movw $2, OFF(vr_planes)
	movw $1, OFF(vr_times+4)
	call vr_report
	movb $0, OFF(no_clock)
	movw $0, OFF(vr_times+4)
	call vr_report
	movw $1, OFF(vr_times+4)
	call vr_report
	movw $8, OFF(vr_planes)
	movw $256, OFF(vr_times+4)
	movw $0xabcd, OFF(vr_times+28)
	movb $0xef, OFF(vr_times+30)
	call vr_report
	movw $0, OFF(vr_times+4)
	movb $1, OFF(vr_times+6)
	jmp vr_report

#include "clock.inc"
#include "vr-report.inc"

port_words:
	/* Stable outer pair, wrong overlap. Retry and accept FFFFF4. */
	.word 0x1234, 0x3578, 0x1234
	.word 0xffff, 0xfff4, 0xffff
	/* Carry after the low read. Accept 000014 across the wrap. */
	.word 0xffff, 0xfffd, 0
	.word 0, 0x0014, 0
stale:
	.rept 16
	.word 0x8456, 0x5601, 0x8457
	.endr
after_stale:
	.word 0, 0, 0
t0: .space 4
elapsed: .space 4
no_clock: .byte 0
elapsed_label: .ascii " t=$"
missing: .ascii "N/A\r\n$"
crlf: .ascii "\r\n$"
success: .ascii "N98:OK ARTIC overlap carry wrap limit\r\n$"
error: .ascii "N98:FAIL ARTIC\r\n$"
