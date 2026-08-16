/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief NS16550 driver-private declarations
 *
 * Shared between the driver implementation (uart_16550.c) and the
 * device-tree-generated instance code (uart_16550_dt.c, rendered from
 * uart_16550.dt.jinja2).  Not installed for general consumption: boards
 * interact with instances through @c struct device and the public
 * API in <eas/drivers/uart_16550.h>.
 */

#ifndef EAS_DRIVERS_UART_16550_PRV_H
#define EAS_DRIVERS_UART_16550_PRV_H

#include <eas/device.h>
#include <eas/drivers/uart.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable hardware descriptor for a 16550 instance. */
struct uart_16550_config {
    const char *name;  /**< Device name string                   */
    uintptr_t base;    /**< MMIO base address                    */
    unsigned irq;      /**< IRQ line (0 if unused)              */
    uint32_t clk_hz;   /**< Input reference clock                */
    uint32_t baudrate; /**< Target line rate                     */
};

/** Runtime state for a 16550 instance. */
struct uart_16550_data {
    uart_irq_callback_t cb;
    void *user_data;
};

/** Driver ops table; instances reference it from device.api. */
extern const struct uart_driver_ops uart_16550_driver_ops;

/** Uniform device.init hook: programs the controller and returns errno. */
int uart_16550_device_init(const struct device *dev);

/** Uniform device.irq_register hook: registers the ISR with the
 * kernel IRQ table and enables its PLIC source. */
void uart_16550_device_irq_register(const struct device *dev, void *arg);

/**
 * @brief Declare one NS16550 UART instance.
 *
 * Expands to the config/data/device triple; DT-generated code emits
 * one per board.dts node.  A second UART is just another call.
 * @p ... is the brace initializer for struct uart_16550_config
 * (variadic so commas inside the initializer survive the macro).
 *
 * @param node  Symbol base; the @c struct device is named @p node.
 */
#define UART_16550_DEVICE_DEFINE(node, dev_name, ...)                             \
    static const struct uart_16550_config node##_cfg = {__VA_ARGS__};             \
    static struct uart_16550_data node##_data;                                    \
    struct device node = {                                                        \
        .name   = (dev_name),                                                     \
        .api    = &uart_16550_driver_ops,                                         \
        .config = &node##_cfg,                                                    \
        .data   = &node##_data,                                                   \
        .init   = uart_16550_device_init,                                         \
        .irq_register = uart_16550_device_irq_register,                           \
    }

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_16550_PRV_H */
