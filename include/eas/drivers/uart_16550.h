/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief NS16550 / 16550A UART driver public interface
 *
 * The driver is instance-based: each 16550 on the board is declared
 * as a @c struct device (config/data/descriptor triple, generated
 * from the device tree -- see drivers/serial/uart_16550_prv.h and
 * uart_16550.dt.jinja2) and brought up with uart_16550_init().  The ISR
 * is wired into the kernel IRQ table with uart_16550_irq_register()
 * once the platform interrupt controller is ready.
 */

#ifndef EAS_DRIVERS_UART_16550_H
#define EAS_DRIVERS_UART_16550_H

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bring up one NS16550 instance.
 *
 * Programs the controller (baud rate, 8N1, FIFO on) from the
 * instance config and, on success, marks the device READY.
 *
 * @param dev Device declared from the device tree (see
 *            uart_16550.dt.jinja2).
 * @return @p dev on success, NULL on argument validation failure.
 */
const struct device *uart_16550_init(const struct device *dev);

/**
 * @brief Register one instance's ISR with the kernel IRQ table and
 *        enable its PLIC source.
 *
 * Must be called after plic_init() and before interrupts are
 * unmasked.  The IRQ line is taken from the instance config, so each
 * declared UART registers its own handler.
 *
 * @param dev Device declared from the device tree.
 */
void uart_16550_irq_register(const struct device *dev);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_H */
