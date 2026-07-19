/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief NS16550A UART console implementation
 *
 * Polled TX-only driver for the 16550-compatible UART that QEMU's virt
 * machine exposes at 0x10000000.  The clock is 3686400 Hz (qemu virt
 * default); divisor 3 yields 38400 baud.  No interrupts, no RX -- this
 * is a bring-up console.
 */

#include <eas/config.h>
#include "include/console.h"
#include "include/sys_io.h"
#include "include/memlayout.h"

/* 16550 register offsets. */
#define RHR        0    /* receive holding (read) */
#define THR        0    /* transmit holding (write) */
#define IER        1    /* interrupt enable */
#define FCR        2    /* FIFO control */
#define LCR        3    /* line control */
#define LSR        5    /* line status */
#define MCR        4    /* modem control */

#define LCR_EIGHT_BITS   0x03
#define LCR_BAUD_LATCH   0x80
#define FCR_FIFO_ENABLE  0x01
#define FCR_FIFO_CLEAR   0x06
#define LSR_TX_IDLE      0x20
#define LSR_RX_READY     0x01
#define MCR_DTR_RTS      0x03

static inline uintptr_t uart_reg(unsigned int off)
{
    return QEMU_RISCV_UART0_BASE + off;
}

void console_init(void)
{
    /* Disable interrupts. */
    sys_write8(uart_reg(IER), 0x00);

    /* Enter baud-latch mode, set divisor to 3 (38400 baud @ 3.6864MHz). */
    sys_write8(uart_reg(LCR), LCR_BAUD_LATCH);
    sys_write8(uart_reg(0),   0x03);
    sys_write8(uart_reg(1),   0x00);

    /* 8 data bits, no parity, 1 stop bit; leave latch mode. */
    sys_write8(uart_reg(LCR), LCR_EIGHT_BITS);

    /* Enable and clear FIFOs. */
    sys_write8(uart_reg(FCR), FCR_FIFO_ENABLE | FCR_FIFO_CLEAR);

    /* DTR + RTS. */
    sys_write8(uart_reg(MCR), MCR_DTR_RTS);
}

void console_putc(char c)
{
    /* Convert LF -> CRLF for a sensible terminal. */
    if (c == '\n')
        console_putc('\r');

    while ((sys_read8(uart_reg(LSR)) & LSR_TX_IDLE) == 0)
        ;
    sys_write8(uart_reg(THR), (uint8_t)c);
}

void console_puts(const char *s)
{
    while (*s)
        console_putc(*s++);
}

size_t console_write(const char *buf, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        console_putc(buf[i]);
    return i;
}
