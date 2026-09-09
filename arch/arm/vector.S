/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M vector table and external interrupt entry
 *
 * The Cortex-M reset hardware fetches the initial MSP and the reset
 * handler from this table (placed by the board linker script at the
 * flash base, aliased at 0x0); Reset_Handler then points VTOR at its
 * link address.  Entries 16.. carry the NVIC external interrupts,
 * one stub per line in .text (vector entries must be addresses,
 * never inline code): each stub loads its 0-based line number into
 * r0 and funnels into armv7m_irq_common, which calls the C
 * dispatcher (trap.c) and rejoins the shared exception exit tail
 * (head.S).
 *
 * The arch maps the kernel IRQ space as:
 *
 *   1                   SysTick (exception 15)
 *   2..15               reserved
 *   16..16+NR_IRQS-17   NVIC external IRQ 0.. (vector number - 16;
 *                       DT 'interrupts' cells carry this 0-based number)
 */

#include "armv7m.h"

    .syntax unified
    .thumb

    .extern __isr_stack_top__
    .extern armv7m_irq_dispatch
    .extern armv7m_exit_tail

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
    b armv7m_exit_tail

    .section .note.GNU-stack, "", %progbits
