/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt PLIC interface
 *
 * Minimal PLIC driver: priority, enable, claim/complete.  The PLIC is
 * a memory-mapped controller feeding machine external interrupts; each
 * hart has its own enable / claim registers.
 */

#ifndef EAS_BOARD_QEMU_RISCV64_PLIC_H
#define EAS_BOARD_QEMU_RISCV64_PLIC_H

#include <stdint.h>
#include "memlayout.h"

/* PLIC MMIO layout (qemu virt). */
#define PLIC_PRIORITY(hart)        (QEMU_RISCV_PLIC_BASE + 0x0UL)
#define PLIC_PENDING               (QEMU_RISCV_PLIC_BASE + 0x1000UL)
#define PLIC_MENABLE(hart)         (QEMU_RISCV_PLIC_BASE + 0x2000UL + (hart) * 0x100UL)
#define PLIC_MTHRESHOLD(hart)      (QEMU_RISCV_PLIC_BASE + 0x200000UL + (hart) * 0x2000UL)
#define PLIC_MCLAIM(hart)          (QEMU_RISCV_PLIC_BASE + 0x200004UL + (hart) * 0x2000UL)

#define PLIC_MAX_PRIORITY          10

/** Interrupt handler signature. */
typedef void (*eas_irq_handler_t)(void *arg);

/** Registered handler slot. */
struct plic_irq_slot {
    eas_irq_handler_t handler;
    void             *arg;
};

/**
 * @brief Initialize the PLIC: disable and de-prioritize all sources.
 */
void plic_init(void);

/**
 * @brief Register a handler for an external IRQ source.
 */
void plic_register_irq(uint32_t irq, eas_irq_handler_t handler, void *arg);

/**
 * @brief Set the priority of an IRQ source (0 = disabled).
 */
void plic_set_priority(uint32_t irq, uint32_t priority);

/**
 * @brief Enable an IRQ source for the current hart.
 */
void plic_irq_enable(uint32_t irq);

/**
 * @brief Disable an IRQ source for the current hart.
 */
void plic_irq_disable(uint32_t irq);

/**
 * @brief Claim the highest-pending external IRQ for the current hart.
 * @return IRQ id, or 0 if none pending.
 */
uint32_t plic_claim(void);

/**
 * @brief Signal the PLIC that IRQ @p irq has been served.
 */
void plic_complete(uint32_t irq);

/**
 * @brief Dispatch the current external IRQ to its registered handler.
 *
 * Claims the IRQ, calls the handler (if any), and completes it.
 */
void plic_dispatch(void);

#endif /* EAS_BOARD_QEMU_RISCV64_PLIC_H */
