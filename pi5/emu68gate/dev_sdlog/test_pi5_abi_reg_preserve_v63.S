/* SPDX-License-Identifier: MIT
 * QEMU-only AAPCS64 invariant probe for the REAL LE->BE gate.
 * Calls mock BE JIT which trashes GPR x20..x29 and q8..q15.
 */
.section .text, "ax"
.align 4
.global pi5_test_bridge_registers
.type pi5_test_bridge_registers,%function
pi5_test_bridge_registers:
    /* x0 = callback, x1 = GPR output, x2 = SIMD output, x3=report */
    sub sp,sp,#256
    stp x19,x20,[sp,#0]
    stp x21,x22,[sp,#16]
    stp x23,x24,[sp,#32]
    stp x25,x26,[sp,#48]
    stp x27,x28,[sp,#64]
    stp x29,x30,[sp,#80]
    stp q8,q9,[sp,#96]
    stp q10,q11,[sp,#128]
    stp q12,q13,[sp,#160]
    stp q14,q15,[sp,#192]
    stp x1,x2,[sp,#224]
    str x3,[sp,#240]
    mov x19,#0x1019
    mov x20,#0x1020
    mov x21,#0x1021
    mov x22,#0x1022
    mov x23,#0x1023
    mov x24,#0x1024
    mov x25,#0x1025
    mov x26,#0x1026
    mov x27,#0x1027
    mov x28,#0x1028
    mov x29,#0x1029
    movi v8.16b,#0x18
    movi v9.16b,#0x19
    movi v10.16b,#0x1a
    movi v11.16b,#0x1b
    movi v12.16b,#0x1c
    movi v13.16b,#0x1d
    movi v14.16b,#0x1e
    movi v15.16b,#0x1f
    ldr x1,[sp,#240]
    movz x2,#0x1000
    movk x2,#0x0100,lsl #16
    mov w3,#0x100000
    bl pi5_be_gate_call
    ldp x5,x6,[sp,#224]
    stp x19,x20,[x5,#0]
    stp x21,x22,[x5,#16]
    stp x23,x24,[x5,#32]
    stp x25,x26,[x5,#48]
    stp x27,x28,[x5,#64]
    str x29,[x5,#80]
    stp q8,q9,[x6,#0]
    stp q10,q11,[x6,#32]
    stp q12,q13,[x6,#64]
    stp q14,q15,[x6,#96]
    ldp q14,q15,[sp,#192]
    ldp q12,q13,[sp,#160]
    ldp q10,q11,[sp,#128]
    ldp q8,q9,[sp,#96]
    ldp x29,x30,[sp,#80]
    ldp x27,x28,[sp,#64]
    ldp x25,x26,[sp,#48]
    ldp x23,x24,[sp,#32]
    ldp x21,x22,[sp,#16]
    ldp x19,x20,[sp,#0]
    add sp,sp,#256
    ret
.size pi5_test_bridge_registers,.-pi5_test_bridge_registers

.global pi5_mock_be_guest
.type pi5_mock_be_guest,%function
pi5_mock_be_guest:
    /* Deliberately violates AAPCS64 on BE interface, as the guest JIT
     * does. x19 must remain the return trampoline stack anchor, and
     * x30 is the actual return address.
     */
    mov x20,#0xdddd
    mov x21,#0xdddd
    mov x22,#0xffff
    mov x23,#0xffff
    mov x24,#0xffff
    mov x25,#0xffffffff
    mov x26,#0xffff
    mov x27,#0xffff
    mov x28,#0xffff
    mov x29,#0xffff
    movi v8.16b,#0
    movi v9.16b,#0
    movi v10.16b,#0
    movi v11.16b,#0
    movi v12.16b,#0
    movi v13.16b,#0
    movi v14.16b,#0
    movi v15.16b,#0
    mov x0,#0
    ret
.size pi5_mock_be_guest,.-pi5_mock_be_guest
