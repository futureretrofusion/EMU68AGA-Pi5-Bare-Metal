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
    /* v115 ABI: BE JIT replaces every fixed guest callee-saved GPR.
     * Restore the complete AAPCS64 x18..x29 host register state,
     * including the platform register x18, on every LE return. */
    sub sp,sp,#128
    stp x18,x19,[sp,#0]
    stp x20,x21,[sp,#16]
    stp x22,x23,[sp,#32]
    stp x24,x25,[sp,#48]
    stp x26,x27,[sp,#64]
    stp x28,x29,[sp,#80]
    str x30,[sp,#96]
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
    /* First LE instructions after the BE handoff. The caller-saved
     * x1..x4 were deliberately populated by BE exception return.
     * This is an independent fault snapshot, not be_result[].
     * Integer registers preserve values across EE flip. */
    cmp x0,#0xee
    b.ne .Lv100_not_fault
    movz x12,#0xF100
    movk x12,#0xBAD0,lsl #16
    movk x12,#0xC1A0,lsl #32
    movk x12,#0x0055,lsl #48
    cmp x4,x12
    b.ne .Lv100_not_fault
    adrp x12,pi5_be_fault_regs_v100
    add x12,x12,:lo12:pi5_be_fault_regs_v100
    str x1,[x12,#0]
    str x2,[x12,#8]
    str x3,[x12,#16]
    str x5,[x12,#32] /* V105 A64 opcode */
    str x6,[x12,#40] /* V105 bounded JIT opcode valid */
    /* v114: original fault-time registers via BE GPRs: the
     * trampoline does not touch these between BE RET and here. */
    str x7,[x12,#48]   /* native X30 (LR) */
    str x8,[x12,#56]   /* native X18 guest PC */
    str x9,[x12,#64]   /* native X29 guest A7 */
    str x11,[x12,#72]  /* native X16 guest A3 */
    str x14,[x12,#80]  /* native X0 */
    str x15,[x12,#88]  /* native X19 guest D0 */
    str x20,[x12,#96] /* native X12, translated-code target */
    str x21,[x12,#104]/* native X13, guest A0 */
    str x22,[x12,#112]/* original SP_EL1 */
    str x23,[x12,#120]/* native X17, guest A4 */
    str x24,[x12,#128]/* v117 last translator/dispatch stage */
    str x25,[x12,#136]/* last guest PC at stage */
    str x26,[x12,#144]/* writer / native entry address */
    str x27,[x12,#152]/* translator block/unit */
    str x28,[x12,#160]/* original SPSR_EL1 */
    mov x13,#1
    str x13,[x12,#24]
    dsb sy
.Lv100_not_fault:
    mov sp,x19
    ldr x30,[sp,#96]
    ldp x28,x29,[sp,#80]
    ldp x26,x27,[sp,#64]
    ldp x24,x25,[sp,#48]
    ldp x22,x23,[sp,#32]
    ldp x20,x21,[sp,#16]
    ldp x18,x19,[sp,#0]
    add sp,sp,#128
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
    ldr x30,[sp,#96]
    ldp x28,x29,[sp,#80]
    ldp x26,x27,[sp,#64]
    ldp x24,x25,[sp,#48]
    ldp x22,x23,[sp,#32]
    ldp x20,x21,[sp,#16]
    ldp x18,x19,[sp,#0]
    add sp,sp,#128
    ret
.size pi5_be_gate_call,.-pi5_be_gate_call

/* Fault carrier is owned by the LE frontend. Only the LE gate writes
 * this object, so BE/LE shared report cache coherence is irrelevant. */
.section .bss,"aw",%nobits
.balign 4096
.global pi5_be_fault_regs_v100
pi5_be_fault_regs_v100:
    .skip 256
