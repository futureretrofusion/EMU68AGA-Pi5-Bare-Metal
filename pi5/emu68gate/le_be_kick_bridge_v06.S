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
    mrs x10,sctlr_el1
    /* Never reinterpret LE page tables as BE; this routine refuses MMU=1.
     * The LE display frontend remains in flat physical addressing.
     */
    tbnz x10,#0,1f
    orr x10,x10,#0x03000000
    msr sctlr_el1,x10
    isb
    blr x11
    /* Payload disabled its BE MMU before returning. */
    mrs x10,sctlr_el1
    tbnz x10,#0,2f
    bic x10,x10,#0x03000000
    msr sctlr_el1,x10
    isb
    mov sp,x19
    ldp x30,x21,[sp,#16]
    ldp x19,x20,[sp],#32
    ret
1:  mov x0,#0xe1
    b 3f
2:  /* MMU is still on: cannot interpret BE-built page tables as LE.
     * Preserve an explicit physical diagnostic stop, rather than risking
     * a silent endian flip or memory corruption.
     */
    wfe
    b 2b
3:  mov sp,x19
    ldp x30,x21,[sp,#16]
    ldp x19,x20,[sp],#32
    ret
.size pi5_be_gate_call,.-pi5_be_gate_call
