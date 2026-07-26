/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Generic UART driver API
 *
 * A minimal, Zephyr-inspired UART abstraction sized for the console
 * subsystem.  Drivers publish an ops table (@ref uart_driver_ops);
 * consumers manipulate a @ref uart_device handle that carries the ops
 * pointer plus a driver-private @c data blob.  Two usage tiers are
 * exposed:
 *
 *   - **Polling**  @ref uart_poll_in / @ref uart_poll_out.
 *     Always available; the fallback when no interrupt path exists.
 *
 *   - **Interrupt-driven (FIFO)**  @ref uart_fifo_fill,
 *     @ref uart_fifo_read and the @c uart_irq_* helpers.  Registered
 *     ISR callback is invoked when TX or RX bits fire in the
 *     line-status register.  Optional per driver.
 *
 * All entry points forward through the ops table; missing ops return
 * @c -ENOSYS so callers can probe for capability.
 */

#ifndef EAS_DRIVERS_UART_H
#define EAS_DRIVERS_UART_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

struct uart_device;

/** Interrupt callback signature. */
typedef void (*uart_irq_callback_t)(const struct device *dev,
                                    void *user_data);

/**
 * Driver ops table.  All members except @c poll_out are optional; the
 * generic wrappers return @c -ENOSYS when a hook is @c NULL.
 */
struct uart_driver_ops {
    /** Blocking one-byte write. */
    void (*poll_send)(const struct device *dev, unsigned char c);

    /** Non-blocking one-byte read.  Returns 0 on success, -1 if empty. */
    int  (*poll_recv)(const struct device *dev, unsigned char *c);

    /* ---- interrupt driven ---- */
    int  (*irq_sendbuf)(const struct device *dev,
                      const uint8_t *tx, int size);
    int  (*irq_recvbuf)(const struct device *dev,
                      uint8_t *rx, int size);

    void (*irq_tx_enable)(const struct device *dev, bool enable);
    int  (*irq_tx_ready)(const struct device *dev);

    void (*irq_rx_enable)(const struct device *dev, bool enable);
    int  (*irq_rx_ready)(const struct device *dev);

    void (*irq_update)(const struct device *dev);

    int  (*irq_callback_set)(const struct device *dev,
                             uart_irq_callback_t cb, void *user_data);
};

/**
 * Public device handle.  A driver typically declares one static
 * instance per controller and fills @c ops, @c config and @c data at
 * init time.
 *
 * @c config points at a driver-defined hardware descriptor (base
 * address, IRQ, input clock, ...).  @c data points at driver-defined
 * mutable runtime state (software FIFOs, callbacks, ...).  The exact
 * layout of both is private to each driver.
 */
struct uart_device {
    struct device                 dev;
    const struct uart_driver_ops *ops;
    void                         *config;
    void                         *data;
};

/* ------------------------------------------------------------------ *
 *  Polling API (always available)
 * ------------------------------------------------------------------ */

/**
 * @brief Write a single byte, blocking until the TX holding register
 *        is empty.
 */
void uart_poll_send(const struct device *dev, unsigned char c);

/**
 * @brief Try to read a byte without blocking.
 * @return 0 if a byte was stored in @p c, -1 if the RX FIFO was empty,
 *         -ENOSYS if the driver does not support polled input.
 */
int  uart_poll_recv(const struct device *dev, unsigned char *c);

/* ------------------------------------------------------------------ *
 *  Interrupt-driven / FIFO API (optional)
 * ------------------------------------------------------------------ */

int  uart_irq_sendbuf(const struct device *dev,
                      const uint8_t *tx, int size);
int  uart_irq_recvbuf(const struct device *dev,
                      uint8_t *rx, int size);

void uart_irq_tx_enable(const struct device *dev, bool enable);
int  uart_irq_tx_ready(const struct device *dev);

void uart_irq_rx_enable(const struct device *dev, bool enable);
int  uart_irq_rx_ready(const struct device *dev);

void uart_irq_update(const struct device *dev);

int  uart_irq_callback_set(const struct device *dev,
                           uart_irq_callback_t cb,
                           void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_UART_H */
