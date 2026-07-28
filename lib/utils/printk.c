/*
 * Copyright (c) 2023 Victor Wang
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/sys/printk.h>
#include <eas/arch.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* ---- low-level output --------------------------------------------------- */

static inline void emit_char(unsigned char c)
{
    if (c == '\n')
        arch_putchar('\r');
    arch_putchar((char)c);
}

static inline void emit_str_n(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        emit_char((unsigned char)s[i]);
}

static const char g_digits_lower[] = "0123456789abcdef";
static const char g_digits_upper[] = "0123456789ABCDEF";

/* ---- numeric formatting ------------------------------------------------- */

/*
 * Format an unsigned integer into @p buf (right-aligned, least-significant
 * digit last).  Returns the number of digits written.  @p upper selects
 * uppercase hex letters.  @p base must be 8, 10 or 16.
 */
static size_t fmt_uint(char *buf, size_t bufsz,
                       uint64_t value, unsigned int base, bool upper)
{
    const char *digits = upper ? g_digits_upper : g_digits_lower;
    size_t n = 0;

    do {
        if (n >= bufsz)
            break;
        buf[n++] = digits[value % base];
        value /= base;
    } while (value != 0);

    /* reverse in place */
    for (size_t i = 0; i < n / 2; i++) {
        char tmp = buf[i];
        buf[i] = buf[n - 1 - i];
        buf[n - 1 - i] = tmp;
    }
    return n;
}

/*
 * Emit an integer with optional width/padding/alignment.
 *
 *   width      - minimum field width (0 = none)
 *   zero_pad   - pad with '0' instead of ' ' (ignored when left-aligned)
 *   left_align - pad on the right after the number
 *   sign       - '\0' = none, otherwise emitted before the number ('-' or '+')
 */
static void emit_number(uint64_t value, unsigned int base, bool upper,
                        int width, bool zero_pad, bool left_align, char sign)
{
    char buf[32];
    size_t ndigits = fmt_uint(buf, sizeof(buf), value, base, upper);

    size_t prefix_len = (sign != '\0') ? 1 : 0;
    size_t content_len = prefix_len + ndigits;

    if (left_align) {
        if (sign)
            emit_char(sign);
        emit_str_n(buf, ndigits);
        while ((int)content_len < width) {
            emit_char(' ');
            content_len++;
        }
        return;
    }

    /* right-aligned */
    if (zero_pad) {
        if (sign)
            emit_char(sign);
        while ((int)content_len < width) {
            emit_char('0');
            content_len++;
        }
        emit_str_n(buf, ndigits);
    } else {
        while ((int)content_len < width) {
            emit_char(' ');
            content_len++;
        }
        if (sign)
            emit_char(sign);
        emit_str_n(buf, ndigits);
    }
}

static void emit_pointer(const void *ptr)
{
    uintptr_t v = (uintptr_t)ptr;
    emit_char('0');
    emit_char('x');
    /* always print all hex digits of a pointer */
    for (size_t shift = sizeof(v) * 8; shift != 0; shift -= 4)
        emit_char(g_digits_lower[(v >> (shift - 4)) & 0xf]);
}

static void emit_string(const char *s, int width, bool left_align)
{
    if (s == NULL)
        s = "(null)";

    size_t len = 0;
    while (s[len] != '\0')
        len++;

    if (!left_align) {
        while ((int)len < width) {
            emit_char(' ');
            len++;
        }
    }
    emit_str_n(s, len);
    if (left_align) {
        while ((int)len < width) {
            emit_char(' ');
            len++;
        }
    }
}

/* ---- format spec parser ------------------------------------------------- */

/*
 * Parsed conversion specification.  Only the subset useful for a kernel
 * printk is recognised; unsupported flags fall back to sensible defaults.
 */
struct fmt_spec {
    int      width;       /* minimum field width, 0 if none            */
    bool     zero_pad;    /* '0' flag                                  */
    bool     left_align;  /* '-' flag                                  */
    bool     plus;        /* '+' flag (force sign for signed)          */
    bool     space;       /* ' ' flag (space for positive signed)      */
    bool     alt;         /* '#' flag (0x prefix for hex)              */
    char     length;      /* 'h','l','L','z','j', or '\0'              */
    int      length2;     /* second char for 'll'/'hh' (0 if none)     */
    char     conv;        /* conversion character                      */
};

static const char *parse_flags(const char *fmt, struct fmt_spec *s)
{
    for (;; fmt++) {
        switch (*fmt) {
        case '-': s->left_align = true; continue;
        case '0': s->zero_pad   = true; continue;
        case '+': s->plus       = true; continue;
        case ' ': s->space      = true; continue;
        case '#': s->alt        = true; continue;
        }
        break;
    }
    return fmt;
}

static const char *parse_width(const char *fmt, struct fmt_spec *s)
{
    int w = 0;
    while (*fmt >= '0' && *fmt <= '9') {
        w = w * 10 + (*fmt - '0');
        fmt++;
    }
    s->width = w;
    return fmt;
}

static const char *parse_length(const char *fmt, struct fmt_spec *s)
{
    switch (*fmt) {
    case 'h': case 'l': case 'L': case 'z': case 'j': case 't':
        s->length = *fmt++;
        if ((s->length == 'l' && *fmt == 'l') ||
            (s->length == 'h' && *fmt == 'h'))
            s->length2 = *fmt++;
        break;
    }
    return fmt;
}

static const char *parse_spec(const char *fmt, struct fmt_spec *s)
{
    s->width = 0;
    s->zero_pad = false;
    s->left_align = false;
    s->plus = false;
    s->space = false;
    s->alt = false;
    s->length = '\0';
    s->length2 = 0;
    s->conv = '\0';

    fmt = parse_flags(fmt, s);
    fmt = parse_width(fmt, s);
    fmt = parse_length(fmt, s);

    s->conv = *fmt;
    if (*fmt != '\0')
        fmt++;
    return fmt;
}

/*
 * Arg-extraction helpers.  va_list may be an array type on some ABIs
 * (e.g. x86), so we cannot portably pass &args to a helper.  Instead
 * these are macros that expand inline at the call site, operating on
 * the caller's va_list directly.
 */
#define ARG_SIGNED(args, s)                                              \
    ((s)->length == 'l'                                                  \
         ? ((s)->length2 == 'l'                                          \
                ? (int64_t)va_arg(args, long long)                       \
                : (int64_t)va_arg(args, long))                           \
     : (s)->length == 'z'                                                \
         ? (int64_t)va_arg(args, ptrdiff_t)                              \
     : (s)->length == 'j'                                                \
         ? (int64_t)va_arg(args, intmax_t)                               \
     : (s)->length == 't'                                                \
         ? (int64_t)va_arg(args, ptrdiff_t)                              \
         : (int64_t)va_arg(args, int))

#define ARG_UNSIGNED(args, s)                                            \
    ((s)->length == 'l'                                                  \
         ? ((s)->length2 == 'l'                                          \
                ? (uint64_t)va_arg(args, unsigned long long)             \
                : (uint64_t)va_arg(args, unsigned long))                 \
     : (s)->length == 'z'                                                \
         ? (uint64_t)va_arg(args, size_t)                                \
     : (s)->length == 'j'                                                \
         ? (uint64_t)va_arg(args, uintmax_t)                             \
     : (s)->length == 't'                                                \
         ? (uint64_t)va_arg(args, ptrdiff_t)                             \
         : (uint64_t)va_arg(args, unsigned int))

static void emit_hex_prefix(bool upper)
{
    emit_char('0');
    emit_char(upper ? 'X' : 'x');
}

/* ---- vprintk / printk --------------------------------------------------- */

void vprintk(const char *format, va_list args)
{
    if (format == NULL)
        return;

    while (*format != '\0') {
        if (*format != '%') {
            emit_char((unsigned char)*format++);
            continue;
        }

        /* "%%" is a literal percent. */
        if (format[1] == '%') {
            emit_char('%');
            format += 2;
            continue;
        }

        struct fmt_spec s;
        format = parse_spec(format + 1, &s);

        switch (s.conv) {
        case 'd':
        case 'i': {
            int64_t v = ARG_SIGNED(args, &s);
            char sign = '\0';
            uint64_t mag;
            if (v < 0) {
                sign = '-';
                mag = (uint64_t)(-v);
            } else {
                if (s.plus)  sign = '+';
                else if (s.space) sign = ' ';
                mag = (uint64_t)v;
            }
            emit_number(mag, 10, false, s.width,
                        s.zero_pad, s.left_align, sign);
            break;
        }
        case 'u': {
            uint64_t v = ARG_UNSIGNED(args, &s);
            emit_number(v, 10, false, s.width,
                        s.zero_pad, s.left_align, '\0');
            break;
        }
        case 'x':
        case 'X': {
            uint64_t v = ARG_UNSIGNED(args, &s);
            bool upper = (s.conv == 'X');
            if (s.alt && v != 0)
                emit_hex_prefix(upper);
            emit_number(v, 16, upper, s.width,
                        s.zero_pad, s.left_align, '\0');
            break;
        }
        case 'o': {
            uint64_t v = ARG_UNSIGNED(args, &s);
            if (s.alt && v != 0)
                emit_char('0');
            emit_number(v, 8, false, s.width,
                        s.zero_pad, s.left_align, '\0');
            break;
        }
        case 'p': {
            void *p = va_arg(args, void *);
            emit_pointer(p);
            break;
        }
        case 'c': {
            int c = va_arg(args, int);
            if (!s.left_align) {
                for (int i = 1; i < s.width; i++)
                    emit_char(' ');
            }
            emit_char((unsigned char)c);
            if (s.left_align) {
                for (int i = 1; i < s.width; i++)
                    emit_char(' ');
            }
            break;
        }
        case 's': {
            const char *str = va_arg(args, const char *);
            emit_string(str, s.width, s.left_align);
            break;
        }
        case '\0':
            /* trailing '%' with no conversion char */
            emit_char('%');
            return;
        default:
            /* unknown conversion: emit verbatim */
            emit_char('%');
            emit_char((unsigned char)s.conv);
            break;
        }
    }
}

void printk(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vprintk(format, args);
    va_end(args);
}
