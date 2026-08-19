/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Periodic timer helper for the net thread
 *
 * The net thread polls a fixed set of periodic timers each iteration.
 * Each @c ntimer tracks the next expiry tick and a period; callers
 * invoke @c ntimer_expired() in their loop and, when it returns true,
 * run the timer action.  The helper is tick-based and wrap-around safe
 * via @c CLOCK_EXPIRED.
 */

#ifndef NET_TIMER_H
#define NET_TIMER_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/clock.h>

struct ntimer {
    eas_tick_t next_expire;  /* tick at which the timer next fires */
    eas_tick_t period;       /* ticks between firings (0 = one-shot) */
};

/**
 * @brief Start (or restart) @p t with a period given in milliseconds.
 *
 * Records the first expiry @c period_ms from now.  A @p period_ms of
 * 0 arms a one-shot timer that never re-arms after firing.
 */
static inline void ntimer_start_ms(struct ntimer *t, uint32_t period_ms)
{
    eas_tick_t period = EAS_MS_TO_TICKS(period_ms);
    t->period      = period;
    t->next_expire = eas_tick_get() + period;
}

/**
 * @brief Test whether @p t has fired and re-arm it if periodic.
 *
 * @p now is the current tick count, typically sampled once by the
 * caller before looping over multiple timers (avoids a per-timer
 * hardware-timer read).  One-shot timers (period == 0) report expiry
 * once and then stay idle until re-started.
 */
static inline bool ntimer_expired(struct ntimer *t, eas_tick_t now)
{
    if (!CLOCK_EXPIRED(t->next_expire, now))
        return false;
    if (t->period != 0)
        t->next_expire = now + t->period;
    else
        t->next_expire = now; /* stay expired until restarted */
    return true;
}

/**
 * @brief Ticks remaining until @p t next fires.
 *
 * Returns 0 if @p t has already expired or is a one-shot that fired
 * (caller should have handled it via ntimer_expired()).  Callers that
 * block waiting for events use the minimum remaining across their
 * timers as the upper bound on their wait.
 */
static inline eas_tick_t ntimer_remaining(const struct ntimer *t, eas_tick_t now)
{
    if (CLOCK_EXPIRED(t->next_expire, now))
        return 0;
    return t->next_expire - now;
}

#endif /* NET_TIMER_H */
