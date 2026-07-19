/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt PLIC interface
 *
 * Minimal PLIC driver: priority, enable, claim/complete, and dispatch.
 *
 * Per-source handlers are registered with the kernel's eas_irq_register()
 * using IRQ numbers obtained from eas_irq_from_plic(irq) -- the PLIC
 * driver itself no longer keeps a handler table.  See <eas/irq.h> and
 * <riscv_irq.h>.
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

/**
 * @brief Initialize the PLIC: disable and de-prioritize all sources.
 */
void plic_init(void);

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
 * @brief Dispatch all pending external IRQs via eas_irq_dispatch().
 *
 * Claims each pending source, translates it to a kernel IRQ number
 * (eas_irq_from_plic), dispatches it, and completes it.
 */
void plic_dispatch(void);

#endif /* EAS_BOARD_QEMU_RISCV64_PLIC_H */
