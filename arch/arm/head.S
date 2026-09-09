/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M boot entry and exception asm
 *
 * The Cortex-M reset hardware fetches the initial MSP and the reset
 * handler from the vector table (vector.S; placed by the board
 * linker script at the flash base, aliased at 0x0).  All handlers
 * run on the MSP (the boot/ISR stack); threads run on the PSP.
 *
 * Context switching follows the canonical Cortex-M scheme: the C
 * side (trap.c) never touches the switch directly, it only sets
 * g_switch_target.  The SVC / IRQ / SysTick exits all check that
 * variable and pend PendSV; PendSV, at the lowest priority, runs
 * once the handler chain unwinds to thread mode and performs the
 * actual save/switch/restore:
 *
 *   - save r4-r11 of the current thread onto its PSP (skipped on
 *     the very first switch, where g_current_thread is NULL and the
 *     MSP is re-sealed to the ISR stack top, discarding the boot
 *     frames)
 *   - g_current_thread = g_switch_target; g_switch_target = NULL
 *   - load r4-r11 and the PSP of the target, return with
 *     EXC_RETURN = 0xFFFFFFFD (thread mode, PSP, basic frame)
 *
 * The hardware-pushed frame (r0-r3, r12, lr, return pc, xpsr) is
 * restored by the exception-return sequence itself.
 *
 * Syscalls ride SVC with the number in r3 and the argument in r0
 * (stubs in syscall.c); the hardware already stacks the return pc
 * past the 16-bit "svc #0" instruction, so no mepc-style fixup is
 * needed (unlike RISC-V).
 */

#include "armv7m.h"

    .syntax unified
    .thumb

    .extern _sidata
    .extern _sdata
    .extern _edata
    .extern __bss_start__
    .extern __bss_end__
    .extern __isr_stack_top__
    .extern g_current_thread
    .extern g_switch_target
    .extern eas_boot
    .extern armv7m_svc_dispatch
    .extern armv7m_systick_dispatch
    .extern armv7m_fault

/* ---------------- reset ---------------------------------------- */

    .section .text.boot
    .global Reset_Handler
    .type Reset_Handler, %function
    .thumb_func
Reset_Handler:
    /* Point VTOR at the table's link address; some cores (and
     * gdb loads) reset with a stale VTOR even with the alias. */
    ldr r0, =g_vector_table
    ldr r1, =ARMV7M_SCB_VTOR
    str r0, [r1]

    /* PendSV and SysTick at the lowest priority so PendSV can never
     * preempt another handler -- it must tail-chain on exception
     * return to thread mode (SHPR3 byte 2 = PendSV, byte 3 = SysTick). */
    ldr r1, =ARMV7M_SCB_SHPR3
    ldr r0, [r1]
    ldr r2, =0xFFFF0000
    orrs r0, r0, r2
    str r0, [r1]

    /* Clear DIV_0_TRP in CCR.  QEMU's Cortex-M4 resets this bit
     * set, and libgcc's __udivmoddi4 uses the hardware udiv
     * instruction with intermediate zero quotients as part of its
     * long-division algorithm, which would fault if the trap were
     * left enabled. */
    ldr r1, =ARMV7M_SCB_CCR
    ldr r0, [r1]
    bic r0, r0, #ARMV7M_CCR_DIV_0_TRP
    str r0, [r1]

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

/* ---------------- SVC / syscall --------------------------------- */

    .section .text
    .global SVC_Handler
    .type SVC_Handler, %function
    .thumb_func
SVC_Handler:
    /* Locate the stacked frame: bit 2 of EXC_RETURN selects
     * PSP (thread) vs MSP (the boot thread before the first
     * switch). */
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    push {lr}
    bl armv7m_svc_dispatch
    b armv7m_exit_tail

/* ---------------- PendSV / context switch ----------------------- */

    .global PendSV_Handler
    .type PendSV_Handler, %function
    .thumb_func
PendSV_Handler:
    mrs r0, psp
    ldr r1, =g_current_thread
    ldr r2, [r1]
    cbz r2, 2f

    /* Save the current thread's callee-saved registers below the
     * hardware frame, publish the new sp. */
    stmdb r0!, {r4-r11}
    str r0, [r2]
    b 3f

2:
    /* First switch: nothing to save.  Seal the MSP back to the ISR
     * stack top, discarding the boot frames so handlers get the
     * full stack depth. */
    ldr r0, =__isr_stack_top__
    msr msp, r0

3:
    /* g_current_thread = g_switch_target; g_switch_target = NULL.
     * PendSV only ever runs with a target pending. */
    ldr r3, =g_switch_target
    ldr r2, [r3]
    movs r1, #0
    str r1, [r3]
    ldr r1, =g_current_thread
    str r2, [r1]

    /* Load the target thread. */
    ldr r0, [r2]
    ldmia r0!, {r4-r11}
    msr psp, r0

    /* Always resume thread mode on the PSP with a basic frame. */
    ldr lr, =ARMV7M_EXC_RETURN_THREAD_PSP
    bx lr
    .size PendSV_Handler, . - PendSV_Handler

/* ---------------- SysTick --------------------------------------- */

    .global SysTick_Handler
    .type SysTick_Handler, %function
    .thumb_func
SysTick_Handler:
    push {lr}
    bl armv7m_systick_dispatch
    b armv7m_exit_tail

/* ---------------- shared exception exit ------------------------- */

/**
 * Common tail after a handler's C body: pend PendSV when the C side
 * asked for a switch (g_switch_target != NULL), then exception-
 * return.  Entered with the pushed lr on the stack.
 *
 * When a switch is pending, PendSV (lowest priority) must be able to
 * run on exception return.  If the thread had locked interrupts
 * (PRIMASK=1) before the syscall -- e.g. eas_thread_sleep() calls
 * arch_irq_lock() then svc -- PendSV would be blocked indefinitely,
 * so the switch never happens and the stale g_switch_target causes a
 * fault.  Clearing PRIMASK here lets the hardware tail-chain from
 * SVC/SysTick/IRQ exit into PendSV, performing the actual register
 * save/restore.  The next thread resumes with its own PRIMASK state
 * (initial xPSR has it 0; eas_thread_sleep's arch_irq_restore() runs
 * after the thread is resumed next time).
 */
    .thumb_func
    .global armv7m_exit_tail
armv7m_exit_tail:
    ldr r1, =g_switch_target
    ldr r1, [r1]
    cbz r1, 1f
    ldr r2, =ARMV7M_SCB_ICSR
    ldr r3, =ARMV7M_ICSR_PENDSVSET
    str r3, [r2]
    cpsie i
1:
    pop {pc}

/* ---------------- passive & fault handlers ---------------------- */

    .weak NMI_Handler
    .type NMI_Handler, %function
    .thumb_func
NMI_Handler:
    b .

    .weak DebugMon_Handler
    .type DebugMon_Handler, %function
    .thumb_func
DebugMon_Handler:
    bx lr

/**
 * All fault classes funnel here: locate the stacked frame (PSP for
 * thread context, MSP for faults inside handlers/boot), pass it and
 * the EXC_RETURN to the C printer, which never returns.
 */
    .global armv7m_fault_asm
    .type armv7m_fault_asm, %function
    .thumb_func
armv7m_fault_asm:
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    mov r1, lr
    b armv7m_fault

    .section .note.GNU-stack, "", %progbits
