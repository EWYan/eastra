/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Shared state for the target-side kernel test suites
 *
 * Every test_*.c file in this directory contributes a test suite
 * (a function named test_<suite>_run) that the single "test_kernel"
 * shell command calls in turn.  All suites share one failure counter
 * (g_failures) and the TEST_CHECK macro so the final tally reflects
 * every assertion across every suite.
 */

#ifndef TEST_TARGET_KERNEL_TEST_KERNEL_H
#define TEST_TARGET_KERNEL_TEST_KERNEL_H

#include <eas/sys/printk.h>

/* Global failure counter, defined in test_kernel.c.  Each suite
 * inherits the running total; test_kernel_cmd resets it to zero before
 * the first suite runs. */
extern int g_failures;

#define TEST_CHECK(cond, msg)                                  \
    do {                                                       \
        if (!(cond)) {                                         \
            printk("  FAIL: %s\n", msg);                       \
            g_failures++;                                      \
        }                                                      \
    } while (0)

/* One per test_*.c file.  Prints its own "[test_<suite>] running..."
 * header and per-check lines; does not reset g_failures. */
void test_thread_run(void);
void test_sem_run(void);
void test_mm_run(void);
void test_sched_run(void);
void test_mutex_run(void);
void test_event_run(void);

#endif /* TEST_TARGET_KERNEL_TEST_KERNEL_H */
