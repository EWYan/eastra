/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Architecture IRQ number mapping
 *
 * Each architecture port provides this header (via its include path)
 * to define the IRQ number the kernel clock subsystem registers
 * against and to expose the full arch IRQ number layout.
 *
 * For host builds with no arch, a default is provided so the kernel
 * compiles; EAS_CLOCK_IRQ points at slot 0 and no real interrupt is
 * expected.
 */

#ifndef EAS_ARCH_IRQ_H
#define EAS_ARCH_IRQ_H

/* When an arch port is in the include path it provides <riscv_irq.h>
 * (or <arm_irq.h>, etc.) defining the arch's IRQ constants.  On a host
 * build that header is absent, so we provide harmless defaults. */
#if __has_include(<riscv_irq.h>)
#include <riscv_irq.h>
#define EAS_CLOCK_IRQ  EAS_IRQ_RISCV_M_TIMER
#else
#define EAS_CLOCK_IRQ  0
#endif

#endif /* EAS_ARCH_IRQ_H */
