/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief NS16550A UART console
 *
 * Minimal polled UART driver for QEMU virt's 16550-compatible UART at
 * 0x10000000.  Only transmit is used (no interrupts, no receive) -- it
 * is enough for kernel printk output during bring-up.
 */

#ifndef EAS_BOARD_QEMU_RISCV64_CONSOLE_H
#define EAS_BOARD_QEMU_RISCV64_CONSOLE_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Initialize the UART (8N1, FIFO enabled, interrupts off).
 */
void console_init(void);

/**
 * @brief Send a single character, polling until the TX holding register
 *        is empty.
 */
void console_putc(char c);

/**
 * @brief Send a NUL-terminated string.
 */
void console_puts(const char *s);

/**
 * @brief Write @p n bytes from @p buf to the console.
 * @return Number of bytes written.
 */
size_t console_write(const char *buf, size_t n);

#endif /* EAS_BOARD_QEMU_RISCV64_CONSOLE_H */
