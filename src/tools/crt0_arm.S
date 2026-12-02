/* 标准 ARM32 Linux 用户态极简启动桩：从初始栈读取 argc/argv 并跳转至 trial_main */
.syntax unified
.arm
.global _start
.type _start, %function
_start:
    ldr r0, [sp]          /* r0 = argc */
    add r1, sp, #4        /* r1 = argv */
    bic sp, sp, #7        /* 保证 AAPCS 8 字节栈对齐 */
    bl  trial_main
    mov r7, #1            /* __NR_exit */
    svc #0
