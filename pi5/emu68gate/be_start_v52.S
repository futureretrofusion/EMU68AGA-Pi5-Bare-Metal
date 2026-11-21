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
    /* v0.42: preserve the *entire* original ARM64 GPR state before
     * touching x9..x16 for ESR/MMU recovery. EL1 SP remains on the BE
     * physical stack. We never resume from this diagnostic path.
     */
    sub sp,sp,#256
    stp x0,x1,[sp,#0]
    stp x2,x3,[sp,#16]
    stp x4,x5,[sp,#32]
    stp x6,x7,[sp,#48]
    stp x8,x9,[sp,#64]
    stp x10,x11,[sp,#80]
    stp x12,x13,[sp,#96]
    stp x14,x15,[sp,#112]
    stp x16,x17,[sp,#128]
    stp x18,x19,[sp,#144]
    stp x20,x21,[sp,#160]
    stp x22,x23,[sp,#176]
    stp x24,x25,[sp,#192]
    stp x26,x27,[sp,#208]
    stp x28,x29,[sp,#224]
    str x30,[sp,#240]
    /* v52 hardware-only, bounded JIT I-cache retry experiment.
     * One retry per BE boot and ONLY for EC==0 (unknown/undefined),
     * with ELR in the 2MiB JIT RX aperture. Never skip an instruction.
     * If cache state is stale, IC IALLU + barriers + ERET at the SAME
     * ELR may let native EMU68 continue; all original GPRs and SP are
     * restored byte-for-byte. If the fault repeats, the original
     * exception-report path executes with RETRY COUNT 1.
     * No retry on a data abort, external abort, or non-JIT ELR.
     */
    mrs x9,esr_el1
    lsr x10,x9,#26
    cbnz x10,.Lnormal_fault_v52
    mrs x11,elr_el1
    movz x12,#0x2000,lsl #16
    movk x12,#0x10,lsl #32
    subs x13,x11,x12
    b.lo .Lnormal_fault_v52
    movz x14,#0x20,lsl #16
    cmp x13,x14
    b.hs .Lnormal_fault_v52
    adrp x12,be_jit_retry_count
    add x12,x12,:lo12:be_jit_retry_count
    ldr x14,[x12]
    cbnz x14,.Lnormal_fault_v52
    mov x14,#1
    str x14,[x12]
    dc cvac,x12  /* Persist one-shot guard before any MMU/C-off fault */
    adrp x12,be_jit_retry_elr
    add x12,x12,:lo12:be_jit_retry_elr
    str x11,[x12]
    dc cvac,x12  /* Persist retry ELR before any MMU/C-off fault */
    /* All guest-visible GPRs and PSTATE are restored before ERET.
     * BE SCTLR remains untouched and guest PC is not advanced.
     */
    dsb ish
    ic iallu
    dsb ish
    isb
    ldp x0,x1,[sp,#0]
    ldp x2,x3,[sp,#16]
    ldp x4,x5,[sp,#32]
    ldp x6,x7,[sp,#48]
    ldp x8,x9,[sp,#64]
    ldp x10,x11,[sp,#80]
    ldp x12,x13,[sp,#96]
    ldp x14,x15,[sp,#112]
    ldp x16,x17,[sp,#128]
    ldp x18,x19,[sp,#144]
    ldp x20,x21,[sp,#160]
    ldp x22,x23,[sp,#176]
    ldp x24,x25,[sp,#192]
    ldp x26,x27,[sp,#208]
    ldp x28,x29,[sp,#224]
    ldr x30,[sp,#240]
    add sp,sp,#256
    eret
.Lnormal_fault_v52:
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
    /* Fault-time EL1 read-translation probe of the actual JIT RX VA.
     * x17 original context has already been spilled to [sp,#136].
     * AT changes PAR_EL1 but does not fault for a missing translation.
     */
    at s1e1r,x14
    isb
    mrs x17,par_el1
    /* v52 DIAGNOSTIC ONLY. Capture the translation results FOR THE
     * FAULTING VA before MMU is changed. x6/x7 have already been
     * spilled to [sp,#48] and will not be used for guest continuation.
     * These do not affect page tables or the cache policy.
     */
    at s1e1w,x13
    isb
    mrs x6,par_el1
    at s1e1r,x13
    isb
    mrs x7,par_el1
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
    str x17,[x11,#792]  /* fault-time JIT RX PAR_EL1 */
    str x6,[x11,#816]  /* FAR translation: EL1 write PAR */
    str x7,[x11,#824]  /* FAR translation: EL1 read PAR */
    ldr x10,[sp,#128] /* saved A3 = native x16 */
    str x10,[x11,#832]
    ldr x10,[sp,#152] /* saved D0 = native x19 */
    str x10,[x11,#840]
    adrp x9,be_jit_retry_count
    add x9,x9,:lo12:be_jit_retry_count
    ldr x10,[x9]
    str x10,[x11,#800] /* number of I-cache retries */
    adrp x9,be_jit_retry_elr
    add x9,x9,:lo12:be_jit_retry_elr
    ldr x10,[x9]
    str x10,[x11,#808] /* ELR where retry was attempted */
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
    /* v0.42: store x0-x30 at [384..631], and original SP at 632.
     * Original context was spilled to the BE physical stack first.
     * Report size is 1024 bytes, page aligned, in one BE-mapped page.
     */
    add x9,x11,#384
    mov x10,sp
    mov w12,#31
.Lsave_all_gprs:
    ldr x13,[x10],#8
    str x13,[x9],#8
    subs w12,w12,#1
    b.ne .Lsave_all_gprs
    add x10,sp,#256
    str x10,[x11,#632]

    /* Capture 8 preceding native code words plus the word at ELR,
     * via real physical JIT backing after turning off BE MMU.
     * Executable RX VA = 0x1020000000, JIT size=2MiB.
     * Missing or unbounded addresses leave valid=0, never read FAR.
     */
    movz x9,#0x2000,lsl #16
    movk x9,#0x10,lsl #32
    subs x10,x14,x9
    b.lo .Ljit_capture_end
    cmp x10,#32
    b.lo .Ljit_capture_end
    movz x12,#0x20,lsl #16
    sub x12,x12,#4
    cmp x10,x12
    b.hi .Ljit_capture_end
    adrp x9,jit_backing
    add x9,x9,:lo12:jit_backing
    add x9,x9,x10
    sub x9,x9,#32
    add x13,x11,#640
    mov w12,#9
.Lcopy_jit_words:
    ldr w10,[x9],#4
    str w10,[x13],#4
    subs w12,w12,#1
    b.ne .Lcopy_jit_words
    mov w10,#1
    str w10,[x11,#676]
.Ljit_capture_end:

    /* Copy 16 original 68K opcode words at x18 guest PC directly
     * from private ROM physical memory: ROM F8 bank starts 0x01081000.
     * No instruction guessing, no guest memory or MMIO dereference.
     */
    ldr x9,[sp,#144]
    movz x10,#0xf8,lsl #16
    subs x9,x9,x10
    b.lo .Lrom_capture_end
    movz x12,#0x8,lsl #16
    sub x12,x12,#32
    cmp x9,x12
    b.hi .Lrom_capture_end
    movz x10,#0x1000
    movk x10,#0x108,lsl #16
    add x10,x10,x9
    add x13,x11,#680
    mov w12,#16
.Lcopy_rom_words:
    ldrh w9,[x10],#2
    strh w9,[x13],#2
    subs w12,w12,#1
    b.ne .Lcopy_rom_words
    mov w10,#1
    str w10,[x11,#712]
.Lrom_capture_end:
    /* v52: hardware fault at CHIP_RAM_PA 0x02000000, L2 write fault.
     * Capture the actual physical page-table entries with MMU disabled.
     */
    mrs x10,ttbr0_el1
    str x10,[x11,#728]
    adrp x9,l0
    add x9,x9,:lo12:l0
    ldr x10,[x9]
    str x10,[x11,#736]
    adrp x9,l1
    add x9,x9,:lo12:l1
    ldr x10,[x9]
    str x10,[x11,#744]
    adrp x9,l2_lo
    add x9,x9,:lo12:l2_lo
    ldr x10,[x9,#128] /* L2 index=16 for CHIP_RAM_PA */
    str x10,[x11,#752]
    /* Read *faulting* VA's L2 entry, not just CHIP_RAM_PA's.
     * Both should agree for FAR=0x02000000, and this catches
     * unexpected FAR changes without relying on a fixed index.
     */
    ldr x10,[x11,#136] /* full FAR saved above */
    lsr x10,x10,#21
    and x10,x10,#0x1ff
    lsl x10,x10,#3
    ldr x10,[x9,x10]
    str x10,[x11,#848]
    adrp x9,l3_chip
    add x9,x9,:lo12:l3_chip
    ldr x10,[x9]
    str x10,[x11,#760]
    mrs x10,tcr_el1
    str x10,[x11,#768]
    mrs x10,mair_el1
    str x10,[x11,#776]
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
.balign 8
be_jit_retry_count: .skip 8
be_jit_retry_elr: .skip 8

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
