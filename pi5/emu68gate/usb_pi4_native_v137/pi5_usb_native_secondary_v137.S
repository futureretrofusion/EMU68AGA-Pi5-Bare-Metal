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
   mrs x10,CurrentEL
   cmp x10,#8
   b.eq 1f
   cmp x10,#4
   b.ne 4f
   b 2f
1:
   movz x9,#0x8000,lsl#16
   msr hcr_el2,x9
   movz x9,#0x03c5
   msr spsr_el2,x9
   adrp x9,2f
   add x9,x9,:lo12:2f
   msr elr_el2,x9
   isb
   eret
2:
   adrp x9,pi5_usb_native_stack_end_v137
   add x9,x9,:lo12:pi5_usb_native_stack_end_v137
   mov sp,x9
   bl pi5_usb_native_core1_main_v137
4:
   wfe
   b 4b
.size pi5_usb_native_core1_entry_v137,.-pi5_usb_native_core1_entry_v137
.section .bss,"aw",@nobits
.balign 4096
.global pi5_usb_native_stack_v137
pi5_usb_native_stack_v137:
.skip 8192
.global pi5_usb_native_stack_end_v137
pi5_usb_native_stack_end_v137:
