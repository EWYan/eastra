/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief "test_kernel" shell command -- run every target-side kernel test
 *
 * Single shell entry point that runs all kernel test suites (thread,
 * sem, mm, sched, mutex, event) in turn.  Each suite prints its own
 * progress and per-check PASS/FAIL lines; this file owns the shared
 * g_failures counter, resets it to zero, calls every suite, and prints
 * the grand total.
 */

#include <eas/shell.h>
#include <eas/sys/printk.h>

#include "test_kernel.h"

int g_failures;

static void test_kernel_cmd(struct eas_shell_cmd *self,
                            uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    g_failures = 0;
    printk("\n[test_kernel] running all kernel tests...\n");

    test_thread_run();
    test_sem_run();
    test_mm_run();
    test_sched_run();
    test_mutex_run();
    test_event_run();

    if (g_failures == 0)
        printk("\n[test_kernel] ALL PASSED\n");
    else
        printk("\n[test_kernel] %d FAILURE(S)\n", g_failures);
}

EAS_SHELL_CMD_ADD(test_kernel, test_kernel_cmd,
                  "run all kernel tests on target");
