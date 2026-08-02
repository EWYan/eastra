/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Non-fatal assertion macros for eastra tests
 *
 * A small assertion toolkit usable by both host-side and target-side
 * tests.  All macros are non-fatal: a failed assertion increments a
 * caller-supplied failure counter and continues, so a run reports every
 * failure rather than aborting at the first.  This is the opposite of
 * standard assert() (which calls abort()) and is deliberate -- on a
 * target with no debugger, seeing all failures in one shell run is far
 * more useful than stopping at the first.
 *
 * Each failed assertion prints a diagnostic line via printk():
 *
 *   FAIL: <msg> (expected <exp>, actual <act>)
 *
 * Usage: every translation unit that uses these macros must define an
 * int variable named TEST_FAILURES (or pass a custom counter via the
 * _WITH variants).  The typical pattern is one file-scope
 *
 *   static int TEST_FAILURES;
 *
 * per test file, reset to 0 before the first assertion and printed as
 * a pass/fail summary at the end of the suite.  Multiple files sharing
 * one counter can instead declare it extern in a project header.
 *
 * Macro list
 * ----------
 *   TEST_CHECK(cond, msg)            generic boolean check
 *   TEST_ASSERT_TRUE(cond, msg)      alias for TEST_CHECK
 *   TEST_ASSERT_FALSE(cond, msg)     assert cond is false
 *   TEST_ASSERT_EQ(a, b, msg)        a == b
 *   TEST_ASSERT_NE(a, b, msg)        a != b
 *   TEST_ASSERT_GT(a, b, msg)        a >  b
 *   TEST_ASSERT_GE(a, b, msg)        a >= b
 *   TEST_ASSERT_LT(a, b, msg)        a <  b
 *   TEST_ASSERT_LE(a, b, msg)        a <= b
 *   TEST_ASSERT_NOT_NULL(ptr, msg)   ptr != NULL
 *   TEST_ASSERT_NULL(ptr, msg)       ptr == NULL
 *
 * The comparison macros accept any integer or pointer type; the values
 * are narrowed to long via _Generic so they print uniformly with %ld.
 */

#ifndef EAS_TEST_ASSERT_H
#define EAS_TEST_ASSERT_H

#include <eas/sys/printk.h>

/*
 * Failure counter.  Each TU that uses these macros must provide this
 * symbol (file-scope static or extern).  Keeping it a plain global
 * rather than a macro argument keeps the call sites readable.
 */
extern int TEST_FAILURES;

/* ---- Helpers -------------------------------------------------------------*/

/* Narrow an integer-or-pointer value to long for uniform printing.
 * Pointers are handled explicitly so the default arm only sees
 * integers (avoiding implicit pointer->int warnings on hosts where
 * long is narrower than a pointer). */
#define _TEST_VAL(v) _Generic((v),                                  \
    default:      (long)(v),                                        \
    void *:       (long)(intptr_t)(v),                              \
    const void *: (long)(intptr_t)(v))

/* ---- Generic boolean check ----------------------------------------------*/

#define TEST_CHECK(cond, msg)                                        \
    do {                                                             \
        if (!(cond)) {                                               \
            printk("  FAIL: %s (cond: %s)\n", msg, #cond);          \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_TRUE(cond, msg)  TEST_CHECK(cond, msg)

#define TEST_ASSERT_FALSE(cond, msg)                                 \
    do {                                                             \
        if (cond) {                                                  \
            printk("  FAIL: %s (expected false: %s)\n", msg, #cond);\
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

/* ---- Value comparisons --------------------------------------------------*
 * Each prints "FAIL: <msg> (expected <b>, actual <a>)" on mismatch, so
 * you immediately see both sides without digging through code. */

#define TEST_ASSERT_EQ(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a == _b)) {                                           \
            printk("  FAIL: %s (expected %ld, actual %ld)\n",       \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_NE(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a != _b)) {                                           \
            printk("  FAIL: %s (expected != %ld, actual %ld)\n",    \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_GT(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a > _b)) {                                            \
            printk("  FAIL: %s (expected > %ld, actual %ld)\n",     \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_GE(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a >= _b)) {                                           \
            printk("  FAIL: %s (expected >= %ld, actual %ld)\n",    \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_LT(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a < _b)) {                                            \
            printk("  FAIL: %s (expected < %ld, actual %ld)\n",     \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_LE(a, b, msg)                                    \
    do {                                                             \
        long _a = _TEST_VAL(a);                                      \
        long _b = _TEST_VAL(b);                                      \
        if (!(_a <= _b)) {                                           \
            printk("  FAIL: %s (expected <= %ld, actual %ld)\n",    \
                   msg, _b, _a);                                     \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

/* ---- Pointer null-ness --------------------------------------------------*/

#define TEST_ASSERT_NOT_NULL(ptr, msg)                               \
    do {                                                             \
        const void *_p = (const void *)(ptr);                        \
        if (_p == NULL) {                                            \
            printk("  FAIL: %s (expected non-NULL)\n", msg);        \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#define TEST_ASSERT_NULL(ptr, msg)                                   \
    do {                                                             \
        const void *_p = (const void *)(ptr);                        \
        if (_p != NULL) {                                            \
            printk("  FAIL: %s (expected NULL, actual %p)\n",       \
                   msg, _p);                                         \
            TEST_FAILURES++;                                         \
        }                                                            \
    } while (0)

#endif /* EAS_TEST_ASSERT_H */
