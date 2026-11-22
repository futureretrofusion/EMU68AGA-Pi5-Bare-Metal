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
    sub sp,sp,#400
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
    /* v89: original Emu68 uses q19..q26 as fixed 68k FPU context.
     * A synchronous custom MMIO trap calls the original AGA 1.119
     * C engine, which can clobber caller-saved SIMD q19..q26.
     * Save ALL eight 128-bit registers and native FPCR/FPSR before
     * ANY C bridge call and restore before ERET. Host C remains ABI-
     * compliant while the native JIT resumes completely unchanged.
     * Original first 256-byte GPR spill layout stays identical.
     */
    stp q19,q20,[sp,#256]
    stp q21,q22,[sp,#288]
    stp q23,q24,[sp,#320]
    stp q25,q26,[sp,#352]
    mrs x9,fpcr
    str x9,[sp,#384]
    mrs x9,fpsr
    str x9,[sp,#392]
    /* v123 FIRST-FAULT forensic: immediately after full GPR and SIMD
     * spill and BEFORE *ANY* guest bus C helper. A genuine 68K ROM
     * write caused ESR=0x9600004F/FAR=$F80000 while later data-side
     * opcode snapshot at JIT RX ELR decoded to CINC, not STR.
     * Capture BOTH data-side RX and writer alias 5-word windows.
     * This does not observe the I-cache fetch stream; do not claim so.
     * Sampling only EC=0x25, L3 write permission and ROM FAR avoids
     * overhead on ordinary synchronous CIA/custom MMIO instructions.
     * Safeguard ELR within JIT RX aperture with 8B before / after and
     * use AT S1E1R to validate both translations before dereference.
     * All x9..x17 registers used here are already in the saved
     * exception frame, so the existing resume path remains unchanged.
     * Report is cleaned to PoC by original v99 path if fatal. */
    mrs x9,esr_el1
    lsr x10,x9,#26
    cmp x10,#0x25
    b.ne .Lv123_prehelper_done
    and x10,x9,#0x7f
    cmp x10,#0x4f
    b.ne .Lv123_prehelper_done
    mrs x12,far_el1
    movz x10,#0xe0,lsl #16
    cmp x12,x10
    b.lo .Lv123_prehelper_done
    movz x10,#0x100,lsl #16
    cmp x12,x10
    b.hs .Lv123_prehelper_done
    mrs x14,elr_el1
    movz x9,#0x2000,lsl #16
    movk x9,#0x10,lsl #32 /* RX JIT base 0x1020000000 */
    subs x12,x14,x9
    b.lo .Lv123_prehelper_done
    cmp x12,#8
    b.lo .Lv123_prehelper_done
    movz x10,#0x20,lsl #16 /* JIT arena 2MiB */
    sub x10,x10,#12
    cmp x12,x10
    b.hi .Lv123_prehelper_done
    at s1e1r,x14
    isb
    mrs x17,par_el1
    tbnz x17,#0,.Lv123_prehelper_done
    movz x9,#0x10,lsl #32 /* remove executable alias bit */
    sub x9,x14,x9
    at s1e1r,x9
    isb
    mrs x10,par_el1
    tbnz x10,#0,.Lv123_prehelper_done
    adrp x11,be_report_pointer
    add x11,x11,:lo12:be_report_pointer
    ldr x11,[x11]
    cbz x11,.Lv123_prehelper_done
    str x14,[x11,#3000] /* explicit ELR for snapshot attribution */
    ldr w12,[x14,#-8]
    str w12,[x11,#3008]
    ldr w12,[x14,#-4]
    str w12,[x11,#3012]
    ldr w12,[x14]
    str w12,[x11,#3016]
    ldr w12,[x14,#4]
    str w12,[x11,#3020]
    ldr w12,[x14,#8]
    str w12,[x11,#3024]
    ldr w12,[x9,#-8]
    str w12,[x11,#3028]
    ldr w12,[x9,#-4]
    str w12,[x11,#3032]
    ldr w12,[x9]
    str w12,[x11,#3036]
    ldr w12,[x9,#4]
    str w12,[x11,#3040]
    ldr w12,[x9,#8]
    str w12,[x11,#3044]
    movz w12,#0x51a5
    str w12,[x11,#3048]
    str x17,[x11,#3056] /* RX translation */
    str x10,[x11,#3064] /* RW translation */
.Lv123_prehelper_done:
    /* v67: save first/last JIT fault at F803E8 or F803EA before bus
     * emulation. x9..x12 are scratch only AFTER full register spill.
     * Report slots 2672..2743 are reserved, no guest MMU changes.
     */
    ldr x9,[sp,#144]
    movz x10,#0x3e8
    movk x10,#0xf8,lsl #16
    cmp x9,x10
    b.eq .Lv67_capture
    add x10,x10,#2
    cmp x9,x10
    b.ne .Lv67_capture_done
.Lv67_capture:
    adrp x11,be_report_pointer
    add x11,x11,:lo12:be_report_pointer
    ldr x11,[x11]
    cbz x11,.Lv67_capture_done
    ldr x12,[x11,#2720]
    add x12,x12,#1
    str x12,[x11,#2720]
    str x9,[x11,#2672]
    ldr x9,[sp,#232]
    str x9,[x11,#2680]  /* fault-time real native x29 / A7 */
    ldr x9,[sp,#104]
    str x9,[x11,#2688]  /* fault-time native x13 / A0 */
    mrs x9,far_el1
    str x9,[x11,#2696]
    mrs x9,esr_el1
    str x9,[x11,#2704]
    mrs x9,elr_el1
    str x9,[x11,#2712]
.Lv67_capture_done:
    /* v61: exact Kickstart ROM absent-RAM probe at 2MiB boundary.
     * Guest instruction $F8027E MOVE.L D0,(A3) generated by the
     * original Emu68 native translator: STR W19,[X16] 0xB9000213.
     *
     * The real Amiga has no responding RAM at 0x00200000; a write
     * there has no effect. Do not create fake writable RAM.
     *
     * Gate ALL of:
     *   EC=0x25, DFSC=0x06 (L2 translation fault), WnR=1;
     *   FAR=0x00200000; JIT-RX ELR inside 2MiB aperture;
     *   actual code word at ELR decodes to STR W19,[X16];
     *   spilled X16 (the base register) equals FAR.
     *
     * Any mismatch falls into the original fatal path, never skip.
     * This instruction has no pre/post writeback, and no flags side
     * effects. Restore all 31 GPRs, SP and PSTATE, and ERET ELR+4.
     */
    mrs x9,esr_el1
    lsr x10,x9,#26
    cmp x10,#0x25
    b.ne .Lcheck_icache_retry_v61
    and x10,x9,#0x7f
    cmp x10,#0x46
    b.ne .Lcheck_icache_retry_v61
    mrs x10,far_el1
    movz x11,#0x20,lsl #16
    cmp x10,x11
    b.ne .Lcheck_icache_retry_v61
    ldr x11,[sp,#128]    /* saved native x16 / A3 base */
    cmp x11,x10
    b.ne .Lcheck_icache_retry_v61
    mrs x11,elr_el1
    movz x12,#0x2000,lsl #16
    movk x12,#0x10,lsl #32
    subs x13,x11,x12
    b.lo .Lcheck_icache_retry_v61
    movz x14,#0x20,lsl #16
    sub x14,x14,#4
    cmp x13,x14
    b.hi .Lcheck_icache_retry_v61
    ldr w12,[x11]       /* read actual JIT RX alias while MMU is ON */
    rev w12,w12          /* BE data load -> LE ARM64 opcode */
    movz w13,#0x0213
    movk w13,#0xb900,lsl #16
    cmp w12,w13          /* STR W19,[X16], no indexing/writeback */
    b.ne .Lcheck_icache_retry_v61
    adrp x12,be_bus_probe_skips
    add x12,x12,:lo12:be_bus_probe_skips
    ldr x13,[x12]
    cmp x13,#16
    b.hs .Lcheck_icache_retry_v61
    add x13,x13,#1
    str x13,[x12]
    dc cvac,x12
    adrp x12,be_bus_probe_last_elr
    add x12,x12,:lo12:be_bus_probe_last_elr
    str x11,[x12]
    dc cvac,x12
    dsb sy
    add x11,x11,#4
    msr elr_el1,x11
    isb
    b .Lrestore_bus_resume_v61
.Lcheck_icache_retry_v61:
    /* v61: central decoder for genuinely unmapped C-region accesses.
     * Our original exact $200000 no-op write handler runs first.
     * The helper sees ESR/FAR/ELR and a pointer to the saved x0-x30.
     * It validates actual A64 opcode, size, base/offset and WnR;
     * it never creates RAM or handles custom-register/Gayle pages.
     * On unsupported op we restore ALL original registers before the
     * existing fatal path, preserving valid diagnostic capture.
     */
    mrs x0,esr_el1
    mrs x1,far_el1
    mrs x2,elr_el1
    mov x3,sp
    /* v89 synchronous custom DFFxxx writes must be received in ORDER.
     * First try the real chipset write-permission fault handler.
     * If not a known guest STRB/H/W, retry original C-region open-bus
     * decoder with freshly loaded ESR/FAR/ELR/GPRs. */
    /* v118: process actual custom/CIA guest LDR synchronously, before
     * the legacy store decoder. Successful read updates original saved
     * Xt and may clear DSKBYTR, CLXDAT or CIA ICR exactly once. */
    bl pi5_custom_emulate_read_v118
    cbnz w0,.Lv89_bus_handled
    mrs x0,esr_el1
    mrs x1,far_el1
    mrs x2,elr_el1
    mov x3,sp
    bl pi5_custom_emulate_v89
    cbnz w0,.Lv89_bus_handled
    /* v126: bounded ROM bus write-acknowledge for decoded STRB/H/W
     * to either mapped Kickstart window. No ROM backing is written,
     * no generic faults are skipped. The helper checks saved
     * native registers against FAR, and may update saved base
     * register for pre/post-indexing. The shared handled path
     * advances ELR exactly once before ERET. */
    mrs x0,esr_el1
    mrs x1,far_el1
    mrs x2,elr_el1
    mov x3,sp
    bl pi5_rom_bus_write_v126
    cbnz w0,.Lv89_bus_handled
    mrs x0,esr_el1
    mrs x1,far_el1
    mrs x2,elr_el1
    mov x3,sp
    bl pi5_bus_emulate_v61
.Lv89_bus_handled:
    /* v67: preserve bus helper return and A7 on resumed exceptions. */
    adrp x11,be_report_pointer
    add x11,x11,:lo12:be_report_pointer
    ldr x11,[x11]
    cbz x11,.Lv67_bus_log_done
    ldr x10,[x11,#2720]
    cbz x10,.Lv67_bus_log_done
    uxtw x10,w0
    str x10,[x11,#2728]
    ldr x10,[sp,#232]
    str x10,[x11,#2736]
.Lv67_bus_log_done:
    cbz w0,.Lbus_c_rejected_v61
    mrs x11,elr_el1
    add x11,x11,#4
    msr elr_el1,x11
    dsb ish
    isb
    b .Lrestore_bus_resume_v61
/* v125 source-level forensic. This executes only after every
 * normal guest bus helper rejected the trap. The entire native
 * context has been preserved in the 400B spill and we do not ERET.
 * The called helper only looks at a diagnostic JIT-generation ring.
 * It may write 2744..2847, never the v123 ESR/RX/RW report slots. */
.Lbus_c_rejected_v61:
    mrs x0,elr_el1
    adrp x9,be_report_pointer
    add x9,x9,:lo12:be_report_pointer
    ldr x1,[x9]
    bl pi5_fx_lookup_v125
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
    /* Original I-cache retry handler remains unchanged. */
    /* v61 hardware-only, bounded JIT I-cache retry experiment.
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
    cbnz x10,.Lnormal_fault_v61
    mrs x11,elr_el1
    movz x12,#0x2000,lsl #16
    movk x12,#0x10,lsl #32
    subs x13,x11,x12
    b.lo .Lnormal_fault_v61
    movz x14,#0x20,lsl #16
    cmp x13,x14
    b.hs .Lnormal_fault_v61
    adrp x12,be_jit_retry_count
    add x12,x12,:lo12:be_jit_retry_count
    ldr x14,[x12]
    cbnz x14,.Lnormal_fault_v61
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
.Lrestore_bus_resume_v61:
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
    ldp q19,q20,[sp,#256]
    ldp q21,q22,[sp,#288]
    ldp q23,q24,[sp,#320]
    ldp q25,q26,[sp,#352]
    ldr x9,[sp,#384]
    msr fpcr,x9
    ldr x9,[sp,#392]
    msr fpsr,x9
    /* x9 is guest state: it was restored above BEFORE touching the
     * FPCR/FPSR scratch. Restore the original x9 once more now. */
    ldr x9,[sp,#72]
    add sp,sp,#400
    eret
.Lnormal_fault_v61:
    /* Emu68 fixes guest A0 in x13. Preserve the original before we
     * overwrite x13 with FAR_EL1. This path never returns to guest code.
     * TPIDR_EL1 is used only as a fault-handler scratch capture.
     */
    /* v117: independent translator and native dispatch breadcrumbs.
     * x24..x28 are preserved here until BE fatal RET. Original fault-
     * time x24..x28 still live in the 400-byte SP spill. Diagnostics
     * only, fatal path; no change to any guest ERET/resume path. */
    adrp x24,pi5_v117_stage
    add x24,x24,:lo12:pi5_v117_stage
    ldr x24,[x24]
    adrp x25,pi5_v117_guest_pc
    add x25,x25,:lo12:pi5_v117_guest_pc
    ldr x25,[x25]
    adrp x26,pi5_v117_writer
    add x26,x26,:lo12:pi5_v117_writer
    ldr x26,[x26]
    adrp x27,pi5_v117_block
    add x27,x27,:lo12:pi5_v117_block
    ldr x27,[x27]
    mrs x28,spsr_el1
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
    /* v65: sample mapped JIT RX instruction before disabling the BE MMU. */
    mov w10,wzr
    tbnz x17,#0,.Lv65_skip_rx
    ldr w10,[x14]
.Lv65_skip_rx:
    str w10,[sp,#248]
    /* Independent read through JIT writer alias; guard 2MiB range. */
    mov w10,wzr
    movz x9,#0x2000,lsl #16
    movk x9,#0x10,lsl #32
    subs x9,x14,x9
    b.lo .Lv65_skip_rw
    movz x12,#0x20,lsl #16
    cmp x9,x12
    b.hs .Lv65_skip_rw
    movz x12,#0x2000,lsl #16
    add x9,x9,x12
    ldr w10,[x9]
.Lv65_skip_rw:
    str w10,[sp,#252]
    /* v61 DIAGNOSTIC ONLY. Capture the translation results FOR THE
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
    /* v99: the fatal path previously turned C/MMU off without first
     * cleaning BE's dirty report lines, so LE could read stale garbage
     * as ESR/FAR/ELR. Preserve the entire 3072-byte report (aligned
     * at a 4K boundary) while the BE MMU is still enabled.
     * D-cache line on Cortex-A76 is 64B; a redundant DC CVAC is safe
     * if a CPU uses a larger line. Clean/DSB before changing SCTLR. */
    adrp x2,be_report_pointer
    add x2,x2,:lo12:be_report_pointer
    ldr x3,[x2]
    cbz x3,.Lv99_report_clean_done
    mov x4,#48
.Lv99_report_clean_loop:
    dc cvac,x3
    add x3,x3,#64
    subs x4,x4,#1
    b.ne .Lv99_report_clean_loop
.Lv99_report_clean_done:
    dsb sy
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
    /* v80: BE native exception did not reach an ordinary CPU yield.
     * Save LAST accepted Fast RAM boundary bus accesses directly into
     * unused report bytes before returning to LE. C helper already
     * cleaned these counters to physical PoC on successful emulation.
     * MMU is OFF; all BE BSS is identity physical at this point.
     * No guest RAM/MMU/exception changes in this diagnostic. */
    adrp x9,pi5_fast_probe_hits_v80
    add x9,x9,:lo12:pi5_fast_probe_hits_v80
    ldr x10,[x9]
    str x10,[x11,#2880]
    adrp x9,pi5_fast_probe_reads_v80
    add x9,x9,:lo12:pi5_fast_probe_reads_v80
    ldr x10,[x9]
    str x10,[x11,#2888]
    adrp x9,pi5_fast_probe_writes_v80
    add x9,x9,:lo12:pi5_fast_probe_writes_v80
    ldr x10,[x9]
    str x10,[x11,#2896]
    adrp x9,pi5_fast_probe_last_far_v80
    add x9,x9,:lo12:pi5_fast_probe_last_far_v80
    ldr x10,[x9]
    str x10,[x11,#2904]
    adrp x9,pi5_fast_probe_last_insn_v80
    add x9,x9,:lo12:pi5_fast_probe_last_insn_v80
    ldr x10,[x9]
    str x10,[x11,#2912]
    mov w10,#0xee
    strb w10,[x11,#10]
    strb w10,[x11,#15]
    /* v77: The earlier JIT RX probe reuses x12 as 0x20000000.
     * ESR_EL1 survives MMU disable and no new exception occurred.
     * Re-read the hardware syndrome, not the stale scratch x12.
     * This corrects both 32-bit and 64-bit diagnostic ESR slots. */
    mrs x12,esr_el1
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
    ldr w10,[sp,#248]
    str w10,[x11,#2656] /* fault-time JIT RX raw BE instruction */
    ldr w10,[sp,#252]
    str w10,[x11,#2660] /* fault-time JIT RW raw BE instruction */
    str x14,[x11,#128]  /* full ELR */
    str x13,[x11,#136]  /* full FAR */
    str x12,[x11,#144]  /* full ESR */
    /* v99 independent fixed-physical snapshot: all values copied straight
     * from the EL1 system registers after MMU/C have been disabled,
     * while the LE-visible physical report buffer is uncached.
     * On valid ESR_EL1, bits 63:32 are zero. Preserve inverted copies
     * and a signature to expose subsequent data corruption. */
    str x12,[x11,#2944]
    str x13,[x11,#2952]
    str x14,[x11,#2960]
    mvn x10,x12
    str x10,[x11,#2968]
    mvn x10,x13
    str x10,[x11,#2976]
    mvn x10,x14
    str x10,[x11,#2984]
    movz x10,#0x99A5
    movk x10,#0xC1A0,lsl #16
    str x10,[x11,#2992]
    dsb sy
    str x15,[x11,#152]  /* full SPSR */
    str x16,[x11,#160]  /* full SCTLR */
    str x17,[x11,#792]  /* fault-time JIT RX PAR_EL1 */
    adrp x9,pi5_bus_accepted_v61
    add x9,x9,:lo12:pi5_bus_accepted_v61
    ldr x10,[x9]
    str x10,[x11,#872]  /* handled C-region accesses */
    adrp x9,pi5_bus_last_far_v61
    add x9,x9,:lo12:pi5_bus_last_far_v61
    ldr x10,[x9]
    str x10,[x11,#880]
    adrp x9,pi5_bus_last_word_v61
    add x9,x9,:lo12:pi5_bus_last_word_v61
    ldr x10,[x9]
    str x10,[x11,#888]
    adrp x9,pi5_bus_last_guest_pc_v61
    add x9,x9,:lo12:pi5_bus_last_guest_pc_v61
    ldr x10,[x9]
    str x10,[x11,#896]
    adrp x9,pi5_bus_repeat_v61
    add x9,x9,:lo12:pi5_bus_repeat_v61
    ldr x10,[x9]
    str x10,[x11,#904]
    adrp x9,pi5_bus_last_attempt_v61
    add x9,x9,:lo12:pi5_bus_last_attempt_v61
    ldr x10,[x9]
    str x10,[x11,#912]
    adrp x9,be_bus_probe_skips
    add x9,x9,:lo12:be_bus_probe_skips
    ldr x10,[x9]
    str x10,[x11,#856] /* earlier no-op bus probe writes */
    adrp x9,be_bus_probe_last_elr
    add x9,x9,:lo12:be_bus_probe_last_elr
    ldr x10,[x9]
    str x10,[x11,#864] /* last accepted ARM ELR */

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
    ldr x10,[sp,#192]
    str x10,[x11,#272]
    ldr x10,[sp,#200]
    str x10,[x11,#280]
    ldr x10,[sp,#208]
    str x10,[x11,#288]
    ldr x10,[sp,#216]
    str x10,[x11,#296]
    ldr x10,[sp,#224]
    str x10,[x11,#304]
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
    add x10,sp,#400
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
    /* v64 forensic only, after BE MMU has been disabled:
     * Read exactly four WORD-ALIGNED guest slow-RAM range-list entries
     * corresponding to the original 68K A0 (native x13). These are
     * physical SDRAM at 0x02400000+, never a memory-mapped SD/MMIO
     * controller, and only if A0 lies in the 512KiB real slow-RAM area.
     * Input register x13 is saved untouched at [sp,#104]. There is no
     * guest state mutation, no memory writes beyond the existing report.
     * All report slots [2592..2639] are unused in v61/v63.
     */
    ldr x9,[sp,#104]        /* saved guest A0 = native x13 */
    movz x10,#0xc0,lsl #16 /* guest slow RAM VA 0x00c00000 */
    subs x12,x9,x10
    b.lo .Lrange_capture_end_v64
    movz x10,#0x8,lsl #16 /* 0x80000 bytes total */
    sub x10,x10,#16
    cmp x12,x10
    b.hi .Lrange_capture_end_v64
    tst x9,#3
    b.ne .Lrange_capture_end_v64
    movz x10,#0x240,lsl #16 /* physical slow RAM 0x02400000 */
    add x10,x10,x12
    ldp w12,w13,[x10,#0]
    ldp w14,w15,[x10,#8]
    str x9,[x11,#2592]
    str x12,[x11,#2600]
    str x13,[x11,#2608]
    str x14,[x11,#2616]
    str x15,[x11,#2624]
    mov x16,#1
    str x16,[x11,#2632]
.Lrange_capture_end_v64:
    /* FAR 0x80000000 requires L1 index 2 in the 48-bit TTBR0 walk.
     * This index is deliberately UNMAPPED by be_mmu_setup. Capture
     * actual descriptor so we can distinguish a corrupt guest pointer
     * from corruption of the page-table hierarchy itself.
     */
    adrp x9,l1
    add x9,x9,:lo12:l1
    ldr x10,[x9,#16]     /* L1[2] for VA 0x80000000 */
    str x10,[x11,#2640]
    /* v61: hardware fault at CHIP_RAM_PA 0x02000000, L2 write fault.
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
    /* V100: zero-memory-copy fault transfer over AArch64 GPRs.
     * ESR_EL1/FAR_EL1/ELR_EL1 are read directly just before leaving
     * BE mode and are returned in x1/x2/x3. LE bridge consumes these
     * BEFORE touching C, stack or shared report memory.
     * Endianness does not change the integer register values. */
    mrs x1,esr_el1
    mrs x2,far_el1
    mrs x3,elr_el1
    /* V105 exact opcode returned in x5; no dependence on shared
     * BE fault-report cache. The BE MMU is already disabled here.
     * The faulting RX address is an alias of physical jit_backing.
     * A64 instructions are little-endian despite BE data mode. */
    mov x5,#0
    mov x6,#0
    movz x9,#0x2000,lsl #16
    movk x9,#0x10,lsl #32
    subs x10,x3,x9
    b.lo .Lv105_fault_opcode_done
    movz x9,#0x20,lsl #16
    sub x9,x9,#4
    cmp x10,x9
    b.hi .Lv105_fault_opcode_done
    adrp x9,jit_backing
    add x9,x9,:lo12:jit_backing
    add x9,x9,x10
    ldr w5,[x9]
    rev w5,w5
    mov x6,#1
.Lv105_fault_opcode_done:
    movz x4,#0xF100
    movk x4,#0xBAD0,lsl #16
    movk x4,#0xC1A0,lsl #32
    movk x4,#0x0055,lsl #48
    /* v114: capture fault-time GPRs from the original 400-byte EL1
     * exception spill, not from the possibly clobbered live registers.
     * No change to guest state; BE immediately returns fault status.
     *
     * LE trampoline preserves x7,x8,x9,x11,x14,x15 long enough to
     * commit the six values into its independent GPR carrier.
     * This is in the FATAL branch ONLY, after all MMU/cache cleanup. */
    ldr x7,[sp,#240]      /* original X30: native return address */
    ldr x8,[sp,#144]      /* original X18: native guest 68K PC */
    ldr x9,[sp,#232]      /* original X29: native guest A7 */
    ldr x11,[sp,#128]     /* original X16: native guest A3 */
    ldr x14,[sp,#0]      /* original X0 */
    ldr x15,[sp,#152]    /* original X19: native guest D0 */
    /* v115: original X12 was dispatch target, X13 guest A0;
     * SP is original EL1 stack before this exception handler's spill.
     * These copies are only used on the fatal non-return path. */
    ldr x20,[sp,#96]
    ldr x21,[sp,#104]
    add x22,sp,#400
    ldr x23,[sp,#136]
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
.balign 8
be_bus_probe_skips: .skip 8
be_bus_probe_last_elr: .skip 8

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
