.section .text.start,"ax"
.global _start
.type _start,%function
_start:
    bl pi5_aga_core_main
    mov x8,#93
    svc #0
1:  b 1b
.size _start,.-_start
