/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Message queue implementation
 *
 * Fixed-size circular buffer with two wait queues (send_waiters for
 * producers blocked on a full queue, recv_waiters for consumers
 * blocked on an empty queue).  No semaphores are used -- a @c used
 * counter tracks the message count and blocking/waking is done
 * directly via mlist + ksched_wakeup, matching the pattern in sem.c
 * and event.c.
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <eas/arch.h>
#include <eas/clock.h>
#include <eas/mlist.h>
#include <eas/msgq.h>
#include <eas/thread.h>

#include <ksched.h>

static void msgq_copy_in(struct eas_msgq *mq, const void *msg)
{
    memcpy(&mq->buffer[mq->head * mq->msg_size], msg, mq->msg_size);
    if (++mq->head >= mq->max_msgs)
        mq->head = 0;
    mq->used++;
}

static void msgq_copy_out(struct eas_msgq *mq, void *msg)
{
    memcpy(msg, &mq->buffer[mq->tail * mq->msg_size], mq->msg_size);
    if (++mq->tail >= mq->max_msgs)
        mq->tail = 0;
    mq->used--;
}

static void msgq_wake_one(struct mlist *waiters)
{
    struct mlist_node *node = mlist_peek_head(waiters);
    if (node != NULL) {
        struct eas_thread *t = mlist_entry(node, struct eas_thread, wait_node);
        ksched_wakeup(t);
    }
}

int eas_msgq_init(struct eas_msgq *mq, size_t msg_size, uint32_t max_msgs, void *buffer)
{
    if (mq == NULL || msg_size == 0 || max_msgs == 0 || buffer == NULL)
        return -EINVAL;

    mq->buffer   = buffer;
    mq->msg_size = msg_size;
    mq->max_msgs = max_msgs;
    mq->head     = 0;
    mq->tail     = 0;
    mq->used     = 0;
    mlist_init(&mq->send_waiters);
    mlist_init(&mq->recv_waiters);

    return 0;
}

void eas_msgq_reset(struct eas_msgq *mq)
{
    unsigned int key = arch_irq_lock();
    mq->head = 0;
    mq->tail = 0;
    mq->used = 0;
    arch_irq_restore(key);
}

int eas_msgq_put(struct eas_msgq *mq, const void *msg, eas_tick_t timeout)
{
    if (mq == NULL || msg == NULL)
        return -EINVAL;

    if (arch_in_isr() && timeout != EAS_MSGQ_NO_WAIT)
        return -EINVAL;

    struct eas_thread *cur = g_current_thread;
    bool wakeup            = false;
    eas_tick_t pre_ticks   = eas_tick_get();

    for (;;) {
        unsigned int key = arch_irq_lock();

        if (!eas_msgq_is_full(mq)) {
            msgq_copy_in(mq, msg);
            msgq_wake_one(&mq->recv_waiters);
            if (g_current_thread != NULL && cur != g_current_thread) {
                arch_irq_restore(key);
                eas_sched_yield();
            } else {
                arch_irq_restore(key);
            }
            return 0;
        }

        if (EAS_MSGQ_NO_WAIT == timeout) {
            arch_irq_restore(key);
            return -ENOMEM;
        }

        if (wakeup && (EAS_MSGQ_WAIT_FOREVER != timeout)) {
            eas_tick_t delta_ticks = eas_tick_get() - pre_ticks;
            if (CLOCK_EXPIRED(timeout, delta_ticks)) {
                arch_irq_restore(key);
                return -ETIMEDOUT;
            }
            timeout = timeout - delta_ticks;
        }

        mlist_remove(&cur->state_node);
        mlist_append(&mq->send_waiters, &cur->wait_node);
        if (EAS_MSGQ_WAIT_FOREVER != timeout)
            ksched_add_to_delay(cur, timeout);
        eas_sched_yield();
        arch_irq_restore(key);
        wakeup = true;
    }
}

int eas_msgq_get(struct eas_msgq *mq, void *msg, eas_tick_t timeout)
{
    if (mq == NULL || msg == NULL)
        return -EINVAL;

    if (arch_in_isr() && timeout != EAS_MSGQ_NO_WAIT)
        return -EINVAL;

    struct eas_thread *cur = g_current_thread;
    bool wakeup            = false;
    eas_tick_t pre_ticks   = eas_tick_get();

    for (;;) {
        unsigned int key = arch_irq_lock();

        if (!eas_msgq_is_empty(mq)) {
            msgq_copy_out(mq, msg);
            msgq_wake_one(&mq->send_waiters);
            if (g_current_thread != NULL && cur != g_current_thread) {
                arch_irq_restore(key);
                eas_sched_yield();
            } else {
                arch_irq_restore(key);
            }
            return 0;
        }

        if (EAS_MSGQ_NO_WAIT == timeout) {
            arch_irq_restore(key);
            return -ENOMEM;
        }

        if (wakeup && (EAS_MSGQ_WAIT_FOREVER != timeout)) {
            eas_tick_t delta_ticks = eas_tick_get() - pre_ticks;
            if (CLOCK_EXPIRED(timeout, delta_ticks)) {
                arch_irq_restore(key);
                return -ETIMEDOUT;
            }
            timeout = timeout - delta_ticks;
        }

        mlist_remove(&cur->state_node);
        mlist_append(&mq->recv_waiters, &cur->wait_node);
        if (EAS_MSGQ_WAIT_FOREVER != timeout)
            ksched_add_to_delay(cur, timeout);
        eas_sched_yield();
        arch_irq_restore(key);
        wakeup = true;
    }
}

int eas_msgq_put_from_isr(struct eas_msgq *mq, const void *msg)
{
    if (mq == NULL || msg == NULL)
        return -EINVAL;

    unsigned int key = arch_irq_lock();

    if (eas_msgq_is_full(mq)) {
        arch_irq_restore(key);
        return -ENOMEM;
    }

    msgq_copy_in(mq, msg);
    msgq_wake_one(&mq->recv_waiters);

    arch_irq_restore(key);

    if (!mlist_is_empty(&mq->recv_waiters) || g_current_thread == NULL)
        eas_sched_yield();

    return 0;
}

int eas_msgq_get_from_isr(struct eas_msgq *mq, void *msg)
{
    if (mq == NULL || msg == NULL)
        return -EINVAL;

    unsigned int key = arch_irq_lock();

    if (eas_msgq_is_empty(mq)) {
        arch_irq_restore(key);
        return -ENOMEM;
    }

    msgq_copy_out(mq, msg);
    msgq_wake_one(&mq->send_waiters);

    arch_irq_restore(key);

    if (!mlist_is_empty(&mq->send_waiters) || g_current_thread == NULL)
        eas_sched_yield();

    return 0;
}
