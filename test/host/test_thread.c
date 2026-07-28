#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <eas/clock.h>
#include <eas/sched.h>
#include <eas/thread.h>
#include "../kernel/include/kclock.h"
#include "../kernel/include/kthread.h"
#include "../kernel/include/ksched.h"
#include "../kernel/include/ktimer.h"

static struct eas_thread threads[3];
static char stacks[3][4096];
static bool in_isr;

bool arch_in_isr(void)
{
    return in_isr;
}

static void worker(void *arg)
{
    (void)arg;
}

static void process_ticks(eas_tick_t ticks)
{
    eas_tick_inc(ticks);
    eas_timer_process(eas_tick_get());
}

static void test_sleep_blocks_and_wakes(struct eas_thread *high,
                                        struct eas_thread *medium)
{
    eas_tick_t start = eas_tick_get();
    eas_tick_t duration = EAS_MS_TO_TICKS(25);

    assert(duration > 1);
    assert(g_current_thread == high);

    eas_thread_sleep(25);

    assert(g_current_thread == medium);
    assert(!ksched_thread_is_ready(high));
    assert(high->expire_ticks == start + duration);

    process_ticks(duration - 1);
    assert(g_current_thread == medium);
    assert(!ksched_thread_is_ready(high));

    process_ticks(1);
    assert(g_current_thread == high);
    assert(ksched_thread_is_ready(high));
}

static void test_sleepers_wake_by_deadline(struct eas_thread *high,
                                            struct eas_thread *medium,
                                            struct eas_thread *low)
{
    eas_tick_t start = eas_tick_get();
    eas_tick_t high_duration = EAS_MS_TO_TICKS(50);
    eas_tick_t medium_duration = EAS_MS_TO_TICKS(20);

    assert(high_duration > medium_duration);

    eas_thread_sleep(50);
    assert(g_current_thread == medium);
    assert(high->expire_ticks == start + high_duration);

    eas_thread_sleep(20);
    assert(g_current_thread == low);
    assert(medium->expire_ticks == start + medium_duration);

    process_ticks(medium_duration - 1);
    assert(g_current_thread == low);
    assert(!ksched_thread_is_ready(high));
    assert(!ksched_thread_is_ready(medium));

    process_ticks(1);
    assert(g_current_thread == medium);
    assert(!ksched_thread_is_ready(high));
    assert(ksched_thread_is_ready(medium));

    process_ticks(high_duration - medium_duration);
    assert(g_current_thread == high);
    assert(ksched_thread_is_ready(high));
}

static void test_sleep_zero_yields_without_blocking(struct eas_thread *current)
{
    eas_tick_t expire_ticks = current->expire_ticks;

    eas_thread_sleep(0);

    assert(g_current_thread == current);
    assert(ksched_thread_is_ready(current));
    assert(current->expire_ticks == expire_ticks);
}

static void test_sleep_rejected_while_scheduler_locked(
    struct eas_thread *current)
{
    eas_tick_t expire_ticks = current->expire_ticks;

    eas_sched_lock();
    eas_thread_sleep(10);

    assert(g_current_thread == current);
    assert(ksched_thread_is_ready(current));
    assert(current->expire_ticks == expire_ticks);

    eas_sched_unlock();
}

static void test_sleep_rejected_in_isr(struct eas_thread *current)
{
    eas_tick_t expire_ticks = current->expire_ticks;

    in_isr = true;
    eas_thread_sleep(10);
    in_isr = false;

    assert(g_current_thread == current);
    assert(ksched_thread_is_ready(current));
    assert(current->expire_ticks == expire_ticks);
}

static void test_only_thread_sleeps_until_deadline(struct eas_thread *current,
                                                    struct eas_thread *other1,
                                                    struct eas_thread *other2)
{
    eas_tick_t duration = EAS_MS_TO_TICKS(1);

    assert(duration > 0);

    ksched_remove_from_ready(other1);
    ksched_remove_from_ready(other2);
    eas_thread_sleep(1);

    assert(g_current_thread == g_idle_thread);
    assert(!ksched_thread_is_ready(current));

    process_ticks(duration);
    assert(g_current_thread == current);
    assert(ksched_thread_is_ready(current));
}

int main(void)
{
    eas_kernel_init();

    struct eas_thread *low = eas_thread_create(
        &threads[0], "low", 10, stacks[0], sizeof(stacks[0]), worker, NULL);
    struct eas_thread *high = eas_thread_create(
        &threads[1], "high", 30, stacks[1], sizeof(stacks[1]), worker, NULL);
    struct eas_thread *medium = eas_thread_create(
        &threads[2], "medium", 20, stacks[2], sizeof(stacks[2]), worker, NULL);

    assert(low != NULL);
    assert(high != NULL);
    assert(medium != NULL);
    assert(ksched_pick_next() == high);

    g_current_thread = NULL;
    eas_sched_yield();
    assert(g_current_thread == high);

    test_sleep_blocks_and_wakes(high, medium);
    test_sleepers_wake_by_deadline(high, medium, low);
    test_sleep_zero_yields_without_blocking(high);
    test_sleep_rejected_while_scheduler_locked(high);
    test_sleep_rejected_in_isr(high);
    test_only_thread_sleeps_until_deadline(high, medium, low);

    ksched_remove_from_ready(high);
    assert(ksched_pick_next() == g_idle_thread);

    puts("All thread sleep tests passed.");
    return 0;
}
