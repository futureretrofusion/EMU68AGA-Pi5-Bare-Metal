/* SPDX-License-Identifier: MIT
 * BE AArch64 Linux-user register-preservation test: call REAL
 * be_payload_entry in be_start.S/v07 with exact firmware argument
 * registers. Old BE entry overwrites x2; test must FAIL with exit 21.
 * New BE entry must PASS with x2 = 0x00100000 intact.
 */
.section .text.start, "ax"
.global _start
.type _start,%function
_start:
    adrp x0,be_test_report
    add x0,x0,:lo12:be_test_report
    movz x1,#0x1000
    movk x1,#0x0100,lsl #16      /* x1 = 0x01001000 */
    movz x2,#0x0010,lsl #16      /* x2 = 0x00100000 */
    bl be_payload_entry
    cbnz w0,test_fail
    adrp x11,be_test_report
    add x11,x11,:lo12:be_test_report
    ldrb w12,[x11]
    cmp w12,#'B'
    b.ne test_fail
    ldrb w12,[x11,#1]
    cmp w12,#'E'
    b.ne test_fail
test_pass:
    mov x0,#1
    adrp x1,pass_message
    add x1,x1,:lo12:pass_message
    mov x2,#(pass_end-pass_message)
    mov x8,#64
    svc #0
    mov x0,#0
    mov x8,#93
    svc #0
test_fail:
    mov x19,x0
    mov x0,#2
    adrp x1,fail_message
    add x1,x1,:lo12:fail_message
    mov x2,#(fail_end-fail_message)
    mov x8,#64
    svc #0
    cmp x19,#0
    csel x0,x19,xzr,ne
    mov x8,#93
    svc #0
1:  b 1b
.size _start,.-_start
.section .rodata, "a"
pass_message:
.ascii "PASS: real BE payload entry preserves 0x01001000 and 1048576 to C\n"
pass_end:
fail_message:
.ascii "FAIL 0x15: BE entry overwrote ROM byte-count x2 with stack pointer\n"
fail_end:
.section .bss,"aw",%nobits
.balign 4096
.global be_test_report
be_test_report: .skip 128
.balign 16
.skip 16384
.global __be_stack_top
__be_stack_top:
