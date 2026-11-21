#include "be_abi_forward_v06.inc"
.section .text, "ax"
.align 4
.global pi5_test_forward_emu68
.type pi5_test_forward_emu68,%function
pi5_test_forward_emu68:
    stp x29,x30,[sp,#-16]!
    PI5_FORWARD_EMU68_ARGS
    blr x11
    ldp x29,x30,[sp],#16
    ret
.size pi5_test_forward_emu68,.-pi5_test_forward_emu68
