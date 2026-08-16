/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Generic UART API wrappers
 *
 * Thin dispatchers that forward to the driver ops table stored in
 * @c device.api.  Optional ops return @c -ENOSYS so callers can probe
 * for capability without special-casing every driver.
 *
 * Also owns the generic console-selection hook (uart_console_set)
 * and arch_putc(), the architecture-independent early output path
 * used by printk and trap reporting.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

#include <eas/device.h>
#include <eas/drivers/uart.h>

void uart_poll_send(const struct device *dev, unsigned char c)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops == NULL || ops->poll_send == NULL)
        return;
    ops->poll_send(dev, c);
}

int uart_poll_recv(const struct device *dev, unsigned char *c)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (dev == NULL || c == NULL)
        return -EINVAL;
    if (ops == NULL || ops->poll_recv == NULL)
        return -ENOSYS;
    return ops->poll_recv(dev, c);
}

int uart_irq_sendbuf(const struct device *dev, const uint8_t *tx, int size)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (dev == NULL || tx == NULL || size < 0)
        return -EINVAL;
    if (ops == NULL || ops->irq_sendbuf == NULL)
        return -ENOSYS;
    return ops->irq_sendbuf(dev, tx, size);
}

int uart_irq_recvbuf(const struct device *dev, uint8_t *rx, int size)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (dev == NULL || rx == NULL || size < 0)
        return -EINVAL;
    if (ops == NULL || ops->irq_recvbuf == NULL)
        return -ENOSYS;
    return ops->irq_recvbuf(dev, rx, size);
}

void uart_irq_tx_enable(const struct device *dev, bool enable)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops && ops->irq_tx_enable)
        ops->irq_tx_enable(dev, enable);
}

int uart_irq_tx_ready(const struct device *dev)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops == NULL || ops->irq_tx_ready == NULL)
        return -ENOSYS;
    return ops->irq_tx_ready(dev);
}

void uart_irq_rx_enable(const struct device *dev, bool enable)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops && ops->irq_rx_enable)
        ops->irq_rx_enable(dev, enable);
}

int uart_irq_rx_ready(const struct device *dev)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops == NULL || ops->irq_rx_ready == NULL)
        return -ENOSYS;
    return ops->irq_rx_ready(dev);
}

void uart_irq_update(const struct device *dev)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (ops && ops->irq_update)
        ops->irq_update(dev);
}

int uart_irq_callback_set(const struct device *dev, uart_irq_callback_t cb, void *user_data)
{
    const struct uart_driver_ops *ops = uart_ops(dev);

    if (dev == NULL)
        return -EINVAL;
    if (ops == NULL || ops->irq_callback_set == NULL)
        return -ENOSYS;
    return ops->irq_callback_set(dev, cb, user_data);
}

/* ---- console selection --------------------------------------------- */

/* Console device used by arch_putc(); selected by the board via
 * uart_console_set() right after early bring-up. */
static const struct device *g_console_uart;

void uart_console_set(const struct device *dev)
{
    g_console_uart = dev;
}

void arch_putc(char c)
{
    if (g_console_uart != NULL)
        uart_poll_send(g_console_uart, c);
}
