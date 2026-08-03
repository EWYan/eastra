/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Target-side thread / scheduler tests (part of test_kernel)
 *
 * Runs on the real board under the live scheduler and timer.  Invoked
 * as part of the "test_kernel" shell command.
 *
 * Unlike the host test (which drives the clock manually and inspects
 * scheduler state directly), this version creates worker threads that
 * observe and record outcomes, then prints PASS / FAIL lines.
 */

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/sys/printk.h>
#include <eas/sched.h>

#include <stdint.h>
#include <string.h>

#include <eas/kernel.h>
#include <ksched.h>

#include "test_kernel.h"

EAS_TEST_DEFINE_COUNTER();

/* ---- sleep wakes after the requested duration -------------------------- */

static struct eas_thread sleep_test_thread;
static char sleep_test_stack[2048];

struct sleep_ctx {
    eas_tick_t start;
    eas_tick_t elapsed;
    volatile int done;
};

static void sleep_worker(void *arg)
{
    struct sleep_ctx *ctx = arg;

    ctx->start = eas_tick_get();
    eas_thread_sleep(50);
    ctx->elapsed = eas_tick_get() - ctx->start;
    ctx->done    = 1;

    for (;;)
        eas_thread_sleep(1000);
}

static void test_sleep_wakes_after_duration(void)
{
    static struct sleep_ctx ctx;

    memset(&ctx, 0, sizeof(ctx));
    eas_thread_create(&sleep_test_thread, "sleep_t", 5, sleep_test_stack, sizeof(sleep_test_stack),
                      sleep_worker, &ctx);

    /* Wait for the worker to report done (it sleeps 50ms). */
    eas_tick_t deadline = eas_tick_get() + EAS_MS_TO_TICKS(200);
    while (!ctx.done && (int32_t)(eas_tick_get() - deadline) < 0)
        eas_thread_sleep(10);

    eas_tick_t min_ticks = EAS_MS_TO_TICKS(50);

    TEST_ASSERT_TRUE(ctx.done, "sleep worker did not wake within 200ms");
    TEST_ASSERT_GE(ctx.elapsed, min_ticks, "sleep woke too early");

    printk("  sleep wakes after duration: elapsed=%d ticks (min %d)\n", (int)ctx.elapsed,
           (int)min_ticks);

    ksched_remove_from_ready(&sleep_test_thread);
}

/* ---- sleep(0) yields without blocking ---------------------------------- */

static void test_sleep_zero_yields(void)
{
    eas_tick_t before = eas_tick_get();

    eas_thread_sleep(0);

    /* sleep(0) should return quickly (at most a few ticks of yield). */
    eas_tick_t elapsed = eas_tick_get() - before;
    TEST_ASSERT_LE(elapsed, 2, "sleep(0) blocked too long");

    printk("  sleep(0) yields: elapsed=%d ticks\n", (int)elapsed);
}

/* ---- priority ordering ------------------------------------------------- */

static struct eas_thread prio_threads[3];
static char prio_stacks[3][2048];

struct prio_ctx {
    int order[3];
    int idx;
};

static void prio_worker(void *arg)
{
    struct prio_ctx *ctx = arg;
    int slot             = ctx->idx++;
    ctx->order[slot]     = (int)(eas_thread_current() - prio_threads);

    for (;;)
        eas_thread_sleep(1000);
}

static void test_priority_ordering(void)
{
    static struct prio_ctx ctx;

    memset(&ctx, 0, sizeof(ctx));

    /* Create low (10), high (30), medium (20) -- creation order is
     * deliberately scrambled; the scheduler must run high first.
     * Hold the scheduler lock across creation so the preemption point
     * in eas_thread_create() does not run a higher-priority thread
     * before all three are ready: the test asserts the run order of
     * fully-created threads, not interleaved creation. */
    eas_sched_lock();
    eas_thread_create(&prio_threads[2], "p_low", 10, prio_stacks[2], sizeof(prio_stacks[2]),
                      prio_worker, &ctx);
    eas_thread_create(&prio_threads[0], "p_high", 30, prio_stacks[0], sizeof(prio_stacks[0]),
                      prio_worker, &ctx);
    eas_thread_create(&prio_threads[1], "p_medium", 20, prio_stacks[1], sizeof(prio_stacks[1]),
                      prio_worker, &ctx);
    eas_sched_unlock();

    /* Let them run one round each. */
    eas_thread_sleep(20);

    TEST_ASSERT_EQ(ctx.order[0], 0, "high-priority did not run first");
    TEST_ASSERT_EQ(ctx.order[1], 1, "medium-priority did not run second");
    TEST_ASSERT_EQ(ctx.order[2], 2, "low-priority did not run third");

    printk("  priority ordering: %d %d %d\n", ctx.order[0], ctx.order[1], ctx.order[2]);

    for (int i = 0; i < 3; i++)
        ksched_remove_from_ready(&prio_threads[i]);
}

/* ---- suite entry ------------------------------------------------------- */

int test_thread_run(void)
{
    EAS_TEST_RESET();
    printk("\n[test_thread] running...\n");

    test_sleep_wakes_after_duration();
    test_sleep_zero_yields();
    test_priority_ordering();

    if (EAS_TEST_FAILURES() == 0)
        printk("[test_thread] ALL PASSED\n");
    else
        printk("[test_thread] %d FAILURE(S)\n", EAS_TEST_FAILURES());

    return EAS_TEST_FAILURES();
}
