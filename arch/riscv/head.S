/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief RISC-V M-mode boot entry
 *
 * Entered in M-mode with a0=mhartid, a1=fdt at the board's load
 * address (linked first via the .text.boot section).  Only hart 0
 * boots; any other hart parks.  Sets up gp, the trap vector, the boot
 * stack, clears BSS, then calls the board-supplied eas_board_init()
 * followed by eas_board_main().
 */

#include <riscv_encoding.h>

    .section .text.boot
    .global _boot
    .type   _boot, @function

    .extern __global_pointer$
    .extern __bss_start__
    .extern __bss_end__
    .extern __isr_stack_top__
    .extern g_trap_vector
    .extern eas_board_init
    .extern eas_board_main

_boot:
.option push
.option norelax
    /* Disable all interrupts until the kernel is ready. */
    csrw    mie, zero
    csrw    mip, zero

    /* Only hart 0 boots; park any others. */
    csrr    t0, mhartid
    bnez    t0, park

    /* Clear MIE; the scheduler re-enables it on the first context
     * switch (arch_syscall_start -> trap -> mret with MPIE set). */
    li      t1, 8
    csrc    mstatus, t1

    /* Global pointer (relaxation off so gp is set literally). */
    la      gp, __global_pointer$
.option pop

    /* Trap vector. */
    la      t0, g_trap_vector
    csrw    mtvec, t0

    /* Boot / ISR stack. */
    la      sp, __isr_stack_top__

    /* Clear BSS. */
    la      t0, __bss_start__
    la      t1, __bss_end__
1:
    bgeu    t0, t1, 2f
    REG_S   zero, 0(t0)
    addi    t0, t0, SZREG
    j       1b
2:

    call    eas_board_init
    call    eas_board_main

park:
    wfi
    j       park
    .size   _boot, .-_boot

    .section .note.GNU-stack,"",@progbits
