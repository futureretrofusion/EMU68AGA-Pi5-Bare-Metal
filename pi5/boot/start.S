.section .text.boot, "ax"
.align 4
.global _start
.type _start, %function
_start:
    /* Firmware supplies DTB pointer in x0 under the AArch64 boot protocol. */
    mov x19, x0
    mrs x1, mpidr_el1
    and x1, x1, #0xff
    cbnz x1, 2f

    /* Statically linked at 0x80000; do not assume an enabled MMU. */
    adrp x2, __stack_top
    add x2, x2, :lo12:__stack_top
    mov sp, x2
    adrp x2, __bss_start
    add x2, x2, :lo12:__bss_start
    adrp x3, __bss_end
    add x3, x3, :lo12:__bss_end
1:  cmp x2, x3
    b.hs 3f
    str xzr, [x2], #8
    b 1b
3:  mov x0, x19
    bl pi5_diag_main
2:  wfe
    b 2b
.size _start, . - _start
