/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Kernel console front-end
 *
 * A thin singleton on top of @ref uart_stream: owns the static TX/RX
 * ring-buffer storage sized by CONFIG_CONSOLE_{PUTCHAR,GETCHAR}_BUFSIZE
 * and exposes the byte-stream read/write API the rest of the kernel
 * (shell, logging, ...) can call without knowing which UART is behind
 * it.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/console.h>
#include <eas/device.h>
#include <eas/stream.h>

static struct uart_stream console_stream;

static uint8_t console_rxbuf[CONFIG_CONSOLE_RX_BUFSIZE];
static uint8_t console_txbuf[CONFIG_CONSOLE_TX_BUFSIZE];

int console_init(const struct device *uart_dev)
{
    if (uart_dev == NULL)
        return -EINVAL;

    int ret = stream_init(&console_stream, uart_dev);
    if (ret != 0)
        return ret;

    ret = stream_set_tx_buf(&console_stream,
                            console_txbuf, sizeof(console_txbuf));
    if (ret != 0)
        return ret;

    ret = stream_set_rx_buf(&console_stream,
                            console_rxbuf, sizeof(console_rxbuf));
    if (ret != 0)
        return ret;

    return 0;
}

ssize_t console_read(void *buf, size_t size)
{
    return stream_read(&console_stream, buf, size);
}

ssize_t console_write(void *buf, size_t size)
{
    return stream_write(&console_stream, buf, size);
}
