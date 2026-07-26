/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Target-side semaphore tests (shell command)
 *
 * Runs on the real qemu_riscv64 board.  Invoked from the shell as
 * "test_sem".
 *
 * Most of the non-blocking paths (init, take with count, give, limit)
 * work identically on host and target.  The ISR-rejection and
 * blocking/timeout paths are adapted for the live scheduler:
 *
 *   - ISR rejection is skipped (we cannot fake ISR context on target).
 *   - Blocking is tested with real producer/consumer threads.
 */

#include <eas/shell.h>
#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/semphore.h>
#include <eas/sys/printk.h>
#include <eas/sched.h>

#include <stdint.h>
#include <string.h>

#include "../../kernel/include/kthread.h"
#include "../../kernel/include/ksched.h"

static int g_failures;

#define TEST_CHECK(cond, msg)                                  \
    do {                                                       \
        if (!(cond)) {                                         \
            printk("  FAIL: %s\n", msg);                       \
            g_failures++;                                      \
        }                                                      \
    } while (0)

/* ---- non-blocking tests (same as host) --------------------------------- */

static void test_init_sets_count_and_limit(void)
{
    struct eas_sem sem;

    TEST_CHECK(eas_sem_init(&sem, 2, 5) == 0, "init returned error");
    TEST_CHECK(sem.count == 2, "init count wrong");
    TEST_CHECK(sem.limit == 5, "init limit wrong");

    printk("  init OK\n");
}

static void test_take_with_available_count(void)
{
    struct eas_sem sem;

    eas_sem_init(&sem, 3, 10);

    TEST_CHECK(eas_sem_take(&sem, EAS_SEM_NO_WAIT) == 0, "take 1 failed");
    TEST_CHECK(sem.count == 2, "count after take 1");

    TEST_CHECK(eas_sem_take(&sem, EAS_SEM_NO_WAIT) == 0, "take 2 failed");
    TEST_CHECK(sem.count == 1, "count after take 2");

    printk("  take with available count OK\n");
}

static void test_take_no_wait_when_empty(void)
{
    struct eas_sem sem;

    eas_sem_init(&sem, 0, 10);

    int ret = eas_sem_take(&sem, EAS_SEM_NO_WAIT);
    TEST_CHECK(ret != 0, "take NO_WAIT on empty succeeded");
    TEST_CHECK(sem.count == 0, "count changed on failed take");

    printk("  take NO_WAIT when empty OK\n");
}

static void test_give_increments_count(void)
{
    struct eas_sem sem;

    eas_sem_init(&sem, 0, 10);

    TEST_CHECK(eas_sem_give(&sem) == 0, "give 1 failed");
    TEST_CHECK(sem.count == 1, "count after give 1");

    TEST_CHECK(eas_sem_give(&sem) == 0, "give 2 failed");
    TEST_CHECK(sem.count == 2, "count after give 2");

    printk("  give increments OK\n");
}

static void test_give_at_limit(void)
{
    struct eas_sem sem;

    eas_sem_init(&sem, 5, 5);

    TEST_CHECK(eas_sem_give(&sem) != 0, "give at limit succeeded");
    TEST_CHECK(sem.count == 5, "count changed at limit");

    TEST_CHECK(eas_sem_give_all(&sem) != 0, "give_all at limit succeeded");
    TEST_CHECK(sem.count == 5, "count changed by give_all at limit");

    printk("  give at limit OK\n");
}

/* ---- blocking test with real threads ----------------------------------- */

static struct eas_thread sem_consumer_thread;
static char sem_consumer_stack[2048];
static struct eas_thread sem_producer_thread;
static char sem_producer_stack[2048];

struct blocking_ctx {
    struct eas_sem sem;
    volatile int consumed;
    volatile int done;
};

static void consumer_worker(void *arg)
{
    struct blocking_ctx *ctx = arg;

    eas_sem_take(&ctx->sem, EAS_SEM_WAIT_FOREVER);
    ctx->consumed = 1;

    for (;;)
        eas_thread_sleep(1000);
}

static void producer_worker(void *arg)
{
    struct blocking_ctx *ctx = arg;

    eas_thread_sleep(20);
    eas_sem_give(&ctx->sem);
    ctx->done = 1;

    for (;;)
        eas_thread_sleep(1000);
}

static void test_blocking_take_and_give(void)
{
    static struct blocking_ctx ctx;

    memset(&ctx, 0, sizeof(ctx));
    eas_sem_init(&ctx.sem, 0, 10);

    eas_thread_create(&sem_consumer_thread, "sem_c", 5,
                      sem_consumer_stack, sizeof(sem_consumer_stack),
                      consumer_worker, &ctx);
    eas_thread_create(&sem_producer_thread, "sem_p", 6,
                      sem_producer_stack, sizeof(sem_producer_stack),
                      producer_worker, &ctx);

    /* Wait up to 200ms for the producer to give and consumer to wake. */
    eas_tick_t deadline = eas_tick_get() + EAS_MS_TO_TICKS(200);
    while (!ctx.consumed && (int32_t)(eas_tick_get() - deadline) < 0)
        eas_thread_sleep(10);

    TEST_CHECK(ctx.done, "producer did not run");
    TEST_CHECK(ctx.consumed, "consumer did not wake after give");

    printk("  blocking take/give OK\n");

    ksched_remove_from_ready(&sem_consumer_thread);
    ksched_remove_from_ready(&sem_producer_thread);
}

/* ---- shell entry ------------------------------------------------------- */

static void test_sem_cmd(struct eas_shell_cmd *self,
                         uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    g_failures = 0;
    printk("\n[test_sem] running...\n");

    test_init_sets_count_and_limit();
    test_take_with_available_count();
    test_take_no_wait_when_empty();
    test_give_increments_count();
    test_give_at_limit();
    test_blocking_take_and_give();

    if (g_failures == 0)
        printk("[test_sem] ALL PASSED\n");
    else
        printk("[test_sem] %d FAILURE(S)\n", g_failures);
}

EAS_SHELL_CMD_ADD(test_sem, test_sem_cmd,
                  "run semaphore tests on target");
