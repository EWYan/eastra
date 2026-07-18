/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Compiler attributes
 *
 * Provides attributes that are needed across the codebase but are not
 * part of standard C.  Kept separate so low-level code (libc, mm) can
 * include it without pulling in kernel headers.
 */

#ifndef EAS_COMPILER_H
#define EAS_COMPILER_H

/**
 * @def eas_no_builtin(fn)
 *
 * Prevent GCC from recognizing loop patterns inside a function and
 * rewriting them as calls to @p fn (e.g. a byte-fill loop turning into
 * a self-referential memset call, causing infinite recursion).
 *
 * This attribute must be applied to every libc function that implements
 * a compiler-known builtin (memset, memcpy, memmove, memcmp, strlen...).
 *
 * On clang we use the finer-grained @c no_builtin("fn").  On GCC < 4.6
 * the attribute is unavailable; we fall back to a file-scope pragma by
 * disabling tree-loop-distribute-patterns for the whole TU, applied via
 * the @c -ffreestanding flag in the build system instead.
 */
#if defined(__clang__)
#  define eas_no_builtin(fn) __attribute__((no_builtin(fn)))
#elif defined(__GNUC__) && \
    ((__GNUC__ > 4) || (__GNUC__ == 4 && __GNUC_MINOR__ >= 6))
#  define eas_no_builtin(fn) \
      __attribute__((__optimize__("-fno-tree-loop-distribute-patterns")))
#else
#  define eas_no_builtin(fn)
#endif

/**
 * @def eas_restrict
 *
 * C99 @c restrict keyword, portably spelled.  Used in string function
 * prototypes to match <string.h> semantics.
 */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#  define eas_restrict restrict
#elif defined(__GNUC__)
#  define eas_restrict __restrict__
#else
#  define eas_restrict
#endif

#endif /* EAS_COMPILER_H */
