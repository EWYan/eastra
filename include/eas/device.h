/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Generic device handle
 *
 * eastra models a peripheral as an opaque triple:
 *
 *   - @c api    Pointer to a subsystem-defined driver ops table
 *               (e.g. @c struct uart_driver_ops).  Its concrete type
 *               is known only to the subsystem wrappers.
 *
 *   - @c config Pointer to a driver-defined, immutable hardware
 *               descriptor (base address, IRQ, input clock, ...).
 *               Typically placed in .rodata.
 *
 *   - @c data   Pointer to driver-defined mutable runtime state
 *               (software FIFOs, callbacks, cached registers, ...).
 *
 * Subsystems downcast @c api to their own ops type.  Keeping the
 * three slots in the base structure means every subsystem (UART,
 * I2C, SPI, ...) can share a single @c struct device layout instead
 * of wrapping it in a subsystem-specific parent struct.
 *
 * Devices also carry uniform @c init and @c irq_register hooks so
 * generated bring-up code can start any instance and wire its ISR
 * without knowing its driver type.
 */

#ifndef EAS_DEVICE_H
#define EAS_DEVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Optional runtime state bits stored in @c device.state. */
#define EAS_DEVICE_STATE_READY (1u << 0)

struct device {
    const char *name;   /**< Human-readable identifier, e.g. "uart0". */
    const void *config; /**< Driver-private immutable hw descriptor.  */
    const void *api;    /**< Driver-private ops table (subsystem-typed). */
    void *data;         /**< Driver-private mutable runtime state.    */
    int (*init)(const struct device *dev); /**< Uniform bring-up hook. */
    void (*irq_register)(const struct device *dev, void *arg); /**< Uniform ISR wiring hook. */
    uint8_t state;      /**< EAS_DEVICE_STATE_* bits.                 */
};

/**
 * Uniform device bring-up hook.
 *
 * Programs the hardware from @c device.config and marks the device
 * READY on success.  Drivers install it statically at declaration
 * time; the generated init sequence invokes it without knowing the
 * driver type.
 *
 * @param dev Device to bring up.
 * @retval 0       Success.
 * @retval -Errno  Negative errno on failure.
 */
typedef int (*device_init_fn_t)(const struct device *dev);

/**
 * Uniform device ISR wiring hook.
 *
 * Registers the driver's ISR with the kernel IRQ table and unmasks
 * the interrupt source.  Drivers install it statically at declaration
 * time; board code invokes it via @c dev->irq_register(dev, arg)
 * once the platform interrupt controller is ready.
 *
 * @param dev Device whose ISR to register.
 * @param arg Driver-specific argument passed to the ISR (e.g. the
 *            bound net_if for an Ethernet device).
 */
typedef void (*device_irq_register_fn_t)(const struct device *dev, void *arg);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DEVICE_H */
