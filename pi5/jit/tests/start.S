.section .text.start, "ax"
.global _start
.type _start, %function
_start:
    bl pi5_jit_test_main
    mov x8, #93             // Linux AArch64 exit
    svc #0
1:  b 1b
.size _start, . - _start
