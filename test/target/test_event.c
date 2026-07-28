/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Target-side event-group tests (shell command)
 *
 * Runs on the real qemu_riscv64 board.  Invoked as "test_event".
 * Exercises eas_event with real threads:
 *
 *   - init / set / wait (OR and AND)
 *   - CLEAR consumes matched bits
 *   - blocking wait woken by a setter thread
 *   - multiple waiters woken by a single set
 *   - timeout
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

#include <eas/clock.h>
#include <eas/event.h>
#include <eas/sched.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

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

/* ---- non-blocking tests ------------------------------------------------- */

static void test_init_set_wait_or(void)
{
    struct eas_event e;
    TEST_CHECK(eas_event_init(&e) == 0, "init failed");
    TEST_CHECK(e.event_flag == 0, "init flag nonzero");

    TEST_CHECK(eas_event_set(&e, 0x2, EAS_EVENT_OR) == 0, "set failed");
    TEST_CHECK(e.event_flag == 0x2, "flag != 0x2 after set");

    uint32_t cur = 0;
    TEST_CHECK(eas_event_wait(&e, 0x2, EAS_EVENT_OR, &cur,
                              EAS_EVENT_NO_WAIT) == 0, "wait OR failed");
    TEST_CHECK(cur == 0x2, "current_event != 0x2");

    printk("  init/set/wait OR OK\n");
}

static void test_wait_and(void)
{
    struct eas_event e;
    eas_event_init(&e);
    e.event_flag = 0x3;

    TEST_CHECK(eas_event_wait(&e, 0x1 | 0x2, EAS_EVENT_AND, NULL,
                              EAS_EVENT_NO_WAIT) == 0, "wait AND failed");

    e.event_flag = 0x1;
    TEST_CHECK(eas_event_wait(&e, 0x1 | 0x2, EAS_EVENT_AND, NULL,
                              EAS_EVENT_NO_WAIT) == EINVAL,
               "wait AND partial should fail");

    printk("  wait AND OK\n");
}

static void test_wait_clear(void)
{
    struct eas_event e;
    eas_event_init(&e);
    e.event_flag = 0x7;

    TEST_CHECK(eas_event_wait(&e, 0x2, EAS_EVENT_OR | EAS_EVENT_CLEAR,
                              NULL, EAS_EVENT_NO_WAIT) == 0,
               "wait OR|CLEAR failed");
    TEST_CHECK(e.event_flag == 0x5, "flag not cleared after OR|CLEAR");

    e.event_flag = 0x7;
    TEST_CHECK(eas_event_wait(&e, 0x1 | 0x4, EAS_EVENT_AND | EAS_EVENT_CLEAR,
                              NULL, EAS_EVENT_NO_WAIT) == 0,
               "wait AND|CLEAR failed");
    TEST_CHECK(e.event_flag == 0x2, "flag not cleared after AND|CLEAR");

    printk("  wait CLEAR OK\n");
}

/* ---- blocking hand-off -------------------------------------------------- */

static struct eas_event handoff_ev;
static struct eas_thread  setter_thread;
static char               setter_stack[2048];
static struct eas_thread  waiter_thread;
static char               waiter_stack[2048];
static volatile int       waiter_done;

static void waiter_worker(void *arg)
{
    (void)arg;
    int ret = eas_event_wait(&handoff_ev, 0x1, EAS_EVENT_OR, NULL,
                             EAS_EVENT_WAIT_FOREVER);
    waiter_done = (ret == 0) ? 1 : -1;
    for (;;)
        eas_thread_sleep(1000);
}

static void setter_worker(void *arg)
{
    (void)arg;
    eas_thread_sleep(20);
    eas_event_set(&handoff_ev, 0x1, EAS_EVENT_OR);
    for (;;)
        eas_thread_sleep(1000);
}

static void test_blocking_wait_and_set(void)
{
    waiter_done = 0;
    eas_event_init(&handoff_ev);

    eas_thread_create(&waiter_thread, "ev_w", 20,
                      waiter_stack, sizeof(waiter_stack),
                      waiter_worker, NULL);
    eas_thread_create(&setter_thread, "ev_s", 15,
                      setter_stack, sizeof(setter_stack),
                      setter_worker, NULL);

    eas_tick_t deadline = eas_tick_get() + EAS_MS_TO_TICKS(300);
    while (!waiter_done && (int32_t)(eas_tick_get() - deadline) < 0)
        eas_thread_sleep(10);

    TEST_CHECK(waiter_done == 1, "waiter not woken by setter");

    ksched_remove_from_ready(&waiter_thread);
    ksched_remove_from_ready(&setter_thread);
    printk("  blocking wait/set OK\n");
}

/* ---- multiple waiters --------------------------------------------------- */

static struct eas_event multi_ev;
static struct eas_thread multi_waiters[3];
static char              multi_stacks[3][2048];
static struct eas_thread multi_setter;
static char              multi_setter_stack[2048];
static volatile int      multi_done[3];

static void multi_waiter_worker(void *arg)
{
    int idx = (int)(intptr_t)arg;
    uint32_t bits = (idx == 0) ? 0x1 : (idx == 1 ? 0x2 : 0x4);
    int ret = eas_event_wait(&multi_ev, bits, EAS_EVENT_OR, NULL,
                             EAS_EVENT_WAIT_FOREVER);
    multi_done[idx] = (ret == 0) ? 1 : -1;
    for (;;)
        eas_thread_sleep(1000);
}

static void multi_setter_worker(void *arg)
{
    (void)arg;
    eas_thread_sleep(20);
    /* Set all three bits at once. */
    eas_event_set(&multi_ev, 0x7, EAS_EVENT_OR);
    for (;;)
        eas_thread_sleep(1000);
}

static void test_multiple_waiters(void)
{
    for (int i = 0; i < 3; i++)
        multi_done[i] = 0;
    eas_event_init(&multi_ev);

    for (int i = 0; i < 3; i++)
        eas_thread_create(&multi_waiters[i], "ev_m", 20,
                          multi_stacks[i], sizeof(multi_stacks[i]),
                          multi_waiter_worker, (void *)(intptr_t)i);
    eas_thread_create(&multi_setter, "ev_ms", 15,
                      multi_setter_stack, sizeof(multi_setter_stack),
                      multi_setter_worker, NULL);

    eas_tick_t deadline = eas_tick_get() + EAS_MS_TO_TICKS(300);
    while (!(multi_done[0] && multi_done[1] && multi_done[2]) &&
           (int32_t)(eas_tick_get() - deadline) < 0)
        eas_thread_sleep(10);

    TEST_CHECK(multi_done[0] == 1, "waiter 0 not woken");
    TEST_CHECK(multi_done[1] == 1, "waiter 1 not woken");
    TEST_CHECK(multi_done[2] == 1, "waiter 2 not woken");

    for (int i = 0; i < 3; i++)
        ksched_remove_from_ready(&multi_waiters[i]);
    ksched_remove_from_ready(&multi_setter);
    printk("  multiple waiters OK\n");
}

/* ---- timeout ------------------------------------------------------------ */

static struct eas_event timeout_ev;
static struct eas_thread timeout_thread;
static char              timeout_stack[2048];
static volatile int      timeout_ret;

static void timeout_worker(void *arg)
{
    (void)arg;
    timeout_ret = eas_event_wait(&timeout_ev, 0x1, EAS_EVENT_OR, NULL,
                                 EAS_MS_TO_TICKS(50));
    for (;;)
        eas_thread_sleep(1000);
}

static void test_wait_timeout(void)
{
    timeout_ret = 0;
    eas_event_init(&timeout_ev);

    eas_thread_create(&timeout_thread, "ev_t", 20,
                      timeout_stack, sizeof(timeout_stack),
                      timeout_worker, NULL);

    /* Nobody sets the bit; the waiter must time out. */
    eas_tick_t deadline = eas_tick_get() + EAS_MS_TO_TICKS(300);
    while (timeout_ret == 0 && (int32_t)(eas_tick_get() - deadline) < 0)
        eas_thread_sleep(10);

    TEST_CHECK(timeout_ret == ETIMEDOUT, "wait did not time out");

    ksched_remove_from_ready(&timeout_thread);
    printk("  wait timeout OK\n");
}

/* ---- shell entry ------------------------------------------------------- */

static void test_event_cmd(struct eas_shell_cmd *self,
                           uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    g_failures = 0;
    printk("\n[test_event] running...\n");

    test_init_set_wait_or();
    test_wait_and();
    test_wait_clear();
    test_blocking_wait_and_set();
    test_multiple_waiters();
    test_wait_timeout();

    if (g_failures == 0)
        printk("[test_event] ALL PASSED\n");
    else
        printk("[test_event] %d FAILURE(S)\n", g_failures);
}

EAS_SHELL_CMD_ADD(test_event, test_event_cmd,
                  "run event-group tests on target");
