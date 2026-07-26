/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt UART0 handle
 *
 * The concrete @ref uart_device instance for QEMU virt's NS16550A is
 * declared inside @c drivers/serial/uart_16550.c.  This header simply
 * re-exports the symbol so board / kernel code has a single include
 * point when it needs the console UART.
 */

#ifndef EAS_BOARD_QEMU_RISCV64_UART_H
#define EAS_BOARD_QEMU_RISCV64_UART_H

#include <eas/drivers/uart.h>

extern const struct uart_device g_uart0;

#endif /* EAS_BOARD_QEMU_RISCV64_UART_H */
