/* SPDX-License-Identifier: MIT
 * BE AArch64 payload entry; LE trampoline has changed SCTLR_EL1.EE with
 * MMU disabled. This initializes an independent BE stack, then calls
 * the real Emu68 translation-unit/JIT gate.
 *
 * v0.7 physical FAIL 0x15 FIX: Never write x0, x1 or x2 while
 * establishing the BE stack. The earlier code used x2 as scratch,
 * overwriting third C argument rom_bytes (1048576) with the stack
 * address 0x7A7000. Both v0.5 and v0.6 failed with the same error.
 * x9 is a caller-clobbered temporary and the arguments survive.

 */
.section .text.be_boot, "ax"
.align 4
.global be_payload_entry
.type be_payload_entry,%function
be_payload_entry:
    adrp x9,__be_stack_top
    add x9,x9,:lo12:__be_stack_top
    mov sp,x9
    /* Save LE return and report address for synchronous EL1 abort recovery. */
    adrp x9,be_return_lr
    add x9,x9,:lo12:be_return_lr
    str x30,[x9]
    adrp x9,be_report_pointer
    add x9,x9,:lo12:be_report_pointer
    str x0,[x9]
    /* x19 is the LE trampoline's saved stack pointer. The native
     * Emu68 fixed-register engine replaces x19 while executing guest
     * code. Recover it before RET to avoid an exception-handler fault
     * in the LE trampoline's 'mov sp,x19' on genuine guest aborts.
     */
    adrp x9,be_saved_le_stack
    add x9,x9,:lo12:be_saved_le_stack
    str x19,[x9]
    adrp x9,be_saved_vbar
    add x9,x9,:lo12:be_saved_vbar
    mrs x10,vbar_el1
    str x10,[x9]
    adrp x9,be_exception_vectors
    add x9,x9,:lo12:be_exception_vectors
    msr vbar_el1,x9
    isb
    b emu68_be_entry
.size be_payload_entry,.-be_payload_entry

/* Real BE exception vectors located in the BE-mapped RO/X payload.
 * On abort, disable translation first and deliver fault status to LE.
 * IRQs are masked by first-stage start.S.
 */
.section .text.be_vectors,"ax"
.balign 2048
.global be_exception_vectors
be_exception_vectors:
.rept 16
    b be_exception_recover
    .balign 128
.endr
be_exception_recover:
    /* Emu68 fixes guest A0 in x13. Preserve the original before we
     * overwrite x13 with FAR_EL1. This path never returns to guest code.
     * TPIDR_EL1 is used only as a fault-handler scratch capture.
     */
    msr tpidr_el1,x13
    mrs x12,esr_el1
    mrs x13,far_el1
    mrs x14,elr_el1
    mrs x15,spsr_el1
    mrs x16,sctlr_el1
    mrs x10,sctlr_el1
    bic x10,x10,#0x1000
    bic x10,x10,#0x0004
    bic x10,x10,#0x0001
    dsb sy
    msr sctlr_el1,x10
    isb
    adrp x9,be_report_pointer
    add x9,x9,:lo12:be_report_pointer
    ldr x11,[x9]
    cbz x11,be_emergency_halt
    mov w10,#0xee
    strb w10,[x11,#10]
    strb w10,[x11,#15]
    str w12,[x11,#100]
    str w13,[x11,#104]
    str w14,[x11,#108]
    str w15,[x11,#112]
    str w16,[x11,#116]
    /* Store full 64-bit exception address and native execution registers.
     * BE stores are in byte order visible to the LE be64wire decoder.
     * Buffer is 64-aligned, 384 bytes, inside its one mapped 4KiB page.
     * Capture before restoring Emu68's fixed guest x19 register.
     */
    str x14,[x11,#128]  /* full ELR */
    str x13,[x11,#136]  /* full FAR */
    str x12,[x11,#144]  /* full ESR */
    str x15,[x11,#152]  /* full SPSR */
    str x16,[x11,#160]  /* full SCTLR */
    str x0,[x11,#168]
    str x1,[x11,#176]
    str x2,[x11,#184]
    str x3,[x11,#192]
    str x4,[x11,#200]
    str x5,[x11,#208]
    str x6,[x11,#216]
    str x7,[x11,#224]
    str x19,[x11,#232]
    str x20,[x11,#240]
    str x21,[x11,#248]
    str x22,[x11,#256]
    str x23,[x11,#264]
    str x24,[x11,#272]
    str x25,[x11,#280]
    str x26,[x11,#288]
    str x27,[x11,#296]
    str x28,[x11,#304]
    str x29,[x11,#312]
    str x18,[x11,#320]   /* Emu68 live 68K PC fixed at x18 */
    mrs x8,tpidr_el1
    str x8,[x11,#328]    /* original guest A0 from x13 */
    adrp x9,be_saved_vbar
    add x9,x9,:lo12:be_saved_vbar
    ldr x10,[x9]
    msr vbar_el1,x10
    isb
    adrp x9,be_return_lr
    add x9,x9,:lo12:be_return_lr
    ldr x30,[x9]
    adrp x9,be_saved_le_stack
    add x9,x9,:lo12:be_saved_le_stack
    ldr x19,[x9]
    mov x0,#0xee
    ret
be_emergency_halt:
    wfe
    b be_emergency_halt
.section .bss,"aw",%nobits
.balign 8
be_return_lr: .skip 8
be_report_pointer: .skip 8
be_saved_vbar: .skip 8
be_saved_le_stack: .skip 8

.section .text.be_restore,"ax"
.global be_restore_le_vectors
.type be_restore_le_vectors,%function
be_restore_le_vectors:
    adrp x9,be_saved_vbar
    add x9,x9,:lo12:be_saved_vbar
    ldr x10,[x9]
    msr vbar_el1,x10
    isb
    ret
