
/* Continuous 68K instruction context, all D0-D7/A0-A7 registers,
 * PC/SR/retired instructions preserved across Emu68 JIT blocks.
 * Normal AArch64 ABI registers are preserved on return to C.
 * Live CPU context offsets (BE): d0..d7=0..31,a0..a7=32..63,
 * pc=64,sr=68,insns=72.
 */
.section .text
.global pi5_run_kick_live
.type pi5_run_kick_live,%function
pi5_run_kick_live:
    sub sp,sp,#192
    stp x18,x19,[sp,#0]
    stp x20,x21,[sp,#16]
    stp x22,x23,[sp,#32]
    stp x24,x25,[sp,#48]
    stp x26,x27,[sp,#64]
    stp x28,x29,[sp,#80]
    str x30,[sp,#96]
    str x2,[sp,#104]
    /* v86 QEMU only: EMU68 FPU JIT uses callee-saved v8..v15;
     * original integer-only capture did not preserve low64 D lanes.
     * Do not leak JIT FP state into the host C translator.
     */
    stp d8,d9,[sp,#128]
    stp d10,d11,[sp,#144]
    stp d12,d13,[sp,#160]
    stp d14,d15,[sp,#176]
    mov x12,x0
    mov x9,x2
    movi v19.16b,#0
    movi v20.16b,#0
    ldp w19,w20,[x9,#0]
    ldp w21,w22,[x9,#8]
    ldp w23,w24,[x9,#16]
    ldp w25,w26,[x9,#24]
    ldp w13,w14,[x9,#32]
    ldp w15,w16,[x9,#40]
    ldp w17,w27,[x9,#48]
    ldp w28,w29,[x9,#56]
    ldr w18,[x9,#64]
    ldr w3,[x9,#68]
    ins v19.h[5],w3
    ldr x3,[x9,#72]
    ins v20.d[0],x3
    /* v127 QEMU only: load all eight native FP lanes with a quiet
     * NaN whose exponent is 0x7ff. Store96bit's real C implementation
     * uses X4 for 0x7ff0000000000000, reproducing v126's suspect
     * caller-saved register hazard during FMOVEM repeated BLRs. */
    movz x9,#0x7ff8,lsl #48
    movk x9,#1
    fmov d8,x9
    fmov d9,x9
    fmov d10,x9
    fmov d11,x9
    fmov d12,x9
    fmov d13,x9
    fmov d14,x9
    fmov d15,x9
    blr x12
    ldp d8,d9,[sp,#128]
    ldp d10,d11,[sp,#144]
    ldp d12,d13,[sp,#160]
    ldp d14,d15,[sp,#176]
    ldr x9,[sp,#104]
    stp w19,w20,[x9,#0]
    stp w21,w22,[x9,#8]
    stp w23,w24,[x9,#16]
    stp w25,w26,[x9,#24]
    stp w13,w14,[x9,#32]
    stp w15,w16,[x9,#40]
    stp w17,w27,[x9,#48]
    stp w28,w29,[x9,#56]
    str w18,[x9,#64]
    umov w3,v19.h[5]
    str w3,[x9,#68]
    umov x3,v20.d[0]
    str x3,[x9,#72]
    ldr x30,[sp,#96]
    ldp x28,x29,[sp,#80]
    ldp x26,x27,[sp,#64]
    ldp x24,x25,[sp,#48]
    ldp x22,x23,[sp,#32]
    ldp x20,x21,[sp,#16]
    ldp x18,x19,[sp,#0]
    add sp,sp,#192
    ret
.size pi5_run_kick_live,.-pi5_run_kick_live
