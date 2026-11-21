.section .text.boot,"ax"
.global _start
_start:
    bl pi5_layout_test_main
    mov w8,#93
    svc #0
1:  b 1b
