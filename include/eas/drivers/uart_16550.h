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

int uart_16550_init(void);


#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_H */
