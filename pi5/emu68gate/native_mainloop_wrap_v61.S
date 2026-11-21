/* Preserve the AAPCS64 host caller across Emu68's fixed-register
 * native execution engine. No C calls may access guest-fixed GPRs
 * while MainLoop runs. This wrapper is only for a bounded exit test;
 * production MainLoop is intended to run continuously on a dedicated core.
 */
.section .text
.align 4
.global pi5_run_native_mainloop
.type pi5_run_native_mainloop,%function
pi5_run_native_mainloop:
    sub sp,sp,#256
    stp x18,x19,[sp,#0]
    stp x20,x21,[sp,#16]
    stp x22,x23,[sp,#32]
    stp x24,x25,[sp,#48]
    stp x26,x27,[sp,#64]
    stp x28,x29,[sp,#80]
    str x30,[sp,#96]
    stp q19,q20,[sp,#112]
    stp q21,q22,[sp,#144]
    stp q23,q24,[sp,#176]
    stp q25,q26,[sp,#208]
    /* Original Emu68 MainLoop retrieves CTX_POINTER_ASM before its own
     * LoadContext. Initialize that fixed register *inside* the wrapper
     * after preserving the host AAPCS64 state.
     */
    adrp x0,__m68k_state
    add x0,x0,:lo12:__m68k_state
    ldr x0,[x0]
    bl M68K_LoadContext
    bl MainLoop
    ldp q19,q20,[sp,#112]
    ldp q21,q22,[sp,#144]
    ldp q23,q24,[sp,#176]
    ldp q25,q26,[sp,#208]
    ldr x30,[sp,#96]
    ldp x28,x29,[sp,#80]
    ldp x26,x27,[sp,#64]
    ldp x24,x25,[sp,#48]
    ldp x22,x23,[sp,#32]
    ldp x20,x21,[sp,#16]
    ldp x18,x19,[sp,#0]
    add sp,sp,#256
    ret
.size pi5_run_native_mainloop,.-pi5_run_native_mainloop
