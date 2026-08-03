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
    uint8_t state;      /**< EAS_DEVICE_STATE_* bits.                 */
};

#ifdef __cplusplus
}
#endif

#endif /* EAS_DEVICE_H */
