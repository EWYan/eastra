/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt CLINT (timer) interface
 *
 * The Core Local Interruptor provides a free-running 64-bit @c mtime
 * counter and a per-hart @c mtimecmp comparator.  When mtime >=
 * mtimecmp a machine timer interrupt is raised.  This driver programs
 * the next deadline and acknowledges the interrupt by advancing
 * mtimecmp.
 */

#ifndef EAS_BOARD_QEMU_RISCV64_CLINT_H
#define EAS_BOARD_QEMU_RISCV64_CLINT_H

#include <stdint.h>
#include "memlayout.h"

/** Tick interval in CLINT cycles (~10kHz at qemu's 10MHz mtime). */
#define QEMU_RISCV_TIMER_INTERVAL  10000UL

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

#endif /* EAS_BOARD_QEMU_RISCV64_CLINT_H */
