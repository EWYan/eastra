/*
 * Copyright (c) 2026 eastra contributors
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
 * success, hands back a pointer to the driver-owned @c struct device
 * handle in @p ret so callers can plumb it into higher-level
 * subsystems (interrupt console stream, shell, ...).
 *
 * @param[out] ret  Receives the @c struct device pointer on success;
 *                  left untouched on failure.
 * @return 0 on success, or a negative errno on hardware / argument
 *         validation failure.
 *
 * @note This out-parameter shape is a temporary workaround: the
 *       driver currently exposes exactly one static uart instance
 *       because there is no device-framework / device-tree layer yet.
 *       Once devices are enumerated centrally, callers will look the
 *       handle up by name instead and this function will lose the
 *       @p ret argument.
 */
int uart_16550_init(const struct device **ret);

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
