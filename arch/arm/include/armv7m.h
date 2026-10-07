/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Cortex-M core peripherals (NVIC / SCB / SysTick)
 *
 * Register map of the SCS (System Control Space) that every
 * Cortex-M3/4/7 implements -- and every ARMv8-M Mainline core
 * (Cortex-M33, see armv8m.h for the v8-M-only registers) reuses
 * unchanged.  Usable from assembly (plain numeric defines) and from
 * C (inline accessors).
 *
 * The arch maps the kernel IRQ space as:
 *
 *   1                   SysTick (exception 15)
 *   2..15               reserved
 *   16..16+NR_IRQS-17   NVIC external IRQ 0.. (vector number - 16;
 *                       DT 'interrupts' cells carry this 0-based number)
 */

#ifndef EAS_ARCH_ARM_ARMV7M_H
#define EAS_ARCH_ARM_ARMV7M_H

#define ARMV7M_SCS_BASE 0xE000E000u

/* ---- SysTick -------------------------------------------------- */

#define ARMV7M_SYST_CSR 0xE000E010u /* control & status           */
#define ARMV7M_SYST_RVR 0xE000E014u /* reload value               */
#define ARMV7M_SYST_CVR 0xE000E018u /* current value              */

#define ARMV7M_SYST_CSR_ENABLE    (1u << 0)
#define ARMV7M_SYST_CSR_TICKINT   (1u << 1)
#define ARMV7M_SYST_CSR_CLKSOURCE (1u << 2) /* 1 = processor clock */
#define ARMV7M_SYST_CSR_COUNTFLAG (1u << 16)

/* ---- NVIC ----------------------------------------------------- */

#define ARMV7M_NVIC_ISER0 0xE000E100u /* interrupt set-enable 0..31 */
#define ARMV7M_NVIC_ICER0 0xE000E180u /* interrupt clear-enable      */
#define ARMV7M_NVIC_IPR0  0xE000E400u /* interrupt priority, bytes   */

/* ---- SCB ------------------------------------------------------ */

#define ARMV7M_SCB_VTOR  0xE000ED08u /* vector table offset          */
#define ARMV7M_SCB_ICSR  0xE000ED04u /* interrupt control & state    */
#define ARMV7M_SCB_SHPR3 0xE000ED20u /* system handler priority 8..11 */
#define ARMV7M_SCB_CCR   0xE000ED14u /* configuration & control      */
#define ARMV7M_SCB_SHCSR 0xE000ED24u /* system handler control & state */
#define ARMV7M_SCB_CFSR  0xE000ED28u /* configurable fault status    */
#define ARMV7M_SCB_HFSR  0xE000ED2Cu /* hard fault status            */
#define ARMV7M_SCB_BFAR  0xE000ED38u /* bus fault address            */
#define ARMV7M_SCB_MMFAR 0xE000ED34u /* memmanage fault address      */

#define ARMV7M_ICSR_PENDSVSET (1u << 28)

/** CCR bits. */
#define ARMV7M_CCR_DIV_0_TRP (1u << 4) /* trap divide-by-zero        */

/** EXC_RETURN that resumes thread mode on the PSP with a basic
 *  (non-FPU) frame -- PendSV always tail-loads a thread. */
#define ARMV7M_EXC_RETURN_THREAD_PSP 0xFFFFFFFDu

/**
 * @brief NVIC priority encoding.
 *
 * Each NVIC IPR byte reads back left-aligned: only the top
 * CONFIG_ARM_NVIC_PRIORITY_BITS bits are implemented (4 on STM32,
 * 3 on the nRF5340).  Every priority register value in the port --
 * IPR bytes, the SysTick/PendSV parking and the kernel-lock BASEPRI
 * -- goes through ARMV7M_PRIO_BYTE() so the tiers stay meaningful
 * regardless of the implemented width: writing raw v7-M-era values
 * (0x10 for tier 1) on a 3-bit part would land in bit 4, read back
 * as priority 0 and silently unmask the kernel lock.
 *
 * The numeric define must stay a pure assembler expression (head.S
 * uses it in a literal); autoconf.h provides the Kconfig value.
 */
#define ARMV7M_PRIO_SHIFT (8 - CONFIG_ARM_NVIC_PRIORITY_BITS)

/** Kernel priority tier @p prio (0 = highest) as a register byte. */
#define ARMV7M_PRIO_BYTE(prio) ((((prio) << ARMV7M_PRIO_SHIFT) & 0xFF))

/**
 * @brief BASEPRI value written by arch_kernel_irq_lock() (kernel
 *        critical sections).
 *
 * Priorities on this port: kernel-registered lines get tier
 * 1..15 (IPR bytes via ARMV7M_PRIO_BYTE), SysTick is tier 1,
 * PendSV the lowest implemented tier, and SVC keeps its reset
 * priority 0.  A critical section at tier 1 therefore masks every
 * exception that may touch kernel state while leaving the
 * priority-0 tier live: SVC (so yield syscalls under a lock still
 * trap immediately) and any board-wired "fast" ISR (nvic priority
 * 0) whose latency the kernel must never affect.
 *
 * Contract for that fast tier: a priority-0 ISR must not call any
 * kernel API (it can preempt scheduler dispatch mid-update); it
 * talks to its hardware and pends work for kernel-tier code.
 *
 * ARMv6-M (Cortex-M0/M0+) has no BASEPRI register; the port
 * targets ARMv7-M and ARMv8-M Mainline only.
 */
#define ARMV7M_IRQ_LOCK_BASEPRI ARMV7M_PRIO_BYTE(1)

#ifndef __ASSEMBLER__

#include <stdint.h>

#include "sys_io.h"

/** Exception nesting depth (defined in irq.c, touched by trap.c). */
extern volatile unsigned int g_isr_nest_count;

/** Enable an NVIC external interrupt (0-based). */
static inline void armv7m_irq_nvic_enable(unsigned int irq)
{
	sys_write32(ARMV7M_NVIC_ISER0 + (irq / 32u) * 4u, 1u << (irq % 32u));
}

/** Disable an NVIC external interrupt (0-based). */
static inline void armv7m_irq_nvic_disable(unsigned int irq)
{
	sys_write32(ARMV7M_NVIC_ICER0 + (irq / 32u) * 4u, 1u << (irq % 32u));
}

/**
 * @brief Set the priority of an NVIC external interrupt.
 *
 * @p prio is a kernel-level tier (0 = highest), encoded into the
 * implemented MSBs of the IPR byte (ARMV7M_PRIO_BYTE).
 */
static inline void armv7m_irq_nvic_set_prio(unsigned int irq, unsigned int prio)
{
	volatile uint8_t *ipr = (volatile uint8_t *)(ARMV7M_NVIC_IPR0 + irq);
	*ipr = (uint8_t)ARMV7M_PRIO_BYTE(prio & 0xFu);
}

/** Raise the PendSV exception (deferred context switch). */
static inline void armv7m_pendsv_trigger(void)
{
	sys_write32(ARMV7M_SCB_ICSR, ARMV7M_ICSR_PENDSVSET);
}

#endif /* __ASSEMBLER__ */

#endif /* EAS_ARCH_ARM_ARMV7M_H */
