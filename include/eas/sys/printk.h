/*
 * Copyright (c) 2023 Victor Wang
 * Copyright (c) 2026 eastra contributors
 */

#ifndef EAS_SYS_PRINTK_H
#define EAS_SYS_PRINTK_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Kernel formatted output (printf subset).
 *
 * Supported conversions: d/i, u, x, X, o, c, s, p, %.
 * Length modifiers: l, ll, h, hh, z, j, t.
 * Flags: '-' (left align), '0' (zero pad), '+' (force sign),
 *        ' ' (space for positive), '#' (alternate form, e.g. 0x).
 * Field width is supported; precision is not.
 * Floating point is not supported.
 *
 * @param format  printf-style format string (may be NULL, no-op).
 */
void printk(const char *format, ...);

/**
 * @brief va_list variant of printk().
 *
 * @param format  printf-style format string (may be NULL, no-op).
 * @param args    Variadic argument list.
 */
void vprintk(const char *format, va_list args);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SYS_PRINTK_H */
