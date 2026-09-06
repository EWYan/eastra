/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief GIC-400 interrupt controller (internal interface)
 *
 * QEMU virt places the GIC Distributor at 0x08000000 and the CPU
 * interface at 0x08010000.  gic_init() brings both up for a
 * non-secure GIC-400 (group 1 only); gic_irq_enable/disable() gate
 * individual SPIs; gic_ack()/gic_eoi() bracket per-interrupt
 * handling.
 */

#ifndef ARM64_GIC_H
#define ARM64_GIC_H

#include <stdint.h>
#include <stdbool.h>

void gic_init(void);
void gic_irq_enable(unsigned int id);
void gic_irq_disable(unsigned int id);

/** GIC "no pending interrupt" id (IAR 低 10 位全 1). */
#define GIC_SPURIOUS_ID 1023u

/** Read the acknowledge register; returns the pending interrupt id
 *  (or 1023, the spurious id, when none is pending). */
unsigned int gic_ack(void);

/** Signal end-of-interrupt for @p id. */
void gic_eoi(unsigned int id);

#endif /* ARM64_GIC_H */
