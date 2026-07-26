/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief NS16550 / 16550A UART driver public interface
 *
 * The platform IRQ dispatcher calls @ref uart_16550_isr on behalf of
 * the driver.
 */

#ifndef EAS_DRIVERS_UART_16550_H
#define EAS_DRIVERS_UART_16550_H

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Driver IRQ entry.
 *
 * Boards route their platform interrupt controller dispatcher here,
 * passing the matching @ref uart_device.  The driver acknowledges the
 * latched IRQ identity and forwards to the user callback registered
 * via @ref uart_irq_callback_set.
 */
void uart_16550_isr(const struct device *dev);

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


#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_H */
