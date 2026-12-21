/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * MP (message passing). The writer publishes payload, then sequence.
 * The reader consumes sequence, then payload. The acknowledgement
 * prevents the next iteration from racing the previous data read.
 * All accesses are aligned and the three words are 128 bytes apart.
 * No Darwin calls, stack, external branch or relocation in either loop.
 * A bounded spin protects the other worker if a vCPU has to exit.
 */
.text
.p2align 6
.globl _rs_mp_start
_rs_mp_start:
.macro setup
    ldr w2, [x0]
    mov w1, #1
    add x3, x0, #128         // sequence
    add x4, x0, #256         // payload
    add x5, x0, #384         // acknowledgement
.endm
.macro send mode
    setup
1:  str w1, [x4]
.if \mode == 2
    dmb ish
.endif
.if \mode == 1
    stlr w1, [x3]
.else
    str w1, [x3]
.endif
    mov w8, #0x10000000
2:  ldar w6, [x5]
    cmp w6, w1
    b.eq 3f
    subs w8, w8, #1
    b.ne 2b
    ret
3:  add w1, w1, #1
    cmp w1, w2
    b.ls 1b
    str w2, [x0, #8]
    ret
.endm
.macro receive mode
    setup
    mov w7, #0
1:  mov w8, #0x10000000
2:
.if \mode == 1
    ldar w6, [x3]
.else
    ldr w6, [x3]
.endif
    cmp w6, w1
    b.eq 3f
    subs w8, w8, #1
    b.ne 2b
    ret
3:
.if \mode == 2
    dmb ish
.endif
    ldr w6, [x4]
    cmp w6, w1
    cinc w7, w7, ne
    stlr w1, [x5]
    add w1, w1, #1
    cmp w1, w2
    b.ls 1b
    str w7, [x0, #4]
    str w2, [x0, #12]
    ret
.endm

.globl _rs_mp_send_plain
_rs_mp_send_plain:
    send 0
.p2align 6
.globl _rs_mp_receive_plain
_rs_mp_receive_plain:
    receive 0
.p2align 6
.globl _rs_mp_send_acquire
_rs_mp_send_acquire:
    send 1
.p2align 6
.globl _rs_mp_receive_acquire
_rs_mp_receive_acquire:
    receive 1
.p2align 6
.globl _rs_mp_send_barrier
_rs_mp_send_barrier:
    send 2
.p2align 6
.globl _rs_mp_receive_barrier
_rs_mp_receive_barrier:
    receive 2
.globl _rs_mp_end
_rs_mp_end:
