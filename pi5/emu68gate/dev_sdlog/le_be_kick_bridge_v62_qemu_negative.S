/* SPDX-License-Identifier: MIT
 * Pi5 firmware LE -> genuine Emu68 BE execution -> LE return.
 * Both transitions occur while EL1 MMU is DISABLED. The BE code builds
 * BE-encoded tables BEFORE enabling its own MMU.
 */
#include "be_abi_forward_v06.inc"
.section .text, "ax"
.align 4
.global pi5_be_gate_call
.type pi5_be_gate_call,%function
pi5_be_gate_call:
    /* x0 entry, x1 report physical, x2 ROM physical, x3 ROM bytes.
     * x2/x3 are preserved across SCTLR.EE transition and delivered to BE.
     * No BE pointers or differently endian-packed structs cross the ABI.
     */
    stp x19,x20,[sp,#-32]!
    stp x30,x21,[sp,#16]
    mov x19,sp
    PI5_FORWARD_EMU68_ARGS
    blr x11
    mov sp,x19
    ldp x30,x21,[sp,#16]
    ldp x19,x20,[sp],#32
    ret
.size pi5_be_gate_call,.-pi5_be_gate_call
