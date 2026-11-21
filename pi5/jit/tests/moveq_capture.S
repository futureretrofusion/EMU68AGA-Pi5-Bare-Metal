.section .text
.global pi5_run_moveq_d0
.type pi5_run_moveq_d0, %function
pi5_run_moveq_d0:
    stp x19, x30, [sp, #-16]!
    blr x0
    mov w0, w19
    ldp x19, x30, [sp], #16
    ret
.size pi5_run_moveq_d0, . - pi5_run_moveq_d0
