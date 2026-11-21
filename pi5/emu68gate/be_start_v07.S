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
    b emu68_be_entry
.size be_payload_entry,.-be_payload_entry
