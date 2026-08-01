/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V CLINT (Core Local Interruptor) interface
 *
 * The Core Local Interruptor provides a free-running 64-bit @c mtime
 * counter and a per-hart @c mtimecmp comparator.  When mtime >=
 * mtimecmp a machine timer interrupt is raised.  This driver programs
 * the next deadline and acknowledges the interrupt by advancing
 * mtimecmp.
 */

#ifndef RISCV64_CLINT_H
#define RISCV64_CLINT_H

#include <stdint.h>
#include <eas/config.h>

/*
 * Core Local Interruptor: timer + software interrupts.
 * CLINT_BASE is board-specific (CONFIG_CLINT_BASE); the register
 * offsets below are fixed by the CLINT spec, not tunable.
 */
#define CLINT_BASE               CONFIG_CLINT_BASE
#define CLINT_MTIMECMP(hart)     (CLINT_BASE + 0x4000UL + 8UL * (hart))
#define CLINT_MTIME              (CLINT_BASE + 0xBFF8UL)

/** Tick interval in CLINT cycles (CONFIG_CLINT_TIMER_INTERVAL). */
#define CLINT_TIMER_INTERVAL  CONFIG_CLINT_TIMER_INTERVAL

/**
 * @brief Read the free-running mtime counter.
 */
uint64_t clint_mtime_get(void);

/**
 * @brief Schedule the next timer interrupt for the current hart.
 *
 * Programs mtimecmp = mtime + @p interval.  Called at init and on
 * every timer IRQ to rearm the periodic tick.
 */
void clint_timer_schedule(uint64_t interval);

/**
 * @brief Enable the machine timer interrupt (mie.MTIE).
 */
void clint_timer_enable(void);

/**
 * @brief Disable the machine timer interrupt (mie.MTIE).
 */
void clint_timer_disable(void);

#endif /* RISCV64_CLINT_H */
