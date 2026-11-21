.section .text.boot, "ax"
.align 4
.global _start
.type _start,%function
_start:
    /* No IRQ/FIQ/SError may arrive before our exception vector is ready. */
    msr daifset, #0xf
    /* Firmware passes DTB in x0. This image is linked AND configured at 0x80000. */
    mov x19,x0
    mrs x1,mpidr_el1
    and x1,x1,#0xff
    cbnz x1,2f
    adrp x2,__stack_top
    add x2,x2,:lo12:__stack_top
    mov sp,x2
    adrp x2,__bss_start
    add x2,x2,:lo12:__bss_start
    adrp x3,__bss_end
    add x3,x3,:lo12:__bss_end
1:  cmp x2,x3
    b.hs 3f
    str xzr,[x2],#8
    b 1b
3:  mov x0,x19
    bl pi5_hw_main
2:  wfe
    b 2b
.size _start,.-_start

/* Do not change exception level if already at EL1. No EL3 path.
 * On EL2 set EL1h stack and mask async exceptions, preserve x19 etc.
 */
.global pi5_hw_enter_el1
.type pi5_hw_enter_el1,%function
pi5_hw_enter_el1:
    mrs x0,CurrentEL
    cmp x0,#4
    b.eq 1f
    cmp x0,#8
    b.ne 2f
    mov x2,sp
    msr sp_el1,x2
    mov x2,#0x3c5
    msr spsr_el2,x2
    mov x2,#1
    lsl x2,x2,#31
    msr hcr_el2,x2
    adr x2,1f
    msr elr_el2,x2
    isb
    eret
1:  adrp x0,pi5_hw_vectors
    add x0,x0,:lo12:pi5_hw_vectors
    msr vbar_el1,x0
    isb
    mov w0,#0
    ret
2:  mov w0,#-1
    ret
.size pi5_hw_enter_el1,.-pi5_hw_enter_el1

/* Trusted EL1-only code called after UART preflight and table validation. */
.global pi5_hw_mmu_enable
.type pi5_hw_mmu_enable,%function
pi5_hw_mmu_enable:
    dsb sy
    msr mair_el1,x1
    msr tcr_el1,x2
    msr ttbr0_el1,x0
    isb
    tlbi vmalle1
    dsb ish
    isb
    /* Explicit LE EL1 baseline. Do not retain unknown firmware SCTLR bits:
     * RES1 0x30d00800, WXN (bit19), I (12), C (2), M (0).
     * Final SCTLR_EL1 = 0x30d81805.
     */
    movz x9,#0x1805
    movk x9,#0x30d8,lsl #16
    msr sctlr_el1,x9
    isb
    ret
.size pi5_hw_mmu_enable,.-pi5_hw_mmu_enable

.global pi5_hw_read_currentel
pi5_hw_read_currentel:
    mrs x0,CurrentEL
    ret
.global pi5_hw_read_sctlr
pi5_hw_read_sctlr:
    mrs x0,sctlr_el1
    ret
.global pi5_hw_read_parange
pi5_hw_read_parange:
    mrs x0,id_aa64mmfr0_el1
    and x0,x0,#0xf
    ret

/* An EL1 abort prints its syndrome over the dedicated UART, then parks. */
.section .vectors, "ax"
.balign 2048
.global pi5_hw_vectors
pi5_hw_vectors:
.rept 16
    b pi5_hw_vector_fault
    .balign 128
.endr
.section .text, "ax"
pi5_hw_vector_fault:
    mrs x0,esr_el1
    mrs x1,far_el1
    mrs x2,elr_el1
    mrs x3,spsr_el1
    bl pi5_hw_exception_report
1:  wfe
    b 1b

