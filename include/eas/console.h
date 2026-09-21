/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

#ifndef EAS_CONSOLE_H
#define EAS_CONSOLE_H

#include <stddef.h>

#include <eas/device.h>
#include <eas/stream.h>

#ifdef __cplusplus
extern "C" {
#endif

int console_init(const struct device *uart_dev);

ssize_t console_read(void *buf, size_t size);

/** @brief Non-blocking read: take whatever is buffered right now.
 *         @return bytes taken (0 = nothing available). */
ssize_t console_poll(void *buf, size_t size);

ssize_t console_write(void *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* EAS_CONSOLE_H */
