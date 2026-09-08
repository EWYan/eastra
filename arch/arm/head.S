/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M boot entry, vector table and exception asm
 *
 * The Cortex-M reset hardware fetches the initial MSP and the reset
 * handler from the vector table (placed by the board linker script
 * at the flash base, aliased at 0x0).  All handlers run on the MSP
 * (the boot/ISR stack); threads run on the PSP.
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
 * Syscalls ride SVC with the number in r3 and the argument in r0;
 * the hardware already stacks the return pc past the 16-bit "svc #0"
 * instruction, so no mepc-style fixup is needed (unlike RISC-V).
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
    .extern armv7m_irq_dispatch
    .extern armv7m_systick_dispatch
    .extern armv7m_fault

/* ---------------- vector table -------------------------------- */

    .section .isr_vector, "a", %progbits
    .global g_vector_table
    .type g_vector_table, %object
g_vector_table:
    .word __isr_stack_top__
    .word Reset_Handler              /*  1 reset                  */
    .word NMI_Handler                /*  2 NMI                    */
    .word armv7m_fault_asm           /*  3 hard fault             */
    .word armv7m_fault_asm           /*  4 memmanage              */
    .word armv7m_fault_asm           /*  5 bus fault              */
    .word armv7m_fault_asm           /*  6 usage fault            */
    .word 0                          /*  7                        */
    .word 0                          /*  8                        */
    .word 0                          /*  9                        */
    .word 0                          /* 10                        */
    .word SVC_Handler                /* 11 svcall                 */
    .word DebugMon_Handler           /* 12 debug monitor          */
    .word 0                          /* 13                        */
    .word PendSV_Handler             /* 14 pendSV                 */
    .word SysTick_Handler            /* 15 sysTick                */

    /* 16..: NVIC external interrupts; each entry points at the
     * matching stub in .text (vector entries must be addresses),
     * which loads its 0-based number into r0 and funnels into the
     * common entry. */
    .macro IRQ_VEC n
    .word irq_\n
    .endm

    IRQ_VEC 0
    IRQ_VEC 1
    IRQ_VEC 2
    IRQ_VEC 3
    IRQ_VEC 4
    IRQ_VEC 5
    IRQ_VEC 6
    IRQ_VEC 7
    IRQ_VEC 8
    IRQ_VEC 9
    IRQ_VEC 10
    IRQ_VEC 11
    IRQ_VEC 12
    IRQ_VEC 13
    IRQ_VEC 14
    IRQ_VEC 15
    IRQ_VEC 16
    IRQ_VEC 17
    IRQ_VEC 18
    IRQ_VEC 19
    IRQ_VEC 20
    IRQ_VEC 21
    IRQ_VEC 22
    IRQ_VEC 23
    IRQ_VEC 24
    IRQ_VEC 25
    IRQ_VEC 26
    IRQ_VEC 37                     /* 37 = USART1 (STM32L4) */
    IRQ_VEC 38                     /* 38 = USART2 (STM32L4) */
    IRQ_VEC 29
    IRQ_VEC 30
    IRQ_VEC 31
    IRQ_VEC 32
    IRQ_VEC 33
    IRQ_VEC 34
    IRQ_VEC 35
    IRQ_VEC 36
    IRQ_VEC 37
    IRQ_VEC 38
    IRQ_VEC 39
    IRQ_VEC 40
    IRQ_VEC 41
    IRQ_VEC 42
    IRQ_VEC 43
    IRQ_VEC 44
    IRQ_VEC 45
    IRQ_VEC 46
    IRQ_VEC 47
    IRQ_VEC 48
    IRQ_VEC 49
    IRQ_VEC 50
    IRQ_VEC 51
    IRQ_VEC 52
    IRQ_VEC 53
    IRQ_VEC 54
    IRQ_VEC 55
    IRQ_VEC 56
    IRQ_VEC 57
    IRQ_VEC 58
    IRQ_VEC 59
    IRQ_VEC 60
    IRQ_VEC 61
    IRQ_VEC 62
    IRQ_VEC 63
    IRQ_VEC 64
    IRQ_VEC 65
    IRQ_VEC 66
    IRQ_VEC 67
    IRQ_VEC 68
    IRQ_VEC 69
    IRQ_VEC 70
    IRQ_VEC 71
    IRQ_VEC 72
    IRQ_VEC 73
    IRQ_VEC 74
    IRQ_VEC 75
    IRQ_VEC 76
    IRQ_VEC 77
    IRQ_VEC 78
    IRQ_VEC 79
    IRQ_VEC 80
    IRQ_VEC 81
    .size g_vector_table, . - g_vector_table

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

/* ---------------- external interrupts --------------------------- */

    /* One stub per NVIC external line, referenced from the vector
     * table words: load the 0-based number into r0 and funnel into
     * the common entry. */
    .macro IRQ_STUB n
    .thumb_func
irq_\n:
    movs r0, #\n
    b armv7m_irq_common
    .endm

    IRQ_STUB 0
    IRQ_STUB 1
    IRQ_STUB 2
    IRQ_STUB 3
    IRQ_STUB 4
    IRQ_STUB 5
    IRQ_STUB 6
    IRQ_STUB 7
    IRQ_STUB 8
    IRQ_STUB 9
    IRQ_STUB 10
    IRQ_STUB 11
    IRQ_STUB 12
    IRQ_STUB 13
    IRQ_STUB 14
    IRQ_STUB 15
    IRQ_STUB 16
    IRQ_STUB 17
    IRQ_STUB 18
    IRQ_STUB 19
    IRQ_STUB 20
    IRQ_STUB 21
    IRQ_STUB 22
    IRQ_STUB 23
    IRQ_STUB 24
    IRQ_STUB 25
    IRQ_STUB 26
    IRQ_STUB 27
    IRQ_STUB 28
    IRQ_STUB 29
    IRQ_STUB 30
    IRQ_STUB 31
    IRQ_STUB 32
    IRQ_STUB 33
    IRQ_STUB 34
    IRQ_STUB 35
    IRQ_STUB 36
    IRQ_STUB 37
    IRQ_STUB 38
    IRQ_STUB 39
    IRQ_STUB 40
    IRQ_STUB 41
    IRQ_STUB 42
    IRQ_STUB 43
    IRQ_STUB 44
    IRQ_STUB 45
    IRQ_STUB 46
    IRQ_STUB 47
    IRQ_STUB 48
    IRQ_STUB 49
    IRQ_STUB 50
    IRQ_STUB 51
    IRQ_STUB 52
    IRQ_STUB 53
    IRQ_STUB 54
    IRQ_STUB 55
    IRQ_STUB 56
    IRQ_STUB 57
    IRQ_STUB 58
    IRQ_STUB 59
    IRQ_STUB 60
    IRQ_STUB 61
    IRQ_STUB 62
    IRQ_STUB 63
    IRQ_STUB 64
    IRQ_STUB 65
    IRQ_STUB 66
    IRQ_STUB 67
    IRQ_STUB 68
    IRQ_STUB 69
    IRQ_STUB 70
    IRQ_STUB 71
    IRQ_STUB 72
    IRQ_STUB 73
    IRQ_STUB 74
    IRQ_STUB 75
    IRQ_STUB 76
    IRQ_STUB 77
    IRQ_STUB 78
    IRQ_STUB 79
    IRQ_STUB 80
    IRQ_STUB 81

    .thumb_func
armv7m_irq_common:
    push {lr}
    bl armv7m_irq_dispatch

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

/* ---------------- syscall stubs ---------------------------------- */

/** Syscall number in r3, argument in r0 (see trap.c). */
    .global arch_syscall_yield
    .type arch_syscall_yield, %function
    .thumb_func
arch_syscall_yield:
    movs r3, #1
    cpsie i
    svc #0
    bx lr
    .size arch_syscall_yield, . - arch_syscall_yield

    .global arch_syscall_start
    .type arch_syscall_start, %function
    .thumb_func
arch_syscall_start:
    movs r3, #2
    svc #0
    bx lr
    .size arch_syscall_start, . - arch_syscall_start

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
