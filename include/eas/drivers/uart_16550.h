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
 * uart_16550.dt.jinja2) and brought up through its device.init hook.
 * The ISR is wired via dev->irq_register(dev, NULL) once the
 * platform interrupt controller is ready.
 */

#ifndef EAS_DRIVERS_UART_16550_H
#define EAS_DRIVERS_UART_16550_H

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_H */
