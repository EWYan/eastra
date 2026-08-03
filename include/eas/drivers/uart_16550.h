/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief NS16550 / 16550A UART driver public interface
 *
 * The board calls uart_16550_init() to bring up the controller and
 * uart_16550_irq_register() to wire its interrupt into the kernel
 * IRQ table once the platform interrupt controller is ready.
 */

#ifndef EAS_DRIVERS_UART_16550_H
#define EAS_DRIVERS_UART_16550_H

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialise the NS16550 console UART.
 *
 * Programs the on-chip controller (baud rate, 8N1, FIFO on) and, on
 * success, returns a pointer to the driver-owned @c struct device
 * handle so callers can plumb it into higher-level subsystems
 * (interrupt console stream, shell, ...).
 *
 * @return The @c struct device pointer on success, or NULL on
 *         hardware / argument validation failure.
 *
 * @note The driver currently exposes exactly one static uart instance
 *       because there is no device-framework / device-tree layer yet.
 *       Once devices are enumerated centrally, callers will look the
 *       handle up by name instead.
 */
const struct device *uart_16550_init(void);

/**
 * @brief Register the 16550 ISR with the kernel IRQ table and enable
 *        its PLIC source.
 *
 * Must be called after plic_init() and before interrupts are
 * unmasked.  The driver binds its single static uart0 instance
 * internally; no handle needs to be passed in.
 */
void uart_16550_irq_register(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_H */
