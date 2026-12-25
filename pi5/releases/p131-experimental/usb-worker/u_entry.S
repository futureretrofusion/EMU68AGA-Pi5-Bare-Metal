/* SPDX-License-Identifier: MIT
 * Pi5 A76 core1 LE USB worker. ARM PSCI 0xC4000003 enters here.
 * Standalone stack; BE guest core0 stack and VBAR never disturbed.
 */
.section .text,"ax"
.align 4
.global pi5_usb_native_core1_entry_v137
.type pi5_usb_native_core1_entry_v137,%function
pi5_usb_native_core1_entry_v137:
   msr daifset,#0xf
   /* P32: PSCI_CPU_ON may inherit the big-endian parent's data mode.
    * This payload is linked LITTLE endian. AArch64 instruction fetch is
    * invariant, but FDT/RP1 xHCI C structures and DMA register values
    * MUST run with SCTLR_EL1.EE/E0E and SCTLR_EL2.EE cleared. */
   mrs x10,CurrentEL
   cmp x10,#8
   b.eq 1f
   cmp x10,#4
   b.ne 4f
   b 2f
1:
   mrs x9,sctlr_el2
   bic x9,x9,#0x02000000
   msr sctlr_el2,x9
   isb
   movz x9,#0x8000,lsl#16
   msr hcr_el2,x9
   /* Permit EL1 physical counter/timer access if entered through EL2.
    * USB host itself uses CNTVCT, as the already proven worker does. */
   mrs x9,cnthctl_el2
   orr x9,x9,#3
   msr cnthctl_el2,x9
   /* Catch any EL2 synchronous trap instead of losing the worker. */
   adrp x9,pi5_usb_v147_el2_vectors
   add x9,x9,:lo12:pi5_usb_v147_el2_vectors
   msr vbar_el2,x9
   isb
   movz x9,#0x03c5
   msr spsr_el2,x9
   adrp x9,2f
   add x9,x9,:lo12:2f
   msr elr_el2,x9
   isb
   eret
2:
   /* EL1 data accesses must be LE before loading LE C globals. */
   mrs x9,sctlr_el1
   bic x9,x9,#0x03000000
   msr sctlr_el1,x9
   isb
   adrp x9,pi5_usb_native_stack_end_v137
   add x9,x9,:lo12:pi5_usb_native_stack_end_v137
   mov sp,x9
   adrp x9,pi5_usb_v139_vectors
   add x9,x9,:lo12:pi5_usb_v139_vectors
   msr vbar_el1,x9
   isb
   bl frf_usb_core1_entry_main
4:
   wfe
   b 4b
.size pi5_usb_native_core1_entry_v137,.-pi5_usb_native_core1_entry_v137
.section .bss,"aw",@nobits
.balign 4096
.global pi5_usb_native_stack_v137
pi5_usb_native_stack_v137:
.skip 65536
.global pi5_usb_native_stack_end_v137
pi5_usb_native_stack_end_v137:

/* Each architectural vector slot is exactly 0x80 bytes; all exceptions
 * record ESR/ELR/FAR in a dedicated non-cacheable mailbox, then park.
 * No core1 framebuffer writes or risky logging calls from the handler.
 */
.section .text,"ax"
.balign 2048
.global pi5_usb_v139_vectors
pi5_usb_v139_vectors:
.rept 16
    b pi5_usb_v139_fault
    .space 124
.endr
pi5_usb_v139_fault:
    movz x10,#0x0260,lsl#16
    mov w11,#0xf0
    strb w11,[x10,#13]
    strb w11,[x10,#9]
    mrs x11,esr_el1
    str x11,[x10,#24]
    mrs x11,elr_el1
    str x11,[x10,#32]
    mrs x11,far_el1
    str x11,[x10,#40]
    dsb sy
5:  wfe
    b 5b

.balign 2048
pi5_usb_v147_el2_vectors:
.rept 16
    b pi5_usb_v147_el2_fault
    .space 124
.endr
pi5_usb_v147_el2_fault:
    movz x10,#0x0260,lsl#16
    mov w11,#0xf2
    strb w11,[x10,#13]
    strb w11,[x10,#9]
    mrs x11,esr_el2
    str x11,[x10,#24]
    mrs x11,elr_el2
    str x11,[x10,#32]
    mrs x11,far_el2
    str x11,[x10,#40]
    dsb sy
6:  wfe
    b 6b
