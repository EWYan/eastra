/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
  * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief ARM64 IRQ number mapping
 *
 * Maps the sources the port cares about into the kernel's flat IRQ
 * number space (see <eas/irq.h>):
 *
 *   EAS_IRQ_ARM_TIMER   (0)   generic timer CNTP (GIC PPI id 30)
 *   EAS_IRQ_ARM_EXT_BASE(16)  GIC SPIs; GIC id 32 maps to IRQ 16
 *
 * GIC PPI ids (16..31) other than the timer are not routed.
 */

#ifndef ARM64_IRQ_H
#define ARM64_IRQ_H

#define EAS_IRQ_ARM_TIMER    0
#define EAS_IRQ_ARM_EXT_BASE 16
#define ARM64_GIC_SPI_BASE   32

/** GIC PPI id of the EL1 physical timer (CNTP). */
#define ARM64_TIMER_PPI_ID 30

#endif /* ARM64_IRQ_H */
