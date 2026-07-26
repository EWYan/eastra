/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Generic UART API wrappers
 *
 * Thin dispatchers that forward to the driver ops table stored in the
 * @ref uart_device handle.  Optional ops return @c -ENOSYS so the
 * caller can probe for capability without special-casing every driver.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

#include <eas/device.h>
#include <eas/drivers/uart.h>

#define UART_DEV(dev) ((const struct uart_device *)(dev))
#define OPS(dev)      (UART_DEV(dev)->ops)

void uart_poll_send(const struct device *dev, unsigned char c)
{
    if (dev == NULL || OPS(dev) == NULL || OPS(dev)->poll_send == NULL)
        return;
    OPS(dev)->poll_send(dev, c);
}

int uart_poll_recv(const struct device *dev, unsigned char *c)
{
    if (dev == NULL || c == NULL)
        return -EINVAL;
    if (OPS(dev) == NULL || OPS(dev)->poll_recv == NULL)
        return -ENOSYS;
    return OPS(dev)->poll_recv(dev, c);
}

int uart_irq_sendbuf(const struct device *dev,
                     const uint8_t *tx, int size)
{
    if (dev == NULL || tx == NULL || size < 0)
        return -EINVAL;
    if (OPS(dev) == NULL || OPS(dev)->irq_sendbuf == NULL)
        return -ENOSYS;
    return OPS(dev)->irq_sendbuf(dev, tx, size);
}

int uart_irq_recvbuf(const struct device *dev,
                     uint8_t *rx, int size)
{
    if (dev == NULL || rx == NULL || size < 0)
        return -EINVAL;
    if (OPS(dev) == NULL || OPS(dev)->irq_recvbuf == NULL)
        return -ENOSYS;
    return OPS(dev)->irq_recvbuf(dev, rx, size);
}

void uart_irq_tx_enable(const struct device *dev, bool enable)
{
    if (dev && OPS(dev) && OPS(dev)->irq_tx_enable)
        OPS(dev)->irq_tx_enable(dev, enable);
}

int uart_irq_tx_ready(const struct device *dev)
{
    if (dev == NULL || OPS(dev) == NULL || OPS(dev)->irq_tx_ready == NULL)
        return -ENOSYS;
    return OPS(dev)->irq_tx_ready(dev);
}

void uart_irq_rx_enable(const struct device *dev, bool enable)
{
    if (dev && OPS(dev) && OPS(dev)->irq_rx_enable)
        OPS(dev)->irq_rx_enable(dev, enable);
}

int uart_irq_rx_ready(const struct device *dev)
{
    if (dev == NULL || OPS(dev) == NULL || OPS(dev)->irq_rx_ready == NULL)
        return -ENOSYS;
    return OPS(dev)->irq_rx_ready(dev);
}

void uart_irq_update(const struct device *dev)
{
    if (dev && OPS(dev) && OPS(dev)->irq_update)
        OPS(dev)->irq_update(dev);
}

int uart_irq_callback_set(const struct device *dev,
                          uart_irq_callback_t cb, void *user_data)
{
    if (dev == NULL)
        return -EINVAL;
    if (OPS(dev) == NULL || OPS(dev)->irq_callback_set == NULL)
        return -ENOSYS;
    return OPS(dev)->irq_callback_set(dev, cb, user_data);
}
