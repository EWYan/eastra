/*
 * Copyright (c) 2023 Victor Wang
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/sys/printk.h>
#include <eas/drivers/uart.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <uart.h>

static inline void putc(unsigned char c)
{
    if (c == '\n')
        uart_poll_send(&g_uart0.dev, '\r');
    uart_poll_send(&g_uart0.dev, c);
}

static const char g_digits[] = "0123456789abcdef";

static void printk_unsigned(uint64_t value, unsigned int base)
{
    char buffer[sizeof(value) * 8];
    size_t length = 0;

    do {
        buffer[length++] = g_digits[value % base];
        value /= base;
    } while (value != 0);

    while (length != 0)
        putc(buffer[--length]);
}

static void printk_signed(int value)
{
    uint64_t magnitude;

    if (value < 0) {
        putc('-');
        magnitude = (uint64_t)(-(int64_t)value);
    } else {
        magnitude = (uint64_t)value;
    }

    printk_unsigned(magnitude, 10);
}

static void printk_pointer(const void *pointer)
{
    uintptr_t value = (uintptr_t)pointer;

    putc('0');
    putc('x');
    for (size_t shift = sizeof(value) * 8; shift != 0; shift -= 4)
        putc(g_digits[(value >> (shift - 4)) & 0xf]);
}

void printk(const char *format, ...)
{
    if (format == NULL)
        return;

    va_list args;
    va_start(args, format);

    while (*format != '\0') {
        if (*format != '%') {
            putc(*format++);
            continue;
        }

        format++;
        if (*format == '\0')
            break;

        switch (*format) {
        case 'd':
            printk_signed(va_arg(args, int));
            break;
        case 'x':
            printk_unsigned(va_arg(args, unsigned int), 16);
            break;
        case 'p':
            printk_pointer(va_arg(args, void *));
            break;
        case 's': {
            const char *string = va_arg(args, const char *);
            if (string == NULL)
                string = "(null)";
            while (*string != '\0')
                putc(*string++);
            break;
        }
        case '%':
            putc('%');
            break;
        default:
            putc('%');
            putc(*format);
            break;
        }

        format++;
    }

    va_end(args);
}
