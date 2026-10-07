/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Cortex-M vector table, exception handlers and context switch
 *        (ARMv7-M / ARMv8-M Mainline)
 *
 * The Cortex-M reset hardware fetches the initial MSP and the reset
 * handler from this table (placed by the board linker script at the
 * flash base, aliased at 0x0); Reset_Handler (head.S) then points
 * VTOR at its link address.  All handlers run on the MSP (the
 * boot/ISR stack); threads run on the PSP.
 *
 * On an ARMv8-M Mainline core (CONFIG_ARMV8_M) vector slot 7 carries
 * the SecureFault exception instead of a reserved entry; it funnels
 * into the shared fault path like the other synchronous faults.
 * (TrustZone itself is not modeled -- the kernel runs secure-only.)
 *
 * Entries 16.. carry the NVIC external interrupts, one stub per line
 * in .text (vector entries must be addresses, never inline code):
 * each stub loads its 0-based line number into r0 and funnels into
 * cortexm_irq_common, which calls the C dispatcher (trap.c) and
 * rejoins the shared exception exit tail.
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
 *
 * The arch maps the kernel IRQ space as:
 *
 *   1                   SysTick (exception 15)
 *   2..15               reserved
 *   16..16+NR_IRQS-17   NVIC external IRQ 0.. (vector number - 16;
 *                       DT 'interrupts' cells carry this 0-based number)
 */

#include <generated/autoconf.h>
#include "cortexm.h"

    .syntax unified
    .thumb

    .extern __isr_stack_top__
    .extern g_current_thread
    .extern g_switch_target
    .extern cortexm_svc_dispatch
    .extern cortexm_irq_dispatch
    .extern cortexm_systick_dispatch
    .extern cortexm_fault

/* ---------------- vector table -------------------------------- */

    .section .isr_vector, "a", %progbits
    .global g_vector_table
    .type g_vector_table, %object
g_vector_table:
    .word __isr_stack_top__
    .word Reset_Handler              /*  1 reset                  */
    .word NMI_Handler                /*  2 NMI                    */
    .word cortexm_fault_asm           /*  3 hard fault             */
    .word cortexm_fault_asm           /*  4 memmanage              */
    .word cortexm_fault_asm           /*  5 bus fault              */
    .word cortexm_fault_asm           /*  6 usage fault            */
#ifdef CONFIG_ARMV8_M
    .word cortexm_fault_asm           /*  7 secure fault (v8-M)    */
#else
    .word 0                          /*  7                        */
#endif
    .word 0                          /*  8                        */
    .word 0                          /*  9                        */
    .word 0                          /* 10                        */
    .word SVC_Handler                /* 11 svcall                 */
    .word DebugMon_Handler           /* 12 debug monitor          */
    .word 0                          /* 13                        */
    .word PendSV_Handler             /* 14 pendSV                 */
    .word SysTick_Handler            /* 15 sysTick                */

    /* 16..: NVIC external interrupts; each entry points at the
     * matching stub below in .text. */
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
    IRQ_VEC 27
    IRQ_VEC 28
    IRQ_VEC 29
    IRQ_VEC 30
    IRQ_VEC 31
    IRQ_VEC 32
    IRQ_VEC 33
    IRQ_VEC 34
    IRQ_VEC 35
    IRQ_VEC 36
    IRQ_VEC 37                     /* 37 = USART1 (STM32L4) */
    IRQ_VEC 38                     /* 38 = USART2 (STM32L4) */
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

/* ---------------- external interrupt stubs ----------------------- */

    .section .text

    /* One stub per NVIC external line, referenced from the vector
     * table words: load the 0-based number into r0 and funnel into
     * the common entry. */
    .macro IRQ_STUB n
    .thumb_func
irq_\n:
    movs r0, #\n
    b cortexm_irq_common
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
cortexm_irq_common:
    push {lr}
    bl cortexm_irq_dispatch
    b cortexm_exit_tail

/* ---------------- SVC / syscall --------------------------------- */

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
    bl cortexm_svc_dispatch
    b cortexm_exit_tail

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
    /* Consume the switch request.  A PendSV can also fire with
     * g_switch_target == NULL: ICSR PENDSVSET is level-latched
     * between the write in cortexm_exit_tail and the actual entry,
     * so a second request can already be pending again after the
     * first one consumed the target (e.g. back-to-back SysTicks).
     * Running the switch with a NULL target would dereference it
     * and corrupt the boot stack -- so just return. */
    ldr r3, =g_switch_target
    ldr r2, [r3]
    cbz r2, 4f
    movs r1, #0
    str r1, [r3]
    ldr r1, =g_current_thread
    str r2, [r1]

    /* Load the target thread. */
    ldr r0, [r2]
    ldmia r0!, {r4-r11}
    msr psp, r0

    /* Always resume thread mode on the PSP with a basic frame. */
    ldr lr, =CORTEXM_EXC_RETURN_THREAD_PSP
    bx lr

4:
    /* Spurious wake: nothing to switch to.  Return to whatever
     * context PendSV interrupted. */
    bx lr
    .size PendSV_Handler, . - PendSV_Handler

/* ---------------- SysTick --------------------------------------- */

    .global SysTick_Handler
    .type SysTick_Handler, %function
    .thumb_func
SysTick_Handler:
    push {lr}
    bl cortexm_systick_dispatch
    b cortexm_exit_tail

/* ---------------- shared exception exit ------------------------- */

/**
 * Common tail after a handler's C body: pend PendSV when the C side
 * asked for a switch (g_switch_target != NULL), then exception-
 * return.
 *
 * When a switch is pending, PendSV (lowest priority) must be able to
 * run on exception return.  If the thread had locked interrupts
 * before the syscall -- e.g. eas_thread_sleep() locks then yields --
 * PendSV would be blocked indefinitely, so the switch never happens
 * and the stale g_switch_target causes a fault.  Clearing both mask
 * registers here lets the hardware tail-chain from SVC/SysTick/IRQ
 * exit into PendSV, performing the actual register save/restore:
 * PRIMASK covers the hard arch_irq_lock() path, BASEPRI the
 * arch_kernel_irq_lock() kernel sections (PendSV at 0xFF sits below
 * the kernel threshold; SVC itself, at priority 0, was never
 * masked).  The next thread resumes with both masks clear
 * (eas_thread_sleep's arch_kernel_irq_restore() runs after the
 * thread is resumed next time).
 */
    .thumb_func
cortexm_exit_tail:
    ldr r1, =g_switch_target
    ldr r1, [r1]
    cbz r1, 1f
    ldr r2, =CORTEXM_SCB_ICSR
    ldr r3, =CORTEXM_ICSR_PENDSVSET
    str r3, [r2]
    movs r0, #0
    cpsie i
    msr basepri, r0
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
    .global cortexm_fault_asm
    .type cortexm_fault_asm, %function
    .thumb_func
cortexm_fault_asm:
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    mov r1, lr
    b cortexm_fault

    .section .note.GNU-stack, "", %progbits
