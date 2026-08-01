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
#define QEMU_RISCV_RAM_BASE      CONFIG_RAM_BASE
#define QEMU_RISCV_RAM_SIZE      CONFIG_RAM_SIZE

/* NS16550A compatible UART. */
#define QEMU_RISCV_UART0_BASE    CONFIG_QEMU_RISCV_UART0_BASE
#define QEMU_RISCV_UART0_IRQ     CONFIG_BOARD_UART0_IRQ

/* Core Local Interruptor: timer + software interrupts.
 * Generic names (CLINT_*) are used by the arch driver; the board
 * supplies the QEMU-specific base address here.  Register offsets
 * (MTIMECMP, MSIP, MTIME) are fixed by the CLINT spec, not tunable. */
#define CLINT_BASE               CONFIG_CLINT_BASE
#define CLINT_MTIMECMP(hart)     (CLINT_BASE + 0x4000UL + 8UL * (hart))
#define CLINT_MSIP(hart)         (CLINT_BASE + 8UL * (hart))
#define CLINT_MTIME              (CLINT_BASE + 0xBFF8UL)

/* Platform-Level Interrupt Controller.
 * Generic names (PLIC_*) are used by the arch driver; the board
 * supplies the QEMU-specific base address here. */
#define PLIC_BASE                CONFIG_PLIC_BASE
#define PLIC_IRQ_NUM             CONFIG_PLIC_IRQ_NUM

#endif /* EAS_BOARD_QEMU_RISCV64_MEMLAYOUT_H */
