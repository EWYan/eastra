/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Cortex-M boot entry (ARMv7-M / ARMv8-M Mainline)
 *
 * The Cortex-M reset hardware fetches the initial MSP and the reset
 * handler from the vector table (vector.S; placed by the board
 * linker script at the flash base, aliased at 0x0).
 *
 * Reset_Handler points VTOR at the table's link address, parks
 * PendSV/SysTick at the lowest priority, copies .data from its
 * flash load image, clears .bss and calls eas_boot() (kernel/
 * init.c), which sequences board bring-up and kernel initialization.
 *
 * On an ARMv8-M Mainline core (CONFIG_ARMV8_M) the boot path also
 * zeroes the MSPLIM/PSPLIM stack-limit registers: reset already
 * leaves them 0 (limit checks disabled), but a warm entry from a
 * bootloader that armed them must not inherit the limits -- they
 * would trip any exception return whose SP dipped below a stale
 * threshold.
 *
 * The vector table, the exception handlers (SVC / PendSV / SysTick /
 * faults) and the context-switch machinery live in vector.S.
 */

#include <generated/autoconf.h>
#include "cortexm.h"

    .syntax unified
    .thumb

    .extern _sidata
    .extern _sdata
    .extern _edata
    .extern __bss_start__
    .extern __bss_end__
    .extern eas_boot

/* ---------------- reset ---------------------------------------- */

    .section .text.boot
    .global Reset_Handler
    .type Reset_Handler, %function
    .thumb_func
Reset_Handler:
    /* Point VTOR at the table's link address; some cores (and
     * gdb loads) reset with a stale VTOR even with the alias. */
    ldr r0, =g_vector_table
    ldr r1, =CORTEXM_SCB_VTOR
    str r0, [r1]

    /* PendSV and SysTick at the lowest priority so PendSV can never
     * preempt another handler -- it must tail-chain on exception
     * return to thread mode (SHPR3 byte 2 = PendSV, byte 3 = SysTick). */
    ldr r1, =CORTEXM_SCB_SHPR3
    ldr r0, [r1]
    ldr r2, =0xFFFF0000
    orrs r0, r0, r2
    str r0, [r1]

    /* Clear DIV_0_TRP in CCR.  QEMU's Cortex-M4 resets this bit
     * set, and libgcc's __udivmoddi4 uses the hardware udiv
     * instruction with intermediate zero quotients as part of its
     * long-division algorithm, which would fault if the trap were
     * left enabled. */
    ldr r1, =CORTEXM_SCB_CCR
    ldr r0, [r1]
    bic r0, r0, #CORTEXM_CCR_DIV_0_TRP
    str r0, [r1]

#ifdef CONFIG_ARMV8_M
    /* ARMv8-M Mainline: disarm the stack-limit checking.  Reset
     * leaves MSPLIM/PSPLIM at 0 (checks disabled); a warm entry
     * from a bootloader that armed them would fault every exception
     * return whose SP dipped below the stale threshold.  (These are
     * MRS/MSR special registers, not memory-mapped.) */
    movs r0, #0
    msr msplim, r0
    msr psplim, r0
#endif

    /* Copy .data from its load image in flash to RAM. */
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:
    cmp r1, r2
    bcs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b
2:
    /* Clear .bss. */
    ldr r0, =__bss_start__
    ldr r1, =__bss_end__
3:
    cmp r0, r1
    bcs 4f
    movs r3, #0
    str r3, [r0], #4
    b 3b
4:
    bl eas_boot

    /* eas_boot() -> eas_kernel_start() never returns. */
5:
    wfi
    b 5b
    .size Reset_Handler, . - Reset_Handler

    .section .note.GNU-stack, "", %progbits
