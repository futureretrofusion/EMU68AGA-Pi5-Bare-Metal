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
    /* The BE Emu68 JIT deliberately assigns x19..x29 to guest CPU
     * registers, violating AAPCS64 callee-save expectations of this LE
     * caller. Save the FULL x19..x30 state before crossing endian mode.
     * q8..q15 are AAPCS callee-saved (lower 64 bits). Preserve full Qs.
     * Stack frame: 12 GPR*8 + 8 SIMD*16 = 224 bytes, aligned to 16.
     */
    sub sp,sp,#224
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
    mov x19,sp
    PI5_FORWARD_EMU68_ARGS
#ifdef PI5_BRIDGE_QEMU_TEST
    /* Host-only stress simulation: same production bridge save/restore,
     * callback clobbers all guest fixed registers and SIMD callee-saves.
     */
    blr x11
    b .Lbridge_return_v63
#else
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
    b .Lbridge_return_v63
1:  mov x0,#0xe1
    b 3f
2:  /* MMU is still on: cannot interpret BE-built page tables as LE.
     * Preserve an explicit physical diagnostic stop, rather than risking
     * a silent endian flip or memory corruption.
     */
    wfe
    b 2b
3:  b .Lbridge_return_v63
#endif
.Lbridge_return_v63:
    /* The BE payload restores x19 from be_saved_le_stack on fault, as
     * established in v0.61. It is the saved LE SP while crossing EE. */
    mov sp,x19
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
    add sp,sp,#224
    ret
.size pi5_be_gate_call,.-pi5_be_gate_call
