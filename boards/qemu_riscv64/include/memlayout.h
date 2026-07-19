/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt memory map
 *
 * QEMU's @c -machine virt lays out devices at fixed physical addresses.
 * The kernel is loaded at 0x80000000 by @c -kernel.  This header gives
 * the MMIO base addresses the board drivers need.
 *
 *   00001000  boot ROM (qemu -bios)
 *   02000000  CLINT (timer + IPI)
 *   0C000000  PLIC (external interrupts)
 *   10000000  NS16550A UART0
 *   80000000  RAM start; -kernel loads here
 */

#ifndef EAS_BOARD_QEMU_RISCV64_MEMLAYOUT_H
#define EAS_BOARD_QEMU_RISCV64_MEMLAYOUT_H

#include <eas/config.h>

/* RAM: QEMU loads the kernel here with -kernel. */
#define QEMU_RISCV_RAM_BASE      0x80000000UL
#define QEMU_RISCV_RAM_SIZE      (128UL * 1024 * 1024)

/* NS16550A compatible UART. */
#define QEMU_RISCV_UART0_BASE    0x10000000UL
#define QEMU_RISCV_UART0_IRQ     CONFIG_EAS_BOARD_QEMU_UART0_IRQ

/* Core Local Interruptor: timer + software interrupts. */
#define QEMU_RISCV_CLINT_BASE    0x02000000UL
#define QEMU_RISCV_CLINT_MTIMECMP(hart) \
    (QEMU_RISCV_CLINT_BASE + 0x4000UL + 8UL * (hart))
#define QEMU_RISCV_CLINT_MSIP(hart) \
    (QEMU_RISCV_CLINT_BASE + 8UL * (hart))
#define QEMU_RISCV_CLINT_MTIME \
    (QEMU_RISCV_CLINT_BASE + 0xBFF8UL)

/* Platform-Level Interrupt Controller. */
#define QEMU_RISCV_PLIC_BASE     0x0C000000UL
#define QEMU_RISCV_PLIC_IRQ_NUM  CONFIG_EAS_BOARD_QEMU_PLIC_IRQ_NUM

#endif /* EAS_BOARD_QEMU_RISCV64_MEMLAYOUT_H */
