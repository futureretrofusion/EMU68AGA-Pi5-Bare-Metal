/* SPDX-License-Identifier: MIT
 * BE AArch64 payload entry; LE trampoline has changed SCTLR_EL1.EE with
 * MMU disabled. This initializes an independent BE stack, then calls
 * the real Emu68 translation-unit/JIT gate.
 */
.section .text.be_boot, "ax"
.align 4
.global be_payload_entry
.type be_payload_entry,%function
be_payload_entry:
    adrp x2,__be_stack_top
    add x2,x2,:lo12:__be_stack_top
    mov sp,x2
    b emu68_be_entry
.size be_payload_entry,.-be_payload_entry
