/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Target-side kernel test suites (single "test_kernel" command)
 *
 * Every test_*.c file in this directory contributes a test suite
 * (a function named test_<suite>_run) that the single "test_kernel"
 * shell command calls in turn.  All suites share one failure counter
 * (TEST_FAILURES, declared in test/test_assert.h) so the final tally
 * reflects every assertion across every suite.
 */

#ifndef TEST_TARGET_KERNEL_TEST_KERNEL_H
#define TEST_TARGET_KERNEL_TEST_KERNEL_H

/*
 * Pull in the non-fatal assertion macros (TEST_CHECK / TEST_ASSERT_*).
 * test_kernel.c defines the shared int TEST_FAILURES that the macros
 * increment; the run functions read it for their per-suite summary.
 */
#include "test_assert.h"

/* One per test_*.c file.  Prints its own "[test_<suite>] running..."
 * header and per-check lines; does not reset TEST_FAILURES. */
void test_thread_run(void);
void test_sem_run(void);
void test_mm_run(void);
void test_sched_run(void);
void test_mutex_run(void);
void test_event_run(void);

#endif /* TEST_TARGET_KERNEL_TEST_KERNEL_H */
